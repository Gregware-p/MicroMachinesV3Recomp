/* Le compositeur possède le slot jusqu'à pt_submit, puis le présentateur
 * jusqu'à sa clôture GPU. Les textures suivent les mêmes barrières.
 * Aucun pointeur sur les bitmaps temporaires de l'hôte ne change de fil. */
typedef struct {
    int x0, y0, x1, y1;
} HdRectangleOsd;

typedef struct {
    GLuint jeu;
    unsigned generation;
    int nombre; // -1 si le contenu du slot ne permet pas l'interpolation
    HdRectangleOsd zones[OVERLAY_COUNT];
} HdOsd;

static HdOsd hd_osd[PT_MAX_SLOTS];

static void hd_osd_debut(int slot) {
    if ((unsigned)slot < PT_MAX_SLOTS) hd_osd[slot].nombre = 0;
}

static void hd_osd_fermer(void) {
    for (int i = 0; i < PT_MAX_SLOTS; ++i) {
        if (hd_osd[i].jeu) glDeleteTextures(1, &hd_osd[i].jeu);
    }
    memset(hd_osd, 0, sizeof(hd_osd));
}

// Avant le premier panneau opaque, conserver le jeu seul. La composition
// normale reste disponible pour les captures et pour la trame originale.
static void hd_osd_zone(int x, int y, int w, int h, int ww, int wh) {
    int slot = pt_current();
    if ((unsigned)slot >= PT_MAX_SLOTS) return;
    HdOsd *o = &hd_osd[slot];
    if (o->nombre < 0) return;
    if (o->nombre >= OVERLAY_COUNT || ww != s_pts_w[slot] || wh != s_pts_h[slot]) {
        o->nombre = -1;
        return;
    }
    HdRectangleOsd r = {x < 0 ? 0 : x, y < 0 ? 0 : y, x + w, y + h};
    if (r.x1 > ww) r.x1 = ww;
    if (r.y1 > wh) r.y1 = wh;
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    if (!o->nombre) {
        if (!o->jeu || o->generation != s_pts_gen[slot]) {
            if (o->jeu) glDeleteTextures(1, &o->jeu);
            o->jeu = make_tex(s_pt_format, ww, wh, GL_RGBA, GL_UNSIGNED_BYTE);
            o->generation = s_pts_gen[slot];
        } else {
            glBindTexture(GL_TEXTURE_2D, o->jeu);
        }
        if (!o->jeu) {
            glBindTexture(GL_TEXTURE_2D, s_osd_tex);
            o->nombre = -1;
            return;
        }
        GLint lecture;
        glGetIntegerv(0x8CAA /* READ_FRAMEBUFFER_BINDING */, &lecture);
        p_glBindFramebuffer_raw(PSXGL_READ_FRAMEBUFFER, s_pts_fbo[slot]);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, ww, wh);
        p_glBindFramebuffer_raw(PSXGL_READ_FRAMEBUFFER, (GLuint)lecture);
        glBindTexture(GL_TEXTURE_2D, s_osd_tex);
    }
    o->zones[o->nombre++] = r;
}

// Seules les copies servant au calcul du mouvement et des fonds doivent
// lire le jeu sans les panneaux. Le FBO de lecture appartient au présentateur.
static void hd_osd_lire_composition(int slot) {
    if (hd_osd[slot].nombre > 0)
        p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0,
                                 GL_TEXTURE_2D, s_pts_tex[slot], 0);
}

static int hd_osd_lire_jeu(int slot) {
    const HdOsd *o = &hd_osd[slot];
    if (o->nombre <= 0) return o->nombre == 0;
    // Un redimensionnement entre deux panneaux peut remplacer la cible.
    if (o->generation != s_pts_gen[slot]) return 0;
    p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, o->jeu, 0);
    if (p_glCheckFramebufferStatus(PSXGL_READ_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE)
        return 1;
    hd_osd_lire_composition(slot);
    return 0;
}

// Copier les pixels finaux à l'identique, même si deux panneaux se recouvrent.
static void hd_osd_superposer(int slot) {
    const HdOsd *o = &hd_osd[slot];
    for (int i = 0; i < o->nombre; ++i) {
        const HdRectangleOsd r = o->zones[i];
        p_glBlitFramebuffer(r.x0, r.y0, r.x1, r.y1, r.x0, r.y0, r.x1, r.y1,
                            GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
}
