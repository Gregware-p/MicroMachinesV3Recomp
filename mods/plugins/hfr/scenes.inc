/* Render thread. PAL alternates two 320-pixel pages and the map spans both. Keep draw
 * coordinates before scaling and cropping. Store 3D projections in bounded buffers separate
 * from the 2D layers. */
#include "projections.inc"

enum {
    HD_NONE,
    HD_WORLD_MAP,
    HD_TRACK_MENU,
    HD_CARDS,
    HD_LANGUAGE,
    HD_BACKGROUND,
    HD_RACE,
    HD_INTERFACE,
    HD_DRIVING_SCHOOL,
    HD_TROPHY,
    HD_LANGUAGE_FLAGS
};

enum { HD_MAX_RECTS = 240, HD_MAX_BLOCKS = 64, HD_MAX_GLYPHS = 512 };

typedef struct {
    int x, y, w, h, u, v, du, dv, cx, cy, tp;
    float r, g, b;
    GLuint source;
    int tu, tv, tw, th, blend, precise;
    int clip[4];
    float dy;
    int first, count;
} HdRect;

typedef struct {
    int left, top, right, bottom, shadows, textures;
} HdVolume;

typedef struct {
    int left, right;
} HdSpan;

typedef struct {
    int palette, left, right;
} HdCar;

typedef struct {
    int scene, n, lx, ly, lw, lh;
    HdRect rect[HD_MAX_RECTS], photos[8];
    int portraits, results_stage, isolated;
    int results, results_background, block_count, credits;
    HdRect blocks[HD_MAX_BLOCKS];
    HdRect glyphs[HD_MAX_GLYPHS];
    int glyph_count;
    unsigned atlas;
    int incomplete, background;
    int model_type, faces, star, foreground_count;
    int share_x[2], share_y, share_count, box_support;
    HdRect labels[24];
    HdVolume volume;
    HdSpan spans[64];
    int lens;
    HdCar large_car, small_cars[3];
} HdScene;

static HdScene hd_pages[2], *hd_pending_scene;
static HdRect *hd_target_rect, *hd_second_triangle;
static int hd_trophy_landed;
static uint32_t hd_generation;
static HdCar hd_aux_car;

static struct {
    HdScene scene_data;
    uint16_t pixels[VRAM_H][VRAM_W];
} *hd_scene_slots;

static void hd_begin_scene(HdScene *p, int scene) {
    if (p == hd_pages || p == hd_pages + 1) {
        hd_reset_canvases(p == hd_pages + 1);
    }
    p->incomplete = p->background = 0;
    p->scene = scene;
    p->n = p->portraits = p->results_stage = p->isolated = 0;
    p->results = p->results_background = p->block_count = p->credits = 0;
    p->glyph_count = p->atlas = 0;
    p->model_type = p->faces = p->star = p->foreground_count = 0;
    p->share_count = p->share_y = p->box_support = 0;
    p->volume = (HdVolume){.left = 320, .top = 256};
    memset(p->spans, 0, sizeof p->spans);
    p->lens = 0;
    p->large_car = (HdCar){0};
    memset(p->small_cars, 0, sizeof p->small_cars);
}

// Call after draining render commands, never from the presenter. Queued frames retain their
// own copies.
static void hd_reset_scenes(void) {
    ++hd_generation;
    hd_pending_scene = NULL;
    hd_target_rect = NULL;
    hd_trophy_landed = 0;
    hd_aux_car = (HdCar){0};
    hd_current_pose.n = 0;
    hd_pose_sequence = 0;
    for (int i = 0; i < HD_POSE_HISTORY; i++) {
        hd_poses[i].n = 0;
    }
    for (int i = 0; i < 2; i++) {
        hd_begin_scene(&hd_pages[i], HD_NONE);
    }
}

static void hd_begin_page(int y) {
    hd_begin_scene(&hd_pages[y / 256], HD_INTERFACE);
    hd_pages[y / 256].background = hd_capture_background(640, y, s_hr_scale);
    if (!hd_pages[y / 256].background) hd_pages[y / 256].incomplete = 1;
    // The next draw reads the magnifier's auxiliary page.
    hd_pages[y / 256].large_car = hd_aux_car;
    hd_aux_car = (HdCar){0};
}

