#include "draws.inc"

// Upload geometry once per frame pair at any multiplier.
static void hd_menu_texture(GLuint id, int format, int w, int h, GLenum channel, GLenum type) {
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, channel, type, NULL);
}

static void hd_menu_init(void) {
    hd.menu = build_program(layers, menus);
    glGenTextures(5, hd.layer_textures);
    hd_menu_texture(hd.layer_textures[0], PSXGL_R16UI, VRAM_W, VRAM_H, PSXGL_RED_INTEGER,
                    GL_UNSIGNED_SHORT);
    hd_menu_texture(hd.layer_textures[1], 0x8814 /* RGBA32F */, HD_DRAW_COLUMNS, HD_MAX_DRAWS,
                    GL_RGBA, GL_FLOAT);
}

static void hd_upload_draws(int slot, int n, GLuint a, GLuint b) {
    HdScene *p = &hd_scene_slots[slot].scene_data;
    int w = p->scene == HD_WORLD_MAP ? 640 : 320, h = w * 4 / 5;
    GLuint g = hd.menu;
    p_glUseProgram(g);
    p_glUniform1i(p_glGetUniformLocation(g, "map_replay"), p->scene == HD_WORLD_MAP);
    hd_bind_texture(g, 0, "previous_frame", a);
    hd_bind_texture(g, 1, "next_frame", b);
    hd_bind_texture(g, 3, "draws", hd.layer_textures[1]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HD_DRAW_COLUMNS, n, GL_RGBA, GL_FLOAT, hd_draws);
    hd_bind_texture(g, 8, "atlas", hd.atlas ? hd.atlas : a);
    hd_bind_texture(g, 9, "next_atlas", p->atlas ? p->atlas : b);
    // A recycled slot may still hold another scene's clean page. Use
    // screen coordinates when the only safe fallback is the native image.
    int screen_copy = hd.map_ready || (!p->background && !hd.results);
    GLuint background = hd.map_ready ? hd.layer_textures[3] :
                        p->background ? hd_backgrounds[slot].tex : a;
    hd_bind_texture(g, 5, "background", background);
    p_glUniform1i(p_glGetUniformLocation(g, "copy_mode"), screen_copy);
    p_glUniform1i(p_glGetUniformLocation(g, "results"), hd.results);
    if (hd.results) {
        hd_bind_texture(g, 5, "background", hd_trophy_slots[slot].tex);
    }
    // Keep a complete, non-attached sampler during the ID passes.
    hd_bind_texture(g, 4, "masks", a);
    p_glUniform2f(p_glGetUniformLocation(g, "dimensions"), w, h);
    p_glUniform4f(p_glGetUniformLocation(g, "frame"), p->lx, p->ly, (float)p->lw / w,
                  (float)p->lh / h);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 0);
}

// With only sprite layers the fragment shader consults endpoint IDs solely
// to preserve stationary pixels. Clip both ID passes, including occluders,
// to that region. The sweep and the intermediate draws still use the full
// viewport. Composites and 3D overlays need the complete visibility map.
static void hd_clip_ids(const HdScene *p, int n) {
    float width = p->scene == HD_WORLD_MAP ? 640.f : 320.f, height = width * .8f;
    float x0 = width, y0 = height, x1 = 0, y1 = 0;
    for (int i = 0; i < n; ++i) {
        const float (*v)[4] = hd_draws[i].values;
        if (v[3][3] != HD_MODE_CANVAS || v[5][2] <= 0 || v[6][2] <= 0) return;
        if (memcmp(v[0], v[1], sizeof v[0])) continue;
        x0 = fminf(x0, v[0][0]);
        y0 = fminf(y0, v[0][1]);
        x1 = fmaxf(x1, v[0][0] + v[0][2]);
        y1 = fmaxf(y1, v[0][1] + v[0][3]);
    }
    int left = (int)floorf(x0 * p->lw / width) - 1;
    int top = (int)floorf(y0 * p->lh / height) - 1;
    int right = (int)ceilf(x1 * p->lw / width) + 1;
    int bottom = (int)ceilf(y1 * p->lh / height) + 1;
    glEnable(GL_SCISSOR_TEST);
    glScissor(left, top, right > left ? right - left : 0, bottom > top ? bottom - top : 0);
}

