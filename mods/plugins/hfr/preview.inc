/* Handle the preview key with the other host shortcuts. Drain the render queue before
 * switching views. Keep tracking uploads and retain HD textures during native preview. */
static int hd_native_preview;
static void hd_reset_map(void);
static void hd_restore_textures(void) { hd_reset_map(); }

void hd_toggle_preview(void) {
    if (!gpu_hd_textures_replacements_enabled()) {
        return;
    }
    gl_renderer_invalidate_present();
    hd_native_preview = !hd_native_preview;
}

typedef struct {
    GLuint tex, fbo;
    int w, h;
} HdSurface;

static void hd_source_rect(int x, int y, int w, int h, int cx, int cy, int semi, float dy,
                           const GpuHdTextureImage *image);

// The game may evict a texture before the next swap. Keep an immutable copy of each small
// canvas, including its alpha channel.
enum { HD_ATLAS = 4096 };

typedef struct {
    uint64_t key, generation;
    int x, y;
} HdAtlasEntry;

static struct {
    GLuint tex;
    int n, x, y, row_height;
    HdAtlasEntry entries[512];
} hd_atlas;

static const HdAtlasEntry *hd_cache_canvas(const GpuHdTextureImage *im) {
    for (int i = 0; i < hd_atlas.n; i++) {
        HdAtlasEntry *c = hd_atlas.entries + i;
        if (c->key == im->cache_key && c->generation == im->generation) {
            return c;
        }
    }
    int w = im->width, h = im->height;
    if (!im->rgba || hd_atlas.n >= 512 || w <= 0 || h <= 0 || w > HD_ATLAS || h > HD_ATLAS ||
        im->stride != 4u * (uint32_t)w || s_gl_max_dim < HD_ATLAS) {
        return NULL;
    }
    if (hd_atlas.x + w > HD_ATLAS) {
        hd_atlas.x = 0;
        hd_atlas.y += hd_atlas.row_height;
        hd_atlas.row_height = 0;
    }
    if (hd_atlas.y + h > HD_ATLAS) {
        return NULL;
    }
    p_glActiveTexture(PSXGL_TEXTURE0 + 2);
    if (!hd_atlas.tex) {
        glGenTextures(1, &hd_atlas.tex);
        glBindTexture(GL_TEXTURE_2D, hd_atlas.tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, HD_ATLAS, HD_ATLAS, 0, GL_RGBA, GL_UNSIGNED_BYTE,
                     NULL);
    } else {
        glBindTexture(GL_TEXTURE_2D, hd_atlas.tex);
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, hd_atlas.x, hd_atlas.y, w, h, GL_RGBA, GL_UNSIGNED_BYTE,
                    im->rgba);
    p_glActiveTexture(PSXGL_TEXTURE0);
    HdAtlasEntry *c = &hd_atlas.entries[hd_atlas.n++];
    *c = (HdAtlasEntry){im->cache_key, im->generation, hd_atlas.x, hd_atlas.y};
    hd_atlas.x += w;
    if (h > hd_atlas.row_height) {
        hd_atlas.row_height = h;
    }
    return c;
}

static HdSurface hd_downscale, hd_logo, hd_backgrounds[PT_MAX_SLOTS];
static HdSurface hd_trophy_pages[2], hd_trophy_slots[PT_MAX_SLOTS];
static int hd_logo_ready, hd_map_ready;

static void hd_free_surface(HdSurface *s) {
    if (s->fbo) {
        p_glDeleteFramebuffers(1, &s->fbo);
    }
    if (s->tex) {
        glDeleteTextures(1, &s->tex);
    }
    *s = (HdSurface){0};
}

static int hd_surface(HdSurface *s, int w, int h) {
    if (w <= 0 || h <= 0 || w > s_gl_max_dim || h > s_gl_max_dim) {
        return 0;
    }
    if (s->tex && s->w == w && s->h == h) {
        return 1;
    }
    hd_free_surface(s);
    s->tex = make_tex(GL_RGBA8, w, h, GL_RGBA, GL_UNSIGNED_BYTE);
    if (!s->tex || !make_fbo(&s->fbo, s->tex, 0)) {
        hd_free_surface(s);
        return 0;
    }
    s->w = w;
    s->h = h;
    return 1;
}

static void hd_reset_map(void) {
    hd_map_ready = hd_logo_ready = 0;
    memset(&s_mmv3_map, 0, sizeof s_mmv3_map);
}

static void hd_close_preview(void) {
    if (hd_atlas.tex) {
        glDeleteTextures(1, &hd_atlas.tex);
    }
    memset(&hd_atlas, 0, sizeof hd_atlas);
    hd_free_surface(&hd_downscale);
    hd_free_surface(&hd_logo);
    for (int i = 0; i < 2; ++i) {
        hd_free_surface(&hd_trophy_pages[i]);
    }
    for (int i = 0; i < PT_MAX_SLOTS; ++i) {
        hd_free_surface(&hd_backgrounds[i]);
        hd_free_surface(&hd_trophy_slots[i]);
    }
    hd_logo_ready = hd_map_ready = hd_native_preview = 0;
}