static void hd_extend_car(HdCar *a, int palette, int x) {
    if (!a->palette) {
        *a = (HdCar){palette, x, x};
    }
    if (x < a->left) {
        a->left = x;
    }
    if (x > a->right) {
        a->right = x;
    }
}

static void hd_add_vertex(HdVolume *v, int x, int y) {
    if (x < v->left) {
        v->left = x;
    }
    if (y < v->top) {
        v->top = y;
    }
    if (x > v->right) {
        v->right = x;
    }
    if (y > v->bottom) {
        v->bottom = y;
    }
}

enum { HD_FLAT, HD_GOURAUD, HD_TEXTURE };

static void hd_extend_bounds(HdScene *p, HdVolume t) {
    hd_add_vertex(&p->volume, t.left, t.top);
    hd_add_vertex(&p->volume, t.right, t.bottom);
    // The ribbon is wider than the top of the badge. Track a separate span for each band of
    // four PAL rows.
    int start = t.top > 2 ? (t.top - 2) / 4 : 0;
    for (int i = start; i < 64 && i * 4 <= t.bottom + 2; i++) {
        HdSpan *b = &p->spans[i];
        if (b->left == b->right) {
            *b = (HdSpan){t.left - 2, t.right + 2};
        } else {
            if (t.left - 2 < b->left) {
                b->left = t.left - 2;
            }
            if (t.right + 2 > b->right) {
                b->right = t.right + 2;
            }
        }
    }
}

static void hd_triangle(int type, int x0, int y0, int x1, int y1, int x2, int y2) {
    int page = s_area_y1 >= 256;
    HdScene *p = &hd_pages[page];
    int origin;
    if (p->scene == HD_INTERFACE && s_area_x1 >= 640) {
        origin = 640;
    } else if (p->scene == HD_BACKGROUND && p->results_stage && !s_area_x1) {
        origin = 0;
        if (p->results_stage == 1) {
            p->results_stage = 2;
            p->isolated = !hd_trophy_landed && hd_capture_layer(page, 0);
        }
    } else {
        return;
    }
    HdVolume *v = &p->volume;
    v->shadows += type == HD_GOURAUD;
    v->textures += type == HD_TEXTURE;
    HdVolume t = {.left = 320, .top = 256};
    hd_add_vertex(&t, x0 - origin, y0 - 256 * page);
    hd_add_vertex(&t, x1 - origin, y1 - 256 * page);
    hd_add_vertex(&t, x2 - origin, y2 - 256 * page);
    hd_extend_bounds(p, t);
}

static int hd_is_card(HdRect r) { return r.w == 72 && r.h == 93 && r.cx == 832 && r.cy == 15; }

