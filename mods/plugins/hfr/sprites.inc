// Render thread. Pack only the sprite occurrences on this page.
// The normal texture shader samples the bound image, including cache-only hits,
// UV windows, subrects, mirroring, native VRAM and the live palette. Its third
// pass writes unmodulated RGB and a class (empty, blended, opaque).
typedef struct {
    int x, y, height;
} HdShelf;

typedef struct {
    int first, x, y, w, h;
} HdStamp;

typedef struct {
    HdShelf shelves[128];
    HdShelf *reserved;
    int rows, scale, clear, count, first, stamps;
    HdStamp stamp[32];
    float vertices[TEXBATCH_MAXV][TEXV];
} HdCanvasBatch;

static HdCanvasBatch hd_batches[2];
static GLint hd_footprint = -1;

static void hd_reset_canvases(int page) {
    HdCanvasBatch *b = hd_batches + page;
    b->rows = b->count = b->stamps = 0;
    b->clear = 1;
    hd_second_triangle = NULL;
}

// Publication follows the producer's GPU fence. Never transfer an atlas
// that still has pending vertices or issue extra draws after the fence.
static int hd_can_publish(int page) {
    HdCanvasBatch *b = hd_batches + page;
    return !b->count && (!hd_pages[page].atlas || !b->clear);
}

// Keep the full logical viewport so growth never changes coordinates, even
// for pending vertices. A dense page can outgrow the initial half of the
// atlas. Expand it once and retain the larger surface until a size change.
static int hd_grow_canvas(HdSurface *s, HdScene *p, int clear) {
    HdSurface full = {0};
    if (!hd_surface(&full, s->w, s->w)) return 0;
    if (!clear) {
        glDisable(GL_SCISSOR_TEST);
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, full.fbo);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s->fbo);
        p_glBlitFramebuffer(0, 0, s->w, s->h, 0, 0, s->w, s->h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        p_glBindFramebuffer(PSXGL_FRAMEBUFFER, 0);
    }
    for (int i = 0; i < p->n; i++)
        if (p->rect[i].source) p->rect[i].source = full.tex;
    for (int i = 0; i < p->glyph_count; i++)
        if (p->glyphs[i].source) p->glyphs[i].source = full.tex;
    for (int i = 0; i < p->foreground_count; i++)
        if (p->labels[i].source) p->labels[i].source = full.tex;
    hd_free_surface(s);
    *s = full;
    p->atlas = s->tex;
    return 1;
}

static int hd_reserve_canvas(int page, HdRect *r) {
    HdScene *p = hd_pages + page;
    HdCanvasBatch *b = hd_batches + page;
    HdSurface *s = hd_canvas_pages + page;
    if (!p->atlas) {
        // Roughly three screens of space. Adapt sampling density to the
        // previous viewport, independently of PNG resolution and pack size.
        int width = p->scene == HD_WORLD_MAP ? 640 : 320;
        int side = width * 8 / 5;
        int scale = p->lw > 0 ? 1 + (p->lw - 1) / width : 2;
        int limit = s_gl_max_dim < 4096 ? s_gl_max_dim : 4096;
        if (scale > limit / side) scale = limit / side;
        int size = side * scale;
        if (scale < 1 || (s->w != size && !hd_surface(s, size, size / 2))) return 0;
        b->scale = scale;
        p->atlas = s->tex;
    }
    if (r->w <= 0 || r->h <= 0 || r->w > s->w / b->scale || r->h > s->w / b->scale)
        return 0;
    r->tw = r->w * b->scale;
    r->th = r->h * b->scale;
    HdShelf *row = NULL;
    for (int i = 0; i < b->rows; i++) {
        HdShelf *candidate = b->shelves + i;
        if (candidate->height >= r->th && candidate->x + r->tw <= s->w &&
            (!row || candidate->height < row->height))
            row = candidate;
    }
    if (!row) {
        if (b->rows >= (int)(sizeof b->shelves / sizeof b->shelves[0])) return 0;
        row = b->shelves + b->rows;
        int y = b->rows ? row[-1].y + row[-1].height : 0;
        if (y + r->th > s->w) return 0;
        if (y + r->th > s->h && !hd_grow_canvas(s, p, b->clear)) return 0;
        *row = (HdShelf){0, y, r->th};
        ++b->rows;
    }
    r->source = s->tex;
    r->tu = row->x;
    r->tv = row->y;
    b->reserved = row;
    row->x += r->tw;
    return 1;
}

// A batch has one set of bindings and a stable VRAM snapshot. Share only
// complete rectangle pairs with identical shader inputs except position.
// Each occurrence keeps its own clip, position, blend and painter order.
static void hd_share_rect(HdCanvasBatch *b, HdRect *r) {
    int first = b->count - 6;
    if (first < 0 || b->first != first) return;
    for (int i = 0; i < b->stamps; ++i) {
        HdStamp s = b->stamp[i];
        if (s.w != r->tw || s.h != r->th) continue;
        int k = 0;
        while (k < 6 && !memcmp(b->vertices[first + k] + 2, b->vertices[s.first + k] + 2,
                                (TEXV - 2) * sizeof(float))) ++k;
        if (k == 6) {
            b->reserved->x -= r->tw;
            r->tu = s.x;
            r->tv = s.y;
            b->count = first;
            return;
        }
    }
    if (b->stamps < (int)(sizeof b->stamp / sizeof b->stamp[0]))
        b->stamp[b->stamps++] = (HdStamp){first, r->tu, r->tv, r->tw, r->th};
}

