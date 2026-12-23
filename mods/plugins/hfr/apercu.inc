/* Le raccourci est traité au même endroit que les raccourcis du portage.
 * Drainer le rendu avant de changer de vue. Garder le suivi des uploads
 * et les textures HD chargées, même pendant l'affichage natif. */
static int hd_natif;
static void hd_carte_reset(void);
static void hd_reprendre_textures(void) {
    hd_carte_reset();
}

void hd_basculer(void) {
    if (!gpu_hd_textures_replacements_enabled()) {
        return;
    }
    gl_renderer_invalidate_present();
    hd_natif = !hd_natif;
}

typedef struct {
    GLuint tex, fbo;
    int w, h;
} HdSurface;

static void hd_source_rect(int x, int y, int w, int h, int cx, int cy, int semi, float dy,
                           const GpuHdTextureImage *image);

// Les textures du cache du jeu peuvent être évincées avant l'échange
// suivant. Garder une copie immuable des petits canevas avec leur alpha.
enum { HD_ATLAS = 4096 };

typedef struct {
    uint64_t cle, generation;
    int x, y;
} HdCase;

static struct {
    GLuint tex;
    int n, x, y, ligne;
    HdCase cases[512];
} hd_atlas;

static const HdCase *hd_canevas(const GpuHdTextureImage *im) {
    for (int i = 0; i < hd_atlas.n; i++) {
        HdCase *c = hd_atlas.cases + i;
        if (c->cle == im->cache_key && c->generation == im->generation) {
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
        hd_atlas.y += hd_atlas.ligne;
        hd_atlas.ligne = 0;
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
    HdCase *c = &hd_atlas.cases[hd_atlas.n++];
    *c = (HdCase){im->cache_key, im->generation, hd_atlas.x, hd_atlas.y};
    hd_atlas.x += w;
    if (h > hd_atlas.ligne) {
        hd_atlas.ligne = h;
    }
    return c;
}

static HdSurface hd_reduction, hd_logo, hd_fonds[PT_MAX_SLOTS];
static HdSurface hd_entree[2], hd_coupes[PT_MAX_SLOTS];
static int hd_logo_pret, hd_carte_prete;

static void hd_liberer(HdSurface *s) {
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
    hd_liberer(s);
    s->tex = make_tex(GL_RGBA8, w, h, GL_RGBA, GL_UNSIGNED_BYTE);
    if (!s->tex || !make_fbo(&s->fbo, s->tex, 0)) {
        hd_liberer(s);
        return 0;
    }
    s->w = w;
    s->h = h;
    return 1;
}

static void hd_carte_reset(void) {
    hd_carte_prete = hd_logo_pret = 0;
    memset(&s_mmv3_map, 0, sizeof s_mmv3_map);
}

static void hd_fin_apercu(void) {
    if (hd_atlas.tex) {
        glDeleteTextures(1, &hd_atlas.tex);
    }
    memset(&hd_atlas, 0, sizeof hd_atlas);
    hd_liberer(&hd_reduction);
    hd_liberer(&hd_logo);
    for (int i = 0; i < 2; ++i) {
        hd_liberer(&hd_entree[i]);
    }
    for (int i = 0; i < PT_MAX_SLOTS; ++i) {
        hd_liberer(&hd_fonds[i]);
        hd_liberer(&hd_coupes[i]);
    }
    hd_logo_pret = hd_carte_prete = hd_natif = 0;
}

// Pendant la chute le socle parcourt jusqu'à 48 lignes en un seul pas.
// Conserver côte à côte le décor et le décor avec la coupe, avant le HUD.
static int hd_isoler(int page, int apres) {
    int S = s_hr_scale, y = page * 256;
    int seul = apres == 2, w = seul ? 1920 : 960, h = seul ? 1536 : 768;
    int x = seul ? 0 : apres * w;
    if (!s_ctx || s_hiw || !s_hr_fbo || S <= 1) {
        return 0;
    }
    flush_flat_batch();
    flush_tex_batch();
    HdSurface *s = &hd_entree[page];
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

// La page de dessin et le slot présenté n'alternent pas au même moment.
static void hd_transmettre_coupe(int page, int slot) {
    HdSurface libre = hd_coupes[slot];
    hd_coupes[slot] = hd_entree[page];
    hd_entree[page] = libre;
}

// En vue native, le logo HD est utile uniquement pour un éventuel retour
// en HD pendant la sélection. Enregistrer son dessin sur une cible séparée.
static int hd_est_logo(const int *x, const int *y) {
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

static void hd_logo_hors_ecran(int n, int semi, int dmode) {
    int S = s_hr_scale;
    hd_logo_pret = 0;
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
            hd_logo_pret = 1;
        }
        hr_begin(1);
    }
    for (int i = 0; i < n; ++i) {
        s_tb[i * TEXV + 25] = 0;
    }
    bind_textured_resources(s_raw_tex, s_raw_tex, 0);
    p_glBufferData(PSXGL_ARRAY_BUFFER, (ptrdiff_t)(n * TEXV * sizeof(float)), s_tb, PSXGL_STREAM_DRAW);
}

static void hd_garder_reduction(int x, int y, int w, int h) {
    int S = s_hr_scale;
    hd_carte_prete = hd_surface(&hd_reduction, w * S, h * S);
    p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
    p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s_scratch_fbo);
    if (hd_carte_prete) {
        glBindTexture(GL_TEXTURE_2D, hd_reduction.tex);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, x * S, y * S, w * S, h * S);
    }
}

// Un fond pur par slot. Les libellés qui s'écartent découvrent les pixels
// de la carte déjà assombrie, y compris derrière une ligne entière de texte.
static void hd_garder_fond(int x, int y, int S) {
    int i = pt_current();
    if ((unsigned)i >= PT_MAX_SLOTS || s_hiw) {
        return;
    }
    HdSurface *s = &hd_fonds[i];
    if (hd_surface(s, 960, 768)) {
        glDisable(GL_SCISSOR_TEST);
        p_glBindFramebuffer(PSXGL_READ_FRAMEBUFFER, s_hr_fbo);
        p_glBindFramebuffer(PSXGL_DRAW_FRAMEBUFFER, s->fbo);
        p_glBlitFramebuffer(x * S, y * S, (x + 320) * S, (y + 256) * S, 0, 0, s->w, s->h,
                            GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    p_glBindFramebuffer(PSXGL_FRAMEBUFFER, 0);
}