static void hd_record_face(int type, int x0, int y0, int x1, int y1, int x2, int y2, int cx, int cy,
                           int tp, int u0, int v0, int u1, int v1, int u2, int v2, uint32_t c0,
                           uint32_t c1, uint32_t c2) {
    if (cx == 320 && cy >= 64 && cy < 128 && type == HD_TEXTURE) {
        HdCar *a = NULL;
        if (!s_area_x1 && s_area_y1 == 256 && s_area_x2 == 253 && s_area_y2 == 495) {
            a = &hd_aux_car;
        }
        if (s_area_x1 == 640) {
            HdCar *cars = hd_pages[s_area_y1 >= 256].small_cars;
            for (int i = 0; i < 3; i++) {
                if (!cars[i].palette || cars[i].palette == cy) {
                    a = cars + i;
                    break;
                }
            }
        }
        if (a) {
            hd_extend_car(a, cy, x0);
            hd_extend_car(a, cy, x1);
            hd_extend_car(a, cy, x2);
        }
    }
    if (s_area_x1 || (s_area_y1 != 0 && s_area_y1 != 256)) {
        return;
    }
    int page = s_area_y1 / 256;
    HdScene *p = &hd_pages[page];
    if (p->scene == HD_BACKGROUND && !p->results_stage && tp == 270 && !cx && !cy) {
        p->model_type = HD_TIME_TRIAL;
    } else if (p->scene != HD_TRACK_MENU) {
        return;
    }
    int star = 0;
    switch (p->model_type) {
    case HD_TIME_TRIAL:
        if (tp != 270 || cx || cy) {
            return;
        }
        break;
    case HD_PAD_SHARING:
        if (type == HD_TEXTURE && !(tp == 13 && cx == 832 && cy == 41)) {
            return;
        }
        break;
    case HD_BOXES:
        if (tp != 23 || cx != 448 || cy < 384 || cy >= 392) {
            return;
        }
        break;
    case HD_PRIZE:
        star = type == HD_GOURAUD;
        if (!star && !(tp == 6 && cx == 384 && cy >= 128 && cy <= 137)) {
            return;
        }
        if (!p->faces && !star) {
            return;
        }
        break;
    default: return;
    }
    if (p->faces >= HD_FACES) {
        p->isolated = 0;
        return;
    }
    if (!p->faces) {
        // Keep the earlier results backdrop intact while the boxes fly.
        p->box_support = p->model_type == HD_BOXES && p->results_background == 1;
        p->isolated = hd_capture_layer(page, p->box_support);
    }
    p->star += star;
    HdFace *f = &hd_page_faces[page][p->faces++];
    *f = (HdFace){
        .xy = {hd_xy(x0, y0 - s_area_y1), hd_xy(x1, y1 - s_area_y1), hd_xy(x2, y2 - s_area_y1)},
        .color = {c0, c1, c2},
        .uv = {u0, v0, u1, v1, u2, v2},
        .cx = cx,
        .cy = cy,
        .page = type == HD_TEXTURE ? tp : -1,
        .index = -1};
    // Integer coordinates identify faces. Also keep the position sent to the graphics driver
    // for each page.
    if (s_pc_valid) {
        for (int k = 0; k < 3; k++) {
            f->correction[k][0] = s_pc_x[k] - (int16_t)f->xy[k];
            f->correction[k][1] = s_pc_y[k] - s_area_y1 - (int16_t)(f->xy[k] >> 16);
        }
    }
}

static int hd_is_grid_tile(HdRect r) { return r.w == 80 && r.h == 80 && r.cx == 640; }

static int hd_is_text_line(HdRect r) {
    return (r.cx == 832 && (r.cy == 1 || r.cy == 2)) ||
           (r.cx == 64 && (r.h == 12 || r.h == 18) && r.cy >= 295);
}

// Measure motion from the line. Preserve the original canvas order separately even when the
// line is clipped.
static void hd_record_glyph(HdScene *p, HdRect *r) {
    if (!hd_is_text_line(*r) || p->credits) {
        return;
    }
    if (p->glyph_count >= HD_MAX_GLYPHS) {
        p->incomplete = 1;
        return;
    }
    r->first = p->glyph_count;
    r->count = 1;
    hd_target_rect = &p->glyphs[p->glyph_count++];
    *hd_target_rect = *r;
}

static void hd_extend_line(HdRect *line, HdRect glyph) {
    if (line->count && glyph.count && line->first + line->count == glyph.first) {
        line->count++;
    } else {
        line->count = 0;
    }
}

// A translucent black fill in average mode halves the brightness of previous draws. The
// message drawn next stays bright.
static void hd_dim_scene(HdScene *p) {
    for (int i = 0; i < p->n + p->glyph_count; i++) {
        HdRect *r = i < p->n ? &p->rect[i] : &p->glyphs[i - p->n];
        if (!r->source) {
            continue;
        }
        r->r *= .5f;
        r->g *= .5f;
        r->b *= .5f;
    }
}

// The name and all five lines move together even when the page clips part of the centered
// name.
static int hd_is_stat(HdRect r) {
    return r.cx == 320 && ((r.cy == 1 && r.h == 18) || (r.cy == 2 && r.h == 12)) && r.y >= 64 &&
           r.y < 144;
}