static int hd_prepare_menu(int slot, int n, GLuint a, GLuint b, int sprites) {
    hd_upload_draws(slot, n, a, b);
    HdScene *p = &hd_scene_slots[slot].scene_data;
    GLuint g = hd.menu;
    if (hd.mask_width != p->lw || hd.mask_height != p->lh) {
        hd.mask_width = hd.mask_height = 0;
        hd_menu_texture(hd.layer_textures[2], GL_RGBA8, p->lw, p->lh, GL_RGBA, GL_UNSIGNED_BYTE);
        glBindTexture(GL_TEXTURE_2D, a);
        if (glGetError() != GL_NO_ERROR) return 0;
        hd.mask_width = p->lw;
        hd.mask_height = p->lh;
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             hd.layer_textures[2], 0);
    int ok = p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glViewport(0, 0, p->lw, p->lh);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glClearColor(0, 0, 0, 1);
        p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 1);
        int passes = p->scene == HD_TROPHY ? 1 : 2;
        if (sprites) hd_clip_ids(p, n);
        for (int i = 0; i < passes; ++i) {
            glColorMask(!i, !i, i, i);
            p_glUniform1f(p_glGetUniformLocation(g, "phase"), (float)i);
            glDrawArrays(GL_TRIANGLES, 0, (hd.credits_scroll ? hd.masks : n) * 6);
        }
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (sprites) glDisable(GL_SCISSOR_TEST);
        if (passes==2 && !hd.credits_scroll) {
            // Mark the union of swept rectangles in a spare bit. OR keeps
            // both endpoint IDs intact, including under translucent layers.
            p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 3);
            glEnable(GL_COLOR_LOGIC_OP);
            glLogicOp(GL_OR);
            glDrawArrays(GL_TRIANGLES, 0, n * 6);
            glLogicOp(GL_COPY);
            glDisable(GL_COLOR_LOGIC_OP);
        }
    }
    if (ok && p->scene == HD_WORLD_MAP) {
        // The clean interface page is not live on the map. Reuse its
        // RGBA8 storage, never the platform-dependent window alpha.
        if (hd.map_ready || p->background) {
            ok = 0;
        } else {
            p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0,
                                     GL_TEXTURE_2D, hd.layer_textures[3], 0);
            ok = p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) ==
                 PSXGL_FRAMEBUFFER_COMPLETE;
        }
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glViewport(p->lx, p->ly, p->lw, p->lh);
    hd_bind_texture(g, 4, "masks", hd.layer_textures[2]);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 0);
    return ok;
}

// Premultiplied contributions let opaque, average, additive and quarter
// additive texels share a draw. Subtraction needs the reverse equation.
// Finish each such sprite before the next layer can cover it.
static void hd_draw_layers(int first, int count) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    int end = first + count;
    for (int i = first; i < end; ++i) {
        if (hd_draws[i].values[7][2] != 3) continue;
        glDrawArrays(GL_TRIANGLES, first * 6, (i + 1 - first) * 6);
        p_glBlendEquationSeparate(PSXGL_FUNC_REVERSE_SUBTRACT, PSXGL_FUNC_ADD);
        p_glUniform1i(p_glGetUniformLocation(hd.menu, "pass_index"), 2);
        glDrawArrays(GL_TRIANGLES, i * 6, 6);
        p_glUniform1i(p_glGetUniformLocation(hd.menu, "pass_index"), 0);
        p_glBlendEquationSeparate(PSXGL_FUNC_ADD, PSXGL_FUNC_ADD);
        first = i + 1;
    }
    if (first < end) glDrawArrays(GL_TRIANGLES, first * 6, (end - first) * 6);
    glDisable(GL_BLEND);
}
