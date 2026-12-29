#include "modes.inc"
/* Match PAL draws only within a scene. Move each opaque card as one rectangle, including its
 * 3D content and text. */
static HdScene hd_previous_scene;

static int hd_is_car(HdRect r) { return r.cx == 640 && r.cy >= 307 && r.cy <= 314; }

static int hd_same_pattern(HdRect a, HdRect b) {
    return a.cx == b.cx && a.cy == b.cy && a.tp == b.tp && a.u == b.u && a.v == b.v &&
           a.du == b.du && a.dv == b.dv;
}

static int hd_match_rect(HdRect r, const HdScene *b, const int *used, int dx, int dy) {
    int match = -1, min = 64 * 64;
    for (int i = 0; i < b->n; ++i) {
        HdRect s = b->rect[i];
        if (used[i] ||
            !(hd_same_pattern(r, s) || (hd_is_text_line(r) && s.cx == r.cx && s.cy == r.cy) ||
              (hd_is_car(r) && hd_is_car(s) && r.cy == s.cy) || b->scene == HD_LANGUAGE)) {
            continue;
        }
        int x = s.x - r.x - dx, y = s.y - r.y - dy;
        if (hd_is_card(r) && y) {
            continue;
        }
        // A row that left the screen must not match a neighboring button.
        if (r.cx < 0 && abs(y) > r.h / 2) {
            continue;
        }
        if (r.cx == 64 && hd_is_text_line(r)) {
            if (r.h != s.h || (x && y && abs(y) > 8)) {
                continue;
            }
            if (y && r.cy == 295 && r.h == 12 && abs(y) >= 28) {
                continue;
            }
            if (r.x <= 0 || s.x <= 0) {
                x += s.w - r.w;
            }
        }
        if (hd_is_text_line(r) && r.cy == 2 && y) {
            continue;
        }
        if (hd_is_grid_tile(r) && (x || y)) {
            continue;
        }
        int64_t distance = (int64_t)x * x + (int64_t)y * y;
        if (distance < min) {
            min = (int)distance;
            match = i;
        }
    }
    return match;
}

// Each endpoint owns two channels (13-bit draw ID, sweep, canvas and motion flags).
enum {
    HD_DRAW_COLUMNS = 11,
    HD_MAX_DRAWS = 2 * (HD_MAX_RECTS + HD_MAX_BLOCKS + HD_MAX_GLYPHS) + 9
};
_Static_assert(HD_MAX_DRAWS < 8192, "Menu draw ID overflow");

typedef struct {
    float values[HD_DRAW_COLUMNS][4];
} HdDraw;

static HdDraw hd_draws[HD_MAX_DRAWS];

static void hd_add_draw(int i, HdRect r, HdRect s, int type, int shared_pattern) {
    if ((unsigned)i >= HD_MAX_DRAWS) return;
    // Each endpoint independently selects the atlas (bit 0) and sampling grid (bit 1).
    int from = (r.source != hd.atlas) | (r.precise << 1);
    int to = (s.source != hd.atlas) | (s.precise << 1);
    hd_draws[i] = (HdDraw){{{r.x, r.y + r.dy, r.w, r.h},
                            {s.x, s.y + s.dy, s.w, s.h},
                            {r.u, r.v, r.du, r.dv},
                            {r.cx, r.cy, r.tp, type},
                            {r.r, r.g, r.b, shared_pattern},
                            {r.tu, r.tv, r.tw, r.th},
                            {s.tu, s.tv, s.tw, s.th},
                            {from, to, r.blend, 0},
                            {r.clip[0], r.clip[1], r.clip[2], r.clip[3]},
                            {s.clip[0], s.clip[1], s.clip[2], s.clip[3]},
                            {s.x, s.y + s.dy, s.w, s.h}}};
}