// The game draws the results before the banner. Keep both ends of each line, including
// offscreen glyphs, with the original coordinates, spacing and draw order.
static void hd_record_block(HdScene *p, HdRect r, int page) {
    if (r.cx == 832 && r.cy == 256 && r.w == 136 && r.h == 101) {
        p->credits = 1;
        p->glyph_count = 0;
        return;
    }
    if (r.cx == 896 && r.cy == 256 && r.w == 95 && r.h == 127) {
        // Depending on clipping, the game draws the photo as two triangles or a rectangle. The
        // following frame also encloses the name.
        if (!p->results_background) {
            p->results_background = hd_capture_layer(page, 0) ? 1 : -1;
        }
        return;
    }
    if (r.cx < 0) {
        r.x -= 8;
        r.y -= 8;
        r.w += 16;
        r.h += 16;
    } else if (r.cx == 896 && r.cy == 256 && r.w == 100 && r.h == 133) {
        if (!p->results_background) {
            return;
        }
        if (p->block_count) {
            HdRect f = p->blocks[p->block_count - 1];
            if (hd_is_text_line(f) && f.x >= r.x && f.y >= r.y && f.x + f.w <= r.x + r.w &&
                f.y + f.h <= r.y + r.h) {
                --p->block_count;
            }
        }
    } else if (r.cx == 832 && (hd_is_text_line(r) || r.cy == 43)) {
        // Multiple standings rows may start and end with the same glyphs. Keep the entire
        // sequence of patterns and advances.
        int pattern = (r.tp & 255) * 65536 + (r.v & 255) * 256 + (r.u & 255);
        hd_record_glyph(p, &r);
        if (p->block_count) {
            HdRect *f = &p->blocks[p->block_count - 1];
            if (f->cx < 0 && r.x >= f->x && r.x + r.w <= f->x + f->w && r.y >= f->y &&
                r.y + r.h <= f->y + f->h) {
                return;
            }
            if (f->cx == r.cx && f->cy == r.cy && f->y == r.y && f->h == r.h && f->r == r.r &&
                f->g == r.g && f->b == r.b && r.x <= f->x && f->x - r.x <= 64) {
                f->tp = (int)(((uint32_t)f->tp * 16777619u ^ (uint32_t)pattern ^
                               ((uint32_t)(f->x - r.x) << 24)) &
                              0x7fffffffu);
                f->w += f->x - r.x;
                f->x = r.x;
                f->u = r.u;
                f->v = r.v;
                hd_extend_line(f, r);
                return;
            }
        }
        r.tp = pattern;
    } else {
        return;
    }
    if (!p->results_background) {
        p->results_background = hd_capture_layer(page, 0) ? 1 : -1;
    }
    if (p->block_count == HD_MAX_BLOCKS) {
        p->results_background = -1;
        return;
    }
    r.du = r.u;
    r.dv = r.v;
    p->blocks[p->block_count++] = r;
}

