#include "dessins.inc"

/* Un seul envoi de la géométrie par paire, quel que soit le multiplicateur.
 * Les masques font 640 x 512 au maximum par page. */
static void hd_menu_texture(GLuint id, int format, int w, int h, GLenum canal, GLenum type) {
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, canal, type, NULL);
}

static void hd_menu_init(void) {
    hd.menu = build_program(plans, menus);
    glGenTextures(5, hd.calques);
    hd_menu_texture(hd.calques[0], PSXGL_R16UI, VRAM_W, VRAM_H, PSXGL_RED_INTEGER, GL_UNSIGNED_SHORT);
    hd_menu_texture(hd.calques[1], 0x8814 /* RGBA32F */, 6, HD_DESSINS, GL_RGBA, GL_FLOAT);
    hd_menu_texture(hd.calques[2], GL_RGBA8, 1280, 512, GL_RGBA, GL_UNSIGNED_BYTE);
}

static void hd_charger_dessins(int slot, int n, GLuint a, GLuint b) {
    HdPlan *p = &hd_plans[slot].plan;
    int w = p->scene == HD_CARTE ? 640 : 320, h = w * 4 / 5;
    GLuint g = hd.menu;
    p_glUseProgram(g);
    hd_lier(g, 0, "precedent", a);
    hd_lier(g, 1, "suivant", b);
    hd_lier(g, 2, "memoire", hd.calques[0]);
    if (hd_besoin_vram(p)) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VRAM_W, VRAM_H, PSXGL_RED_INTEGER, GL_UNSIGNED_SHORT,
                        hd_plans[slot].pixels);
    }
    hd_lier(g, 3, "dessins", hd.calques[1]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 6, n, GL_RGBA, GL_FLOAT, hd_dessins);
    hd_lier(g, 8, "atlas", hd.atlas);
    hd_lier(g, 5, "fond", hd.carte ? hd.calques[3] : hd_fonds[slot].tex);
    p_glUniform1i(p_glGetUniformLocation(g, "copie"), hd.carte);
    p_glUniform1i(p_glGetUniformLocation(g, "bilan"), hd.bilan);
    if (hd.bilan) {
        hd_lier(g, 5, "fond", hd_coupes[slot].tex);
    }
    hd_lier(g, 4, "masques", 0);
    p_glUniform2f(p_glGetUniformLocation(g, "taille"), w, h);
    p_glUniform4f(p_glGetUniformLocation(g, "cadre"), p->lx, p->ly, (float)p->lw / w, (float)p->lh / h);
    p_glUniform1i(p_glGetUniformLocation(g, "passe"), 0);
}

static int hd_menu_preparer(int slot, int n, GLuint a, GLuint b) {
    hd_charger_dessins(slot, n, a, b);
    HdPlan *p = &hd_plans[slot].plan;
    int w = p->scene == HD_CARTE ? 640 : 320, h = w * 4 / 5;
    GLuint g = hd.menu;
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             hd.calques[2], 0);
    int ok = p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        p_glUniform1i(p_glGetUniformLocation(g, "passe"), 1);
        int passes = p->scene == HD_TROPHEE ? 1 : 2;
        for (int i = 0; i < passes; ++i) {
            glViewport(i * 640, 0, w, h);
            p_glUniform1f(p_glGetUniformLocation(g, "phase"), (float)i);
            glDrawArrays(GL_TRIANGLES, 0, (hd.rouleau ? hd.masques : n) * 6);
        }
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glViewport(p->lx, p->ly, p->lw, p->lh);
    hd_lier(g, 4, "masques", hd.calques[2]);
    p_glUniform1i(p_glGetUniformLocation(g, "passe"), 0);
    return ok;
}