// Move only the ink over the current background. Clipping can change the glyph count between
// frames. If a source is missing, fall back to moving the entire line without mixing the two
// methods.
static int hd_match_glyphs(const HdScene *a, const HdScene *b, HdRect r, HdRect s, int dx, int dy,
                            int *n) {
    if (!r.count && !s.count) {
        return 0;
    }
    if (1 + a->n + b->n + a->block_count + b->block_count + a->glyph_count + b->glyph_count >
        HD_MAX_DRAWS) {
        return 0;
    }
    int end = s.count > r.count;
    HdRect line = end ? s : r;
    const HdScene *p = end ? b : a;
    if (line.first < 0 || line.count <= 0 || line.count > p->glyph_count ||
        line.first > p->glyph_count - line.count || *n > HD_MAX_DRAWS - line.count) {
        return 0;
    }
    const HdRect *glyphs = p->glyphs + line.first;
    for (int i = 0; i < line.count; i++) {
        if (!glyphs[i].source) {
            return 0;
        }
    }
    for (int i = 0; i < line.count; i++) {
        HdRect x = glyphs[i], y = x;
        if (end) {
            x.x -= dx;
            x.y -= dy;
        } else {
            y.x += dx;
            y.y += dy;
        }
        if (r.count == s.count && s.first >= 0 && s.first <= b->glyph_count - s.count &&
            hd_same_pattern(x, b->glyphs[s.first + i])) {
            // The far endpoint has its own palette, clipping and replacement.
            y = b->glyphs[s.first + i];
        }
        hd_add_draw((*n)++, x, y, HD_MODE_CANVAS, 1);
    }
    return 1;
}

static int hd_wrapped_delta(int n, int period) {
    n %= period;
    return n > period / 2 ? n - period : n < -period / 2 ? n + period : n;
}

// The portrait precedes its frame. Scale the portrait only while the card is stationary,
// leaving its name and border unchanged.
static int hd_portraits(const HdScene *a, const HdScene *b, int n) {
    if (a->portraits != b->portraits || a->n != b->n) {
        return n;
    }
    for (int i = 0; i < a->portraits; i++) {
        HdRect r = a->photos[i], s = b->photos[i];
        if (r.w >= s.w || !hd_same_pattern(r, s)) {
            continue;
        }
        for (int j = 0; j < a->n; j++) {
            HdRect f = a->rect[j];
            if (!hd_is_card(f) || f.x != b->rect[j].x || f.y != b->rect[j].y || r.x < f.x ||
                r.x >= f.x + f.w || r.y < f.y || r.y >= f.y + f.h) {
                continue;
            }
            r.u = f.x + 3;
            r.v = f.y + 15;
            r.du = f.x + 67;
            r.dv = f.y + 90;
            hd_add_draw(n++, r, s, HD_MODE_PORTRAIT, 1);
            break;
        }
    }
    return n;
}

static int hd_move_offscreen(HdRect *r) {
    if (r->x + r->w <= 24) {
        r->x = -r->w;
    } else if (r->x >= 296) {
        r->x = 320;
    } else if (r->y + r->h <= 24) {
        r->y = -r->h;
    } else if (r->y >= 232) {
        r->y = 256;
    } else {
        return 0;
    }
    return 1;
}

// Visible faces change between fields. Recognize the group regardless of face order or stray
// background triangles.
static int hd_model_type(HdVolume v) {
    if (v.textures >= 64) {
        return HD_TEXTURE;
    }
    if (v.shadows >= 64) {
        return HD_GOURAUD;
    }
    return 0;
}

// Small cars can move 35 PAL units per field as the collection opens. Measure the common model
// farthest from the right edge, where some triangles are still clipped.
static float hd_car_slide(const HdScene *a, const HdScene *b) {
    int left = 960;
    float dx = 0;
    for (int i = 0; i < 3; i++) {
        HdCar x = a->small_cars[i];
        if (!x.palette || x.left >= left) {
            continue;
        }
        for (int j = 0; j < 3; j++) {
            HdCar y = b->small_cars[j];
            if (y.palette != x.palette) {
                continue;
            }
            left = x.left;
            dx = x.right >= 960 ? y.left - x.left : .5f * (y.left + y.right - x.left - x.right);
        }
    }
    if (!a->small_cars[0].palette && b->small_cars[0].left > 920) {
        dx = b->small_cars[0].left - 960;
    }
    return dx <= -3 && dx >= -48 ? dx : 0;
}

static int hd_card_anchor(const HdScene *p) {
    int x = 320;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (hd_is_stat(r) && r.cy == 2 && r.x < x) {
            x = r.x;
        }
    }
    return x;
}