static void hd_rect(int x, int y, int w, int h, int u, int v, int u1, int v1, int cx, int cy,
                    int tp) {
    hd_target_rect = hd_second_triangle = NULL;
    int page = s_area_y1 >= 256;
    HdScene *p = &hd_pages[page];
    HdRect r = {.x = x,
                .y = y - 256 * page,
                .w = w,
                .h = h,
                .u = u,
                .v = v,
                .du = u1 - u,
                .dv = v1 - v,
                .cx = cx,
                .cy = cy,
                .tp = tp,
                .r = s_mod_raw ? 1.f : s_mod_r / 128.f,
                .g = s_mod_raw ? 1.f : s_mod_g / 128.f,
                .b = s_mod_raw ? 1.f : s_mod_b / 128.f};
    // PAL INTRO.EXE [9..13] scroll before the separate P4 jump [14..29].
    // Record only geometry. No atlas allocation or texture readback is needed.
    if (cx == 640 && cy >= 257 && cy <= 261 && w == 52 && h == 36 &&
        r.du == 52 && r.dv == 36 && r.y >= 2 && r.y <= 218 && s_area_x1 < 320) {
        if (p->scene == HD_LANGUAGE) return;
        if (p->scene != HD_LANGUAGE_FLAGS) hd_begin_scene(p, HD_LANGUAGE_FLAGS);
        if (p->n >= 5) {
            p->incomplete = 1;
            return;
        }
        for (int i = 0; i < p->n; ++i) {
            if (p->rect[i].cy == cy) {
                p->incomplete = 1;
                return;
            }
        }
        p->rect[p->n++] = r;
        return;
    }
    // PRERACE uses a shorter frame for Player Share than for the starting grid.
    if (!s_area_x1 && (p->scene == HD_BACKGROUND || p->scene == HD_TRACK_MENU) &&
        cx == 704 && cy == 256 && w == 72 && h == 61 && x > -72 && x < 320 &&
        r.y >= 73 && r.y <= 80) {
        if (p->share_count == 0) {
            p->share_x[0] = x;
            p->share_y = r.y;
        } else if (p->share_count == 1) {
            p->share_x[1] = x < p->share_x[0] ? x : p->share_x[0];
            if (x > p->share_x[0]) p->share_x[0] = x;
        }
        if (r.y != p->share_y) p->share_count = 3;
        if (p->share_count < 3) ++p->share_count;
        return;
    }
    if (p->scene == HD_INTERFACE && s_area_x1 >= 640) {
        if (!cx && !cy && w == 196 && h == 184) {
            p->lens = r.y;
        }
        if (cx == 320 && cy == 33 && w == 24 && h == 17) {
            // The magnifier comes from an auxiliary page. Keep its right edge clear of the
            // stats panel at x=192. For thumbnails, hd_extend_bounds adds two rows and rounds
            // to four-row bands. Start at 144 after expansion to keep the last panel row
            // intact.
            p->model_type = HD_MAGNIFIER;
            hd_extend_bounds(p, (HdVolume){.top = 64, .right = 188, .bottom = 256});
            hd_extend_bounds(p, (HdVolume){.left = 188, .top = 146, .right = 320, .bottom = 196});
        }
        x -= 640;
        r.x = x;
        // Keep photos and film rails as separate layers, including when
        // the game changes a clipped photo from a quad to a rectangle.
        // Buttons have a flat section, sometimes zero rows high, followed by corners and edges
        // tiled in units of eight. Move the button once even if the cursor changes the tile
        // colors.
        if (cx < 0) {
            r.x -= 8;
            r.y -= 8;
            r.w += 16;
            r.h += 16;
        } else if (p->n && cx == 64 && ((w == 8 && h == 8) || hd_is_text_line(r))) {
            HdRect f = p->rect[p->n - 1];
            if (f.cx < 0 && r.x >= f.x && r.y >= f.y && r.x + w <= f.x + f.w &&
                r.y + h <= f.y + f.h) {
                return;
            }
        }
    } else if (hd_is_grid_tile(r)) {
        if (p->scene != HD_WORLD_MAP) {
            hd_begin_scene(p, HD_WORLD_MAP);
        }
    } else if (w == 64 && h == 64 && cx == 960 && x == 256 && r.y == 192) {
        hd_begin_scene(p, HD_BACKGROUND);
    } else if (w == 56 && h == 40 && x == 132 && cx == 640 && (cy == 262 || cy == 263)) {
        hd_begin_scene(p, HD_LANGUAGE);
    } else if (p->scene == HD_BACKGROUND || p->scene == HD_CARDS) {
        if (p->scene == HD_BACKGROUND && p->n == 20 && !s_area_x1 && !p->faces) {
            hd_record_block(p, r, page);
        }
        if (cx == 432 && cy == 10 && p->portraits < 8) {
            p->photos[p->portraits++] = r;
            return;
        }
        // In PAL results the winner's frame precedes the trophy faces. The top bar and
        // subsequent draws appear in front.
        if (p->scene == HD_BACKGROUND && p->n == 20 && cx == 896 && cy == 256 && w == 100 &&
            h == 133) {
            p->results_stage = 1;
        }
        if (p->results_stage && p->volume.shadows >= 12 && w == 36 && h == 25 && cx == 832 &&
            cy == 15) {
            p->scene = HD_TROPHY;
            if (p->isolated) {
                p->isolated = hd_capture_layer(page, 1);
            }
            p->n = 0;
        } else if (cx == 704 && cy == 256 && w == 240 && h == 200) {
            p->scene = HD_DRIVING_SCHOOL;
        } else if (hd_is_card(r)) {
            p->scene = HD_CARDS;
        } else if ((w == 200 && h == 136 && cx == 576) ||
                   (w == 36 && h == 25 && cx == 832 && cy == 15)) {
            p->scene = HD_TRACK_MENU;
        } else if (cx != 960 || w != 64 || h != 64) {
            return;
        }
    } else if (!p->scene || p->scene == HD_LANGUAGE || p->scene == HD_LANGUAGE_FLAGS ||
               p->scene == HD_DRIVING_SCHOOL ||
               p->scene == HD_INTERFACE || cx < 0) {
        return;
    }
    if (p->scene == HD_TRACK_MENU && !p->model_type && cx == 832 && w == 24 && h == 17) {
        if (cy == 22) {
            p->results = 1;
        }
        if (cy == 27) {
            p->model_type = HD_PAD_SHARING;
        }
        if (cy == 20) {
            p->results = 1;
            p->model_type = HD_BOXES;
        }
        if (cy == 18) {
            p->model_type = HD_PRIZE;
        }
    }
    // Save each credits glyph before grouping lines. A difference mask cannot detect white ink
    // on white.
    if (p->results && p->credits == 1 && cx == 832 && cy == 2) {
        p->credits = hd_capture_layer(page, 2) ? 2 : 0;
    }
    if (p->credits == 2 && cx == 832 && cy == 2) {
        if (p->glyph_count >= HD_MAX_GLYPHS) {
            p->credits = 0;
        } else {
            hd_target_rect = &p->glyphs[p->glyph_count++];
            *hd_target_rect = r;
        }
    }
    if (p->credits == 2 && cx == 832 && cy >= 51 && cy <= 54) {
        p->credits = 3;
    }
    if (p->model_type == HD_PRIZE && p->faces && p->foreground_count < 24) {
        // Keep each glyph canvas before merging the line.
        HdRect *label = &p->labels[p->foreground_count++];
        *label = r;
        hd_target_rect = label;
    }
    if (!hd_target_rect && (p->scene == HD_INTERFACE || p->scene == HD_TRACK_MENU)) {
        hd_record_glyph(p, &r);
    }
    // Keep the shared frame for matching and preserve the game's advances.
    if ((p->scene == HD_TRACK_MENU || p->scene == HD_INTERFACE) && hd_is_text_line(r) && p->n) {
        HdRect *end = &p->rect[p->n - 1];
        if (end->cx == cx && end->cy == cy && end->y == r.y && end->h == h &&
            (cx != 64 || (x + w + 10 >= end->x && end->x + end->w + 10 >= x))) {
            int right = end->x + end->w;
            if (end->x > x) {
                end->x = x;
            }
            end->w = (right > x + w ? right : x + w) - end->x;
            hd_extend_line(end, r);
            return;
        }
    }
    if (p->n >= HD_MAX_RECTS) {
        p->scene = HD_NONE;
        p->n = 0;
        return;
    }
    // A saved map tile, card or panel is a composite of several draws. Keep
    // its finished pixels. All individual sprites use the actual GL batch.
    int composite = p->scene == HD_BACKGROUND || p->scene == HD_LANGUAGE ||
                    hd_is_card(r) || (cx == 704 && cy == 256);
    if (!hd_target_rect && cx >= 0 && !composite) {
        hd_target_rect = &p->rect[p->n];
    }
    p->rect[p->n++] = r;
}

