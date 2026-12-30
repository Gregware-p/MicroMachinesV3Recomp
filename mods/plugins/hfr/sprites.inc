// Render thread. Pack only the sprite occurrences on this page.
// The normal texture shader samples the bound image, including cache-only hits,
// UV windows, subrects, mirroring, native VRAM and the live palette. Compiled
// a second time with HFR_CAPTURE, it writes unmodulated RGB and a class (empty,
// blended, opaque). The game keeps the framework's program, text for text: one
// more early return there made Apple's compiler draw the shadows black.
#include "sampling.inc"

typedef struct {
    int first, x, y, w, h;
} HdStamp;

enum { HD_REUSE_SLOTS = 512 };

typedef struct {
    uint64_t key, generation;
    int mode, blend, x, y, w, h;
} HdSourceStamp;

typedef struct {
    HdLayout layout;
    HdShelf *reserved;
    int scale, clear, count, first, stamps;
    HdStamp stamp[32];
    HdSourceStamp saved[HD_REUSE_SLOTS], pending;
    int reused;
    float vertices[TEXBATCH_MAXV][TEXV];
} HdCanvasBatch;

static HdCanvasBatch hd_batches[2];
static GLuint hd_capture_prog;
static GLint hd_capture_aniso, hd_capture_accurate, hd_capture_shift, hd_footprint;

// With the options of this session, on a new context.
static void hd_make_capture(void) {
    static const char define[] = "#version 330\n#define HFR_CAPTURE 1\n";
    hd_capture_prog = 0;
    if (!mmv3_hfr.menus) return;
    const char *body = strchr(TEX_FS, '\n') + 1;
    char *code = malloc(sizeof define + strlen(body));
    if (!code) return;
    strcpy(code, define);
    strcat(code, body);
    const GLuint p = build_program_ex(TEX_VS, code, 1);
    free(code);
    if (!p) return;
    p_glUseProgram(p);
    p_glUniform1i(p_glGetUniformLocation(p, "u_vram"), 0);
    p_glUniform1i(p_glGetUniformLocation(p, "u_palette"), 1);
    p_glUniform1i(p_glGetUniformLocation(p, "u_hd_texture"), 2);
    p_glUniform1f(p_glGetUniformLocation(p, "u_xhalf"), 512.f);
    p_glUniform1f(p_glGetUniformLocation(p, "u_xscale"), 1.f);
    hd_capture_aniso = p_glGetUniformLocation(p, "u_aniso");
    hd_capture_accurate = p_glGetUniformLocation(p, "u_accurate");
    hd_capture_shift = p_glGetUniformLocation(p, "u_shift");
    hd_footprint = p_glGetUniformLocation(p, "u_hfr_footprint");
    p_glUseProgram(0);
    hd_capture_prog = p;
}

static void hd_reset_canvases(int page) {
    HdCanvasBatch *b = hd_batches + page;
    b->layout = (HdLayout){0};
    b->count = b->stamps = 0;
    b->clear = 1;
    memset(b->saved, 0, sizeof b->saved);
    hd_second_triangle = NULL;
}

static int hd_valid_sources(const HdSurface *s, const HdRect *rect, int count, int grid) {
    for (int i = 0; i < count; ++i) {
        const HdRect *r = &rect[i];
        if (!r->source) {
            // Composite layers may come from a finished frame. The map
            // grid has no clean auxiliary page to substitute for a tile.
            if (r->tw || r->th || (grid && hd_is_grid_tile(*r))) return 0;
            continue;
        }
        if (r->source != s->tex ||
            !hd_canvas_contains(s->w, s->h, r->tu, r->tv, r->tw, r->th)) return 0;
    }
    return 1;
}

// Publication follows the producer's GPU fence. Never transfer an atlas
// that still has pending vertices or issue extra draws after the fence.
static int hd_can_publish(int page) {
    HdCanvasBatch *b = hd_batches + page;
    const HdScene *p = hd_pages + page;
    const HdSurface *s = hd_canvas_pages + page;
    if (b->count || (p->atlas && (b->clear || s->tex != p->atlas))) return 0;
    if (!p->atlas) return p->scene != HD_WORLD_MAP;
    return hd_valid_sources(s, p->rect, p->n, p->scene == HD_WORLD_MAP) &&
           hd_valid_sources(s, p->glyphs, p->glyph_count, 0) &&
           hd_valid_sources(s, p->labels, p->foreground_count, 0);
}