// Use the frame with the most complete set of glyphs. Move them together over the clean
// background, preserving spacing and centering.
static int hd_build_panel(const HdScene *a, const HdScene *b) {
    int x = hd_card_anchor(a), y = hd_card_anchor(b);
    if (x == y || abs(x - y) > 48) {
        return 0;
    }
    const HdScene *p = x < y ? a : b;
    int n = 1, left = 320, top = 256, bottom = 0;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (!hd_is_stat(r)) {
            continue;
        }
        if (!r.source) {
            return 0;
        }
        if (r.x < left) {
            left = r.x;
        }
        if (r.y < top) {
            top = r.y;
        }
        if (r.y + r.h > bottom) {
            bottom = r.y + r.h;
        }
        HdRect s = r;
        if (x < y) {
            s.x += y - x;
        } else {
            r.x += x - y;
        }
        hd_add_draw(n++, r, s, HD_MODE_CANVAS, 1);
    }
    if (n == 1) {
        return 0;
    }
    HdRect background = {.x = left - 2, .y = top - 1, .w = 322 - left, .h = bottom - top + 2};
    hd_add_draw(0, background, background, HD_MODE_PANEL_BACKGROUND, 1);
    return n;
}

static int hd_volume_region(const HdScene *a, const HdScene *b, int w, int h, float zone[4]) {
    if (a->scene != b->scene || (a->scene != HD_INTERFACE && a->scene != HD_TROPHY) ||
        a->lx != b->lx || a->ly != b->ly || a->lw != b->lw || a->lh != b->lh) {
        return 0;
    }
    HdVolume v = a->volume, s = b->volume;
    if (a->model_type != b->model_type) {
        return 0;
    }
    if (a->scene == HD_INTERFACE && a->model_type != HD_MAGNIFIER &&
        (!hd_model_type(v) || hd_model_type(v) != hd_model_type(s))) {
        return 0;
    }
    hd_add_vertex(&v, s.left, s.top);
    hd_add_vertex(&v, s.right, s.bottom);
    if (v.left >= v.right || v.top >= v.bottom) {
        return 0;
    }
    // Use the same conversion as the 2D layers, including the filter fringe.
    float dx = b->lw / 320.f, dy = b->lh / 256.f;
    zone[0] = (b->lx + (v.left - 2) * dx) / w;
    zone[1] = (b->ly + (256 - v.bottom - 2) * dy) / h;
    zone[2] = (b->lx + (v.right + 2) * dx) / w;
    zone[3] = (b->ly + (256 - v.top + 2) * dy) / h;
    return 1;
}

// Keep the native results foreground. Reuse the menu masks to exclude pixels hidden at either
// endpoint. Leave the draws covering the trophy in place.
static int hd_occlusions(const HdScene *a, const HdScene *b) {
    int n = 0;
    for (int i = 0; i < a->n; i++) {
        hd_add_draw(n++, a->rect[i], a->rect[i], a->rect[i].source ? HD_MODE_CANVAS : HD_MODE_TILE,
                    1);
    }
    if (b) {
        for (int i = 0; i < b->n; i++) {
            hd_add_draw(n++, b->rect[i], b->rect[i],
                        b->rect[i].source ? HD_MODE_CANVAS : HD_MODE_TILE, 1);
        }
    }
    return n;
}

// A zoom changes both dimensions together. Let the flow field handle single-axis changes
// caused by rotation.
static int hd_zoom(HdVolume a, HdVolume b) {
    int dx = (b.right - b.left) - (a.right - a.left);
    int dy = (b.bottom - b.top) - (a.bottom - a.top);
    if (dx >= 3 && dy >= 3) {
        return 1;
    }
    if (dx <= -3 && dy <= -3) {
        return -1;
    }
    return 0;
}

// Columns enter clipped on the right and exit on the left. Use the opposite endpoint as the
// anchor. Group words by row to prevent individual letters from jumping.
static int hd_match_block(HdRect r, HdRect s, int *dx, int *dy) {
    if (r.cx != s.cx || r.cy != s.cy || r.h != s.h) {
        return 0;
    }
    int left = r.u == s.u && r.v == s.v;
    int right = r.du == s.du && r.dv == s.dv;
    if (!left && !right) {
        return 0;
    }
    *dx = s.x - r.x;
    if (right && (!left || r.x < 12 || s.x < 12)) {
        *dx += s.w - r.w;
    }
    *dy = s.y - r.y;
    if (abs(*dx) > 52 || abs(*dy) > 52 || (*dx && *dy)) {
        return 0;
    }
    // A column can then move down. Keep each row tied to its driver when ranks or points
    // change.
    if (!*dx && r.cy == 2 && r.tp != s.tp) {
        return 0;
    }
    if (*dy && (r.cy == 43 || r.cx == 896 || !left || !right || r.tp != s.tp)) {
        return 0;
    }
    return 1;
}