// The trophy base can fall 48 rows in one field. Capture the scene with and without the trophy
// before drawing the HUD.
static int hd_capture_layer(int page, int layer) {
    int S = s_hr_scale, y = page * 256;
    int standalone = layer == 2, w = standalone ? 1920 : 960, h = standalone ? 1536 : 768;
    int x = standalone ? 0 : layer * w;
    if (!s_ctx || s_hiw || !s_hr_fbo || S <= 1) {
        return 0;
    }
    flush_flat_batch();
    flush_tex_batch();
    HdSurface *s = &hd_trophy_pages[page];
    int ok = hd_surface(s, 1920, h);
    if (ok) {
        glDisable(GL_SCISSOR_TEST);
        p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s->fbo);
        p_glBlitFramebuffer(0, y * S, 320 * S, (y + 256) * S, x, 0, x + w, h, GL_COLOR_BUFFER_BIT,
                            GL_LINEAR);
    }
    p_glBindFramebuffer(PSXGL_FRAMEBUFFER, 0);
    return ok;
}

// Draw pages and presentation slots switch at different times.
static void hd_submit_trophy(int page, int slot) {
    HdSurface spare = hd_trophy_slots[slot];
    hd_trophy_slots[slot] = hd_trophy_pages[page];
    hd_trophy_pages[page] = spare;
}

// The player can switch back to HD during selection. Render the HD logo to a separate target
// while native preview is active.
static int hd_is_logo(const int *x, const int *y) {
    if (s_hiw || s_hr_scale <= 1 || s_mask_check || s_mask_set || s_area_x1 || s_area_y1 ||
        s_area_x2 != 639 || s_area_y2 != 511) {
        return 0;
    }
    for (int i = 0; i < 3; ++i) {
        if ((x[i] != 432 && x[i] != 622) || (y[i] != 16 && y[i] != 78)) {
            return 0;
        }
    }
    return 1;
}

static void hd_draw_logo_offscreen(int n, int semi, int dmode) {
    int S = s_hr_scale;
    hd_logo_ready = 0;
    if (n == 6 && !dmode && !s_mask_check && !s_tb_mask && s_tb[0] == 432 && s_tb[1] == 16 &&
        s_tb[5 * TEXV] == 622 && s_tb[5 * TEXV + 1] == 78) {
        if (hd_surface(&hd_logo, 190 * S, 62 * S)) {
            glDisable(GL_SCISSOR_TEST);
            p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
            p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, hd_logo.fbo);
            p_glBlitFramebuffer(432 * S, 16 * S, 622 * S, 78 * S, 0, 0, 190 * S, 62 * S,
                                GL_COLOR_BUFFER_BIT, GL_NEAREST);
            glViewport(-432 * S, -16 * S, VRAM_W * S, VRAM_H * S);
            bind_textured_resources(s_raw_tex, s_raw_tex, s_tb_hd_tex);
            tex_draw_passes_ex(n, semi, 0, 0, 0, 0);
            hd_logo_ready = 1;
        }
        hr_begin(1);
    }
    for (int i = 0; i < n; ++i) {
        s_tb[i * TEXV + 25] = 0;
    }
    bind_textured_resources(s_raw_tex, s_raw_tex, 0);
    p_glBufferData(PSXGL_ARRAY_BUFFER, (ptrdiff_t)(n * TEXV * sizeof(float)), s_tb,
                   PSXGL_STREAM_DRAW);
}

static void hd_capture_downscale(int x, int y, int w, int h) {
    int S = s_hr_scale;
    hd_map_ready = hd_surface(&hd_downscale, w * S, h * S);
    p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
    p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s_scratch_fbo);
    if (hd_map_ready) {
        glBindTexture(GL_TEXTURE_2D, hd_downscale.tex);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x * S, y * S, w * S, h * S);
    }
}

// Keep a clean background per slot. Sliding labels reveal the dimmed map even when they
// uncover an entire line of text.
static void hd_capture_background(int x, int y, int S) {
    int i = pt_current();
    if ((unsigned)i >= PT_MAX_SLOTS || s_hiw) {
        return;
    }
    HdSurface *s = &hd_backgrounds[i];
    if (hd_surface(s, 960, 768)) {
        glDisable(GL_SCISSOR_TEST);
        p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s->fbo);
        p_glBlitFramebuffer(x * S, y * S, (x + 320) * S, (y + 256) * S, 0, 0, s->w, s->h,
                            GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    p_glBindFramebuffer(PSXGL_FRAMEBUFFER, 0);
}
