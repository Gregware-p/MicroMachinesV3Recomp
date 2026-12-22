/* Une seule liste par intervalle. L'ordre de dessin provient du jeu.
 * Pour les faces qui apparaissent, reprendre aussi la pose calculée par
 * la GTE quand la face était encore de dos. */
static float hd_noeuds[HD_FACES * 2][7][4];

// Conserver le même lissage des arêtes à chaque phase. Une seule
// surface de travail, indépendante du nombre d'images à produire.
enum { HD_RELIEF_X = 1920, HD_RELIEF_Y = 1536 };

static void hd_texture_relief(void) {
    hd_menu_texture(hd.relief, GL_RGBA8, HD_RELIEF_X, HD_RELIEF_Y, GL_RGBA, GL_UNSIGNED_BYTE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

#include "raccord.inc"

static void hd_preparer_faces(int slot, GLuint a, GLuint b, int n, HdVolume v, int plans2d,
                              int libelles) {
    GLuint g = hd.volumes;
    p_glUseProgram(g);
    hd_lier(g, 0, "precedent", a);
    hd_lier(g, 1, "suivant", b);
    hd_lier(g, 2, "memoire", hd.calques[0]);
    if (!plans2d && !libelles) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VRAM_W, VRAM_H, PSXGL_RED_INTEGER, GL_UNSIGNED_SHORT,
                        hd_plans[slot].pixels);
    }
    hd_lier(g, 6, "faces", hd.faces);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 7, n, GL_RGBA, GL_FLOAT, hd_noeuds);
    hd_lier(g, 7, "support", hd_coupes[slot].tex);
    hd_lier(g, 8, "relief", 0);
    p_glUniform1i(p_glGetUniformLocation(g, "plans2d"), plans2d);
    p_glUniform4f(p_glGetUniformLocation(g, "limites"), v.gauche - 2, v.haut - 2, v.droite + 2,
                  v.bas + 2);
}

static int hd_dessiner_faces(const HdPlan *p, int n, float phase, int plans2d) {
    GLuint g = hd.volumes;
    p_glUseProgram(g);
    hd_lier(g, 8, "relief", 0);
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hd.relief,
                             0);
    if (p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) != PSXGL_FRAMEBUFFER_COMPLETE) {
        p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
        return 0;
    }
    glViewport(0, 0, HD_RELIEF_X, HD_RELIEF_Y);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    p_glUniform1f(p_glGetUniformLocation(g, "phase"), phase);
    p_glUniform1i(p_glGetUniformLocation(g, "passe"), 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_CULL_FACE);
    glFrontFace(GL_CW);
    glDrawArrays(GL_TRIANGLES, 0, n * 3);
    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glViewport(p->lx, p->ly, p->lw, p->lh);
    if (!plans2d) {
        glClear(GL_COLOR_BUFFER_BIT);
    }
    hd_lier(g, 8, "relief", hd.relief);
    p_glUniform1i(p_glGetUniformLocation(g, "passe"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    return 1;
}