static int hd_block_entry(HdRect r, int *dx, int *dy) {
    *dx = *dy = 0;
    if (r.y >= 232) {
        *dy = 256 - r.y;
    } else if (r.x >= 290) {
        *dx = 320 - r.x;
    } else if (r.x + r.w <= 30) {
        *dx = -r.x - r.w;
    } else {
        return 0;
    }
    return 1;
}

static void hd_add_block_pair(int n, HdRect r, HdRect s, int dx, int dy) {
    // Clip in the shader. Both samples have the same size so the text retains its proportions.
    int start = r.x < s.x - dx ? r.x : s.x - dx;
    int end = r.x + r.w > s.x + s.w - dx ? r.x + r.w : s.x + s.w - dx;
    r.x = start - 1;
    r.w = end - start + 2;
    r.y--;
    r.h += 2;
    s = r;
    s.x += dx;
    s.y += dy;
    hd_add_draw(n, r, s, HD_MODE_RESULTS, 1);
}

static int hd_match_results(const HdScene *a, const HdScene *b, int n, int *moving) {
    int used[HD_MAX_BLOCKS] = {0};
    for (int i = 0; i < a->block_count; i++) {
        HdRect r = a->blocks[i], s = r;
        int j = -1, dx = 0, dy = 0, cost = 1000;
        for (int k = 0; k < b->block_count; k++) {
            HdRect f = b->blocks[k];
            int x, y;
            if (used[k] || !hd_match_block(r, f, &x, &y)) {
                continue;
            }
            int distance = abs(x) + abs(y);
            if (distance >= cost) {
                continue;
            }
            j = k;
            dx = x;
            dy = y;
            cost = distance;
        }
        if (j >= 0) {
            used[j] = 1;
            s = b->blocks[j];
        } else if (hd_block_entry(r, &dx, &dy)) {
            s.x += dx;
            s.y += dy;
        }
        if (dx || dy) {
            *moving = 1;
        }
        if (!hd_match_glyphs(a, b, r, j >= 0 ? s : (HdRect){0}, dx, dy, &n)) {
            hd_add_block_pair(n++, r, s, dx, dy);
        }
    }
    for (int i = 0; i < b->block_count; i++) {
        if (!used[i]) {
            HdRect s = b->blocks[i], r = s;
            int x, y;
            if (!hd_block_entry(s, &x, &y)) {
                continue;
            }
            r.x += x;
            r.y += y;
            if (!hd_match_glyphs(a, b, (HdRect){0}, s, -x, -y, &n)) {
                hd_add_block_pair(n++, r, s, -x, -y);
            }
            *moving = 1;
        }
    }
    return n;
}

// Credits move up one pixel every other field. Match the same line across the two lists
// without pairing consecutive lines.
static int hd_credits_scroll(const HdScene *a, const HdScene *b) {
    if (!a->results || !b->results || a->credits != 3 || b->credits != 3) {
        return 0;
    }
    for (int i = 0; i < a->n; i++) {
        HdRect r = a->rect[i];
        if (r.cx != 832 || r.cy != 2) {
            continue;
        }
        for (int j = 0; j < b->n; j++) {
            HdRect s = b->rect[j];
            if (r.x != s.x || r.w != s.w || !hd_same_pattern(r, s)) {
                continue;
            }
            if (r.y == s.y + 1) {
                return 1;
            }
            if (r.y == s.y) {
                return -1;
            }
        }
    }
    return 0;
}

static int hd_foreground(const HdScene *p) {
    int n = 0;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (r.cx == 832 && r.cy >= 51 && r.cy <= 54) {
            hd_add_draw(n++, r, r, HD_MODE_TILE, 1);
        }
    }
    HdRect screen = {.w = 320, .h = 256};
    hd_add_draw(n++, screen, screen, HD_MODE_TEXT_PAGE, 1);
    for (int i = 0; i < p->glyph_count; i++) {
        HdRect r = p->glyphs[i], s = r;
        s.y++;
        hd_add_draw(n++, r, s, HD_MODE_GLYPH, 1);
    }
    return n;
}