// Geometry uses a fixed logical viewport. Growing either dimension leaves
// queued triangles and every previously allocated texel at the same address.
static int hd_fit_canvas(HdSurface *s, HdScene *p, HdCanvasBatch *b, int right, int bottom) {
    if (right <= s->w && bottom <= s->h) return 1;
    int w = s->w, h = s->h;
    if (w < 1 || h < 1) return 0;
    while (w < right) w *= 2;
    while (h < bottom) h *= 2;
    if (w > b->layout.width) w = b->layout.width;
    if (h > b->layout.height) h = b->layout.height;
    HdSurface full = {0};
    if (!hd_surface(&full, w, h)) return 0;
    if (!b->clear) {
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
    s->base = b->layout.side;
    p->atlas = s->tex;
    return 1;
}

static int hd_place_canvas(int page, HdRect *r, int w, int h, int extra) {
    HdCanvasBatch *b = hd_batches + page;
    HdShelf *row = hd_find_shelf(&b->layout, w, h, extra);
    if (!row) return 0;
    HdScene *p = hd_pages + page;
    HdSurface *s = hd_canvas_pages + page;
    if (!hd_fit_canvas(s, p, b, row->x + w, row->y + h)) return 0;
    r->source = s->tex;
    r->tu = row->x;
    r->tv = row->y;
    r->tw = w;
    r->th = h;
    b->reserved = row;
    hd_commit_shelf(&b->layout, row, w, extra);
    return 1;
}

// Complete, immutable replacements can recur across many GL batches. The
// other modes depend on live VRAM or a palette and keep batch-local reuse.
static int hd_reusable(const HdRect *r, const GpuHdTextureImage *im, const float *v) {
    return s_prim_rect && !s_projected_uv_valid && !s_pq_valid && !s_pc_valid &&
           im->alpha_mode >= 2 && im->alpha_mode <= 4 && v[20] == 0 &&
           r->u == im->origin_u && r->v == im->origin_v &&
           r->du > 0 && r->dv > 0 && (uint32_t)r->du == im->source_width &&
           (uint32_t)r->dv == im->source_height &&
           r->u >= 0 && r->v >= 0 && r->u + r->du <= 256 && r->v + r->dv <= 256;
}

static HdSourceStamp *hd_stamp_slot(HdCanvasBatch *b, uint64_t key) {
    return &b->saved[(key ^ (key >> 32)) & (HD_REUSE_SLOTS - 1)];
}

static int hd_reserve_canvas(int page, HdRect *r, const GpuHdTextureImage *im,
                             const float *v, int semi) {
    HdScene *p = hd_pages + page;
    HdCanvasBatch *b = hd_batches + page;
    HdSurface *s = hd_canvas_pages + page;
    if (!p->atlas) {
        HdLayout *layout = &b->layout;
        int width = p->scene == HD_WORLD_MAP ? 640 : 320;
        int side = width * 8 / 5;
        int scale = p->lw > 0 ? 1 + (p->lw - 1) / width : 2;
        layout->width = s_gl_max_dim < HD_CANVAS_LIMIT ? s_gl_max_dim : HD_CANVAS_LIMIT;
        if (scale > layout->width / side) scale = layout->width / side;
        if (scale < 1) return 0;
        b->scale = scale;
        layout->side = side * scale;
        layout->height = layout->side + HD_CANVAS_LIMIT;
        if (layout->height > s_gl_max_dim) layout->height = s_gl_max_dim;
        if (s->base != layout->side && !hd_surface(s, layout->side, layout->side / 2)) return 0;
        s->base = layout->side;
        p->atlas = s->tex;
    }
    if (r->w <= 0 || r->h <= 0 || r->w > b->layout.side / b->scale || r->h > b->layout.side / b->scale)
        return 0;
    int cw = r->w * b->scale, ch = r->h * b->scale;
    b->reused = b->pending.mode = r->precise = 0;
    if (!hd_native_preview && im->alpha_mode) {
        int w = hd_source_extent(v[2], v[TEXV + 2], v[2*TEXV + 2], im->width, im->source_width);
        int h = hd_source_extent(v[3], v[TEXV + 3], v[2*TEXV + 3], im->height, im->source_height);
        int share = hd_reusable(r, im, v);
        if (share) {
            const HdSourceStamp *hit = hd_stamp_slot(b, im->cache_key);
            if (hit->mode == im->alpha_mode && hit->key == im->cache_key &&
                hit->generation == im->generation && hit->blend == semi &&
                hit->w == w && hit->h == h) {
                r->tu = hit->x;
                r->tv = hit->y;
                r->tw = w;
                r->th = h;
                r->source = s->tex;
                b->reused = r->precise = 1;
                b->pending = *hit;
                return 1;
            }
        }
        if (hd_place_canvas(page, r, w, h, w > cw || h > ch)) {
            r->precise = 1;
            if (share)
                b->pending = (HdSourceStamp){im->cache_key, im->generation, im->alpha_mode,
                                            semi, r->tu, r->tv, w, h};
            return 1;
        }
    }
    // A large pack must not displace the compact captures or force a
    // native texture. Keep using the bound image at the viewport density.
    return hd_place_canvas(page, r, cw, ch, 0);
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
                           const float *vertices, const GpuHdTextureImage *image) {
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
        (!second && !hd_reserve_canvas(page, r, image, vertices, semi))) {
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
    if (second && b->pending.mode &&
        (image->cache_key != b->pending.key || image->generation != b->pending.generation ||
         image->alpha_mode != b->pending.mode || !hd_reusable(r, image, vertices))) {
        // A pair with different bindings must never publish a shared canvas.
        if (b->reused) p->incomplete = 1;
        b->pending.mode = 0;
    }
    if (b->reused) return;
    // Rectangles can cross a batch boundary. Queue each submitted triangle
    // with its own GL bindings, UV limits and texture window.
    if (b->count + 3 > TEXBATCH_MAXV) {
        p->incomplete = 1;
        return;
    }
    for (int k = 0; k < 3; k++) {
        float *v = b->vertices[b->count++];
        memcpy(v, vertices + k * TEXV, TEXV * sizeof(float));
        int px = r->tu + (x[k] == left ? 0 : r->tw);
        int py = r->tv + (y[k] == top ? 0 : r->th);
        // Undo the guest shift for placement. Only compact captures restore
        // it in UV space. A full-resolution texel is centered in its cell.
        v[0] = (float)px * VRAM_W / b->layout.width - s_shift_hr;
        v[1] = (float)py * VRAM_H / b->layout.height - s_shift_hr;
        if (r->precise) v[26] = 32.f; // Capture-only flag, never in the game batch.
        if (hd_native_preview) v[25] = 0; // The HD logo is an offscreen copy.
    }
    if (second && s_prim_rect) {
        hd_share_rect(b, r);
        if (b->pending.mode) {
            b->pending.x = r->tu;
            b->pending.y = r->tv;
            *hd_stamp_slot(b, b->pending.key) = b->pending;
        }
    }
}

// Called with the normal program, samplers, VAO and buffer bound, immediately
// before the original vertex upload. Do not modify the game's batch or VRAM.
static void hd_flush_canvases(void) {
    for (int page = 0; page < 2; page++) {
        HdCanvasBatch *b = hd_batches + page;
        if (!b->count) continue;
        int count = b->count;
        b->count = b->stamps = 0;
        if (!hd_capture_prog) hd_pages[page].incomplete = 1;
        if (hd_pages[page].incomplete) continue;
        HdSurface *s = hd_canvas_pages + page;
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s->fbo);
        glViewport(0, 0, b->layout.width, b->layout.height);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_STENCIL_TEST);
        if (b->clear) {
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            b->clear = 0;
        }
        p_glUseProgram(hd_capture_prog);
        p_glUniform1i(hd_capture_aniso, s_tex_aniso);
        p_glUniform1i(hd_capture_accurate, s_accurate_blend);
        p_glUniform1f(hd_capture_shift, s_shift_hr);
        // Restore the guest sample offset in UV space along both derivatives.
        // The texture footprint is measured in original HR pixels.
        p_glUniform2f(hd_footprint, (float)b->scale / s_hr_scale, b->scale * s_shift_hr);
        p_glBufferData(PSXGL_ARRAY_BUFFER, count * sizeof b->vertices[0], b->vertices,
                       PSXGL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, count);
        p_glUseProgram(s_tex_prog);
        hr_begin(1);
    }
}
