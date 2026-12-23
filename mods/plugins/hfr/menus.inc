#include "draws.inc"

/* Upload geometry once per frame pair at any multiplier. Each page uses masks of up to 640 by
 * 512 pixels. */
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
    hd_menu_texture(hd.layer_textures[1], 0x8814 /* RGBA32F */, 6, HD_MAX_DRAWS, GL_RGBA, GL_FLOAT);
    hd_menu_texture(hd.layer_textures[2], GL_RGBA8, 1280, 512, GL_RGBA, GL_UNSIGNED_BYTE);
}

static void hd_upload_draws(int slot, int n, GLuint a, GLuint b) {
    HdScene *p = &hd_scene_slots[slot].scene_data;
    int w = p->scene == HD_WORLD_MAP ? 640 : 320, h = w * 4 / 5;
    GLuint g = hd.menu;
    p_glUseProgram(g);
    hd_bind_texture(g, 0, "previous_frame", a);
    hd_bind_texture(g, 1, "next_frame", b);
    hd_bind_texture(g, 2, "vram", hd.layer_textures[0]);
    if (hd_needs_vram(p)) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VRAM_W, VRAM_H, PSXGL_RED_INTEGER,
                        GL_UNSIGNED_SHORT, hd_scene_slots[slot].pixels);
    }
    hd_bind_texture(g, 3, "draws", hd.layer_textures[1]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 6, n, GL_RGBA, GL_FLOAT, hd_draws);
    hd_bind_texture(g, 8, "atlas", hd.atlas);
    hd_bind_texture(g, 5, "background",
                    hd.map_ready ? hd.layer_textures[3] : hd_backgrounds[slot].tex);
    p_glUniform1i(p_glGetUniformLocation(g, "copy_mode"), hd.map_ready);
    p_glUniform1i(p_glGetUniformLocation(g, "results"), hd.results);
    if (hd.results) {
        hd_bind_texture(g, 5, "background", hd_trophy_slots[slot].tex);
    }
    hd_bind_texture(g, 4, "masks", 0);
    p_glUniform2f(p_glGetUniformLocation(g, "dimensions"), w, h);
    p_glUniform4f(p_glGetUniformLocation(g, "frame"), p->lx, p->ly, (float)p->lw / w,
                  (float)p->lh / h);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 0);
}

static int hd_prepare_menu(int slot, int n, GLuint a, GLuint b) {
    hd_upload_draws(slot, n, a, b);
    HdScene *p = &hd_scene_slots[slot].scene_data;
    int w = p->scene == HD_WORLD_MAP ? 640 : 320, h = w * 4 / 5;
    GLuint g = hd.menu;
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             hd.layer_textures[2], 0);
    int ok = p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 1);
        int passes = p->scene == HD_TROPHY ? 1 : 2;
        for (int i = 0; i < passes; ++i) {
            glViewport(i * 640, 0, w, h);
            p_glUniform1f(p_glGetUniformLocation(g, "phase"), (float)i);
            glDrawArrays(GL_TRIANGLES, 0, (hd.credits_scroll ? hd.masks : n) * 6);
        }
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glViewport(p->lx, p->ly, p->lw, p->lh);
    hd_bind_texture(g, 4, "masks", hd.layer_textures[2]);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 0);
    return ok;
}