static int hd_has_blocks(const HdScene *a, const HdScene *b) {
    return a->results && b->results && !a->credits && !b->credits && a->results_background >= 0 &&
           b->results_background >= 0 && (a->block_count || b->block_count) &&
           a->n + b->n + a->block_count + b->block_count <= HD_MAX_DRAWS;
}

static int hd_draw_mode(HdRect r, int overlaid, int block) {
    if (r.source) {
        return HD_MODE_CANVAS;
    }
    if (overlaid) {
        return HD_MODE_ELEMENT;
    }
    if (block || hd_is_card(r)) {
        return HD_MODE_BLOCK;
    }
    return hd_is_text_line(r) ? HD_MODE_LINE : HD_MODE_TILE;
}

// INTRO.EXE draws up to five P8 flags 56 pixels apart. The renderer culls
// rectangles outside the page, so array positions are not stable identities.
// A pair must agree on the horizontal shift of at least two distinct flags.
static int hd_flag_row(const HdScene *a, const HdScene *b) {
    if (a->n < 2 || b->n < 2 || a->n > 5 || b->n > 5 ||
        a->lx != b->lx || a->ly != b->ly || a->lw != b->lw || a->lh != b->lh)
        return 0;
    int top = a->rect[0].y, dx = 0, matches = 0;
    for (int i = 0; i < a->n; ++i) {
        HdRect r = a->rect[i];
        if (r.y != top) return 0;
        for (int j = 0; j < b->n; ++j) {
            HdRect s = b->rect[j];
            if (s.y != top) return 0;
            if (!hd_same_pattern(r, s)) continue;
            int shift = s.x - r.x;
            if (matches && dx != shift) return 0;
            dx = shift;
            ++matches;
        }
    }
    // A normal step is four pixels. Reject holds, cuts and stale pages.
    if (matches < 2 || !dx || abs(dx) > 8) return 0;

    // Move the finished row, including its black gaps and PAL highlighting.
    // Extend the source beyond the entering edge. The block shader takes
    // just the newly exposed pixels from the next image. Keep the title out
    // of the sweep and allow two pixels for filtering on both horizontal edges.
    HdRect from = {.x = dx > 0 ? -dx : 0, .y = top - 2, .w = 320 + abs(dx), .h = 40};
    HdRect to = from;
    to.x += dx;
    hd_add_draw(0, from, to, HD_MODE_BLOCK, 1);
    return 1;
}