static void hd_page(int x, int y, int w, int h, int lx, int ly, int lw, int lh) {
    hd_pending_scene = NULL;
    if ((y != 0 && y != 256) || lw <= 0 || lh <= 0) {
        return;
    }
    HdScene *p = &hd_pages[y / 256];
    if (p->scene == HD_INTERFACE ? x != 640 : (x || !p->n || !p->scene)) {
        return;
    }
    if (p->scene == HD_WORLD_MAP ? (w != 640 || h != 512 || p->n < 40) : (w != 320 || h != 256)) {
        return;
    }
    if (p->scene == HD_BACKGROUND && p->n != 20) {
        return;
    }
    p->lx = lx;
    p->ly = ly;
    p->lw = lw;
    p->lh = lh;
    hd_pending_scene = p;
}

// A culled first shadow may lack a matching projection. The 64 ordered
// rays can stand alone only when the remaining car still fits the centre.
static int hd_prize_rays(const HdScene *p, int page) {
    if (p->model_type != HD_PRIZE || p->star != 64 || p->faces <= 64 ||
        p->faces > HD_FACES || p->foreground_count > 1) return 0;
    if (p->foreground_count) {
        HdRect r = p->labels[0];
        if (r.cx != 384 || r.cy != 137 || r.w > 16 || r.h > 16 ||
            abs(r.x - 160) > 12 || abs(r.y - 128) > 12) return 0;
    }
    for (int i = 0; i < p->faces; ++i) {
        const HdFace *f = &hd_page_faces[page][i];
        if (i < 64) {
            if (f->page != -1 || f->index != -1) return 0;
            continue;
        }
        if (f->page != 6 || f->cx != 384) return 0;
        for (int k = 0; k < 3; ++k) {
            if (abs((int16_t)f->xy[k] - 160) > 12 ||
                abs((int16_t)(f->xy[k] >> 16) - 128) > 12) return 0;
        }
    }
    return 1;
}