static void hd_source_rect(const int *x, const int *y, int cx, int cy, int semi, float dy,
                           const float *vertices) {
    int second = hd_target_rect == NULL;
    HdRect *r = second ? hd_second_triangle : hd_target_rect;
    hd_target_rect = hd_second_triangle = NULL;
    if (!r || !s_pt_on) return;
    int page = s_area_y1 >= 256;
    HdScene *p = hd_pages + page;
    HdCanvasBatch *b = hd_batches + page;
    int ox = p->scene == HD_INTERFACE ? 640 : 0, oy = page * 256;
    int left = r->x + ox, top = r->y + oy;
    if (p->incomplete || p->scene == HD_NONE) return;
    // A GP0 quad sends the shared diagonal in reverse order compared
    // with a rectangle. A culled second triangle has no coverage.
    int a = second && y[0] != top, opposite = 1 - a;
    int matches = r->cx == cx && r->cy == cy &&
                  x[a] == left + (second ? r->w : 0) && y[a] == top &&
                  x[opposite] == left + (second ? 0 : r->w) &&
                  y[opposite] == top + (second ? r->h : 0) &&
                  x[2] == x[a] && y[2] == top + r->h;
    if (second && !s_prim_rect && !matches) return;
    // Never invent a silhouette when the destination stencil is part of
    // visibility or the primitive is not a rectangular mapping.
    if (!matches || s_mask_check ||
        (second && (r->source != p->atlas || r->blend != semi + 1)) ||
        (!second && !hd_reserve_canvas(page, r))) {
        p->incomplete = 1;
        return;
    }
    if (!second) {
        b->first = b->count;
        r->dy = dy;
        r->blend = semi + 1;
        r->clip[0] = s_area_x1 - ox;
        r->clip[1] = s_area_y1 - oy;
        r->clip[2] = s_area_x2 + 1 - ox;
        r->clip[3] = s_area_y2 + 1 - oy;
        if (s_pass_active) {
            if (r->clip[0] < s_pass_x - ox) r->clip[0] = s_pass_x - ox;
            if (r->clip[1] < s_pass_y - oy) r->clip[1] = s_pass_y - oy;
            if (r->clip[2] > s_pass_x + s_pass_w - ox) r->clip[2] = s_pass_x + s_pass_w - ox;
            if (r->clip[3] > s_pass_y + s_pass_h - oy) r->clip[3] = s_pass_y + s_pass_h - oy;
        }
        hd_second_triangle = r;
    }
    // Rectangles can cross a batch boundary. Queue each submitted triangle
    // with its own GL bindings, UV limits and texture window.
    if (b->count + 3 > TEXBATCH_MAXV) {
        p->incomplete = 1;
        return;
    }
    HdSurface *s = hd_canvas_pages + page;
    for (int k = 0; k < 3; k++) {
        float *v = b->vertices[b->count++];
        memcpy(v, vertices + k * TEXV, TEXV * sizeof(float));
        int px = r->tu + (x[k] - left) * b->scale;
        int py = r->tv + (y[k] - top) * b->scale;
        // Undo the guest sample shift for atlas placement only.
        v[0] = (float)px * VRAM_W / s->w - s_shift_hr;
        v[1] = (float)py * VRAM_H / s->w - s_shift_hr;
        if (hd_native_preview) v[25] = 0; // The HD logo is an offscreen copy.
    }
    if (second && s_prim_rect) hd_share_rect(b, r);
}

// Called with the normal program, samplers, VAO and buffer bound, immediately
// before the original vertex upload. Do not modify the game's batch or VRAM.
static void hd_flush_canvases(void) {
    for (int page = 0; page < 2; page++) {
        HdCanvasBatch *b = hd_batches + page;
        if (!b->count) continue;
        int count = b->count;
        b->count = b->stamps = 0;
        if (hd_pages[page].incomplete) continue;
        HdSurface *s = hd_canvas_pages + page;
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s->fbo);
        glViewport(0, 0, s->w, s->w);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_STENCIL_TEST);
        if (b->clear) {
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            b->clear = 0;
        }
        p_glUniform1i(s_uSemipass, 3);
        // Restore the guest sample offset in UV space along both derivatives.
        // The texture footprint is measured in original HR pixels.
        p_glUniform2f(hd_footprint, (float)b->scale / s_hr_scale, b->scale * s_shift_hr);
        p_glBufferData(PSXGL_ARRAY_BUFFER, count * sizeof b->vertices[0], b->vertices,
                       PSXGL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, count);
        p_glUniform1i(s_uSemipass, 0);
        hr_begin(1);
    }
}