static int hd_match_draws(const HdScene *a, const HdScene *b) {
    if (a->scene == HD_LANGUAGE_FLAGS && b->scene == HD_LANGUAGE_FLAGS)
        return hd_flag_row(a, b);
    if ((unsigned)a->n > HD_MAX_RECTS || (unsigned)b->n > HD_MAX_RECTS) {
        return 0;
    }
    int dx = 0, dy = 0, n = 0, moving = 0;
    int used[HD_MAX_RECTS] = {0};
    int before[HD_MAX_RECTS] = {0};
    int overlaid = a->scene == HD_INTERFACE;
    if (overlaid) {
        HdRect background = {.w = 320, .h = 256};
        hd_add_draw(n++, background, background, HD_MODE_BACKGROUND, 1);
    }
    if (a->scene == HD_WORLD_MAP) {
        if (!a->n || !b->n) {
            return 0;
        }
        // The staggered grid repeats every 80 by 40 pixels.
        HdRect x = a->rect[0], y = b->rect[0];
        if (!hd_is_grid_tile(x) || !hd_is_grid_tile(y)) {
            return 0;
        }
        dx = hd_wrapped_delta(y.x % 80 - x.x % 80, 80);
        dy = hd_wrapped_delta(y.y % 40 - x.y % 40, 40);
    }
    for (int i = 0; i < a->n; ++i) {
        if (i == 20 && hd_has_blocks(a, b)) {
            n = hd_match_results(a, b, n, &moving);
        }
        HdRect r = a->rect[i], s = r;
        int j = hd_match_rect(r, b, used, dx, dy);
        int block = (r.cx == 704 && r.cy == 256) || a->scene == HD_LANGUAGE;
        int type = hd_draw_mode(r, overlaid, block);
        if (j >= 0) {
            used[j] = 1;
            before[j] = n;
            s = b->rect[j];
            if (hd_is_text_line(r)) {
                // Offscreen glyphs have already been culled. Keep the longer line's extent
                // without stretching it.
                if (overlaid && (s.x <= 0 || r.x <= 0)) {
                    if (s.w > r.w) {
                        r.x += r.w - s.w;
                    } else {
                        s.x += s.w - r.w;
                    }
                }
                if (s.w > r.w) {
                    r.w = s.w;
                }
                s.w = r.w;
            }
            if (hd_is_car(r)) {
                // The ground anchor stays fixed as the car rotates.
                s.x += (s.w - r.w) / 2;
                s.y += s.h - r.h;
                s.w = r.w;
                s.h = r.h;
            }
        } else if (overlaid) {
            hd_move_offscreen(&s);
        } else if (hd_is_card(r)) {
            s.x = -r.w;
        } else if (type == HD_MODE_LINE && r.x > 300) {
            s.x = 320;
        } else if (type == HD_MODE_LINE && r.y > 236) {
            s.y = 256;
        } else if (a->scene == HD_WORLD_MAP) {
            s.x += dx;
            s.y += dy;
        } else if (r.cx == 576 && b->scene == HD_TRACK_MENU && r.x > -160 && r.x < 280) {
            return 0;
        }
        if (s.x != r.x || s.y != r.y || s.w != r.w || s.h != r.h) {
            moving = 1;
        }
        int first = n;
        if (!hd_match_glyphs(a, b, r, j >= 0 ? s : (HdRect){0}, s.x - r.x, s.y - r.y, &n)) {
            hd_add_draw(n++, r, s, type, j >= 0 && (hd_is_text_line(r) || hd_same_pattern(r, s)));
            if (j >= 0 && r.source && n <= HD_MAX_DRAWS) {
                // The ground anchor can move without stretching the old pose.
                // The visibility pass still needs the real new pose's extent.
                HdRect actual = b->rect[j];
                float *box = hd_draws[n - 1].values[10];
                box[0] = actual.x;
                box[1] = actual.y + actual.dy;
                box[2] = actual.w;
                box[3] = actual.h;
            }
        }
        if (n > HD_MAX_DRAWS) return 0;
        if (j < 0) {
            for (int k = first; k < n; k++) hd_draws[k].values[7][3] = 2;
        }
    }
    for (int i = 0; i < b->n; ++i) {
        if (!used[i]) {
            HdRect s = b->rect[i], r = s;
            if (overlaid) {
                if (!hd_move_offscreen(&r)) {
                    continue;
                }
                moving = 1;
            } else if (hd_is_card(s)) {
                r.x = -r.w;
                moving = 1;
            } else if (hd_is_text_line(s) && s.x > 300) {
                r.x = 320;
            } else if (hd_is_text_line(s) && s.y > 236) {
                r.y = 256;
            } else if (s.cx == 1008 && s.cy == 136 && s.y < 0) {
                r.y = -s.h;
            } else if (b->scene == HD_WORLD_MAP && (dx || dy) &&
                       (s.x < abs(dx) || s.x + s.w > 640 - abs(dx) || s.y < abs(dy) ||
                        s.y + s.h > 512 - abs(dy))) {
                r.x -= dx;
                r.y -= dy;
            } else {
                continue;
            }
            int type = hd_draw_mode(s, overlaid, 0);
            int first = n;
            if (!hd_match_glyphs(a, b, (HdRect){0}, s, s.x - r.x, s.y - r.y, &n)) {
                hd_add_draw(n++, r, s, type, 1);
            }
            if (n > HD_MAX_DRAWS) return 0;
            for (int k = first; k < n; k++) hd_draws[k].values[7][3] = 1;
            // Insert an incoming layer before its next matched neighbor.
            // Appending a revealed map tile would cover the cars above it.
            int next = i + 1;
            while (next < b->n && !used[next]) ++next;
            if (next < b->n) {
                int insertion = before[next], pos = insertion;
                for (int k = first; k < n; ++k, ++pos) {
                    HdDraw item = hd_draws[k];
                    memmove(hd_draws + pos + 1, hd_draws + pos, (k - pos) * sizeof item);
                    hd_draws[pos] = item;
                }
                for (int k = next; k < b->n; k++) {
                    if (used[k] && before[k] >= insertion) before[k] += n - first;
                }
            }
        }
    }
    if (!moving && a->scene == HD_CARDS && b->scene == HD_CARDS) {
        int total = hd_portraits(a, b, n);
        moving = total > n;
        n = total;
    }
    return moving && n <= HD_MAX_DRAWS ? n : 0;
}