static void hd_submit_scene(int slot, int race) {
    HdScene *p = hd_pending_scene;
    hd_pending_scene = NULL;
    if ((unsigned)slot >= PT_MAX_SLOTS) {
        return;
    }
    hd_begin_scene(&hd_scene_slots[slot].scene_data, HD_NONE);
    hd_trophy_landed = !race && p && p->scene == HD_TROPHY && p->volume.bottom >= 185;
    if (race) {
        hd_pages[0].scene = hd_pages[1].scene = HD_NONE;
    } else if (p && (p->incomplete || (p->faces && !s_vram) ||
                     !hd_can_publish((int)(p - hd_pages)))) {
        // Drop only this interpolation pair. The next page starts fresh.
        hd_scene_slots[slot].scene_data.incomplete = 1;
        p->scene = HD_NONE;
    } else if (p) {
        int page = (int)(p - hd_pages);
        if (p->background) {
            hd_exchange_canvas(&hd_background_pages[page], &hd_backgrounds[slot]);
        }
        if (p->atlas) {
            hd_exchange_canvas(&hd_canvas_pages[page], &hd_canvas_slots[slot]);
        }
        if (p->scene != HD_TRACK_MENU || (p->faces && p->model_type != HD_BOXES))
            p->results = 0;
        if (p->faces) {
            int ready = p->isolated && p->scene == HD_TRACK_MENU;
            if (!ready || !hd_match_projections(slot, page, p->model_type, p->faces, p->star)) {
                p->faces = ready && hd_prize_rays(p, page) &&
                           hd_match_projections(slot, page, HD_PRIZE, 64, 64) ? 64 : 0;
                if (p->faces) p->foreground_count = 0;
            }
        }
        if (p->faces || (p->results && (p->credits == 3 || p->results_background == 1)))
            hd_submit_trophy(page, slot);
        hd_scene_slots[slot].scene_data = *p;
        if (p->scene == HD_TROPHY && p->isolated) {
            hd_submit_trophy(page, slot);
        }
        /* The private mirror is stable here. The consumer must never fetch a palette from a
         * page being drawn. */
        if (p->faces) {
            memcpy(hd_scene_slots[slot].pixels, s_vram, sizeof hd_scene_slots[slot].pixels);
        }
        p->scene = HD_NONE;
    }
    hd_target_rect = hd_second_triangle = NULL;
}
