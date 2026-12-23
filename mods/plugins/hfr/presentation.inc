/* Inclus uniquement dans la copie OpenGL privée du moteur à deux multitaps.
 * Le fil de présentation possède les deux images et le champ de mouvement.
 * Aucun accès à la RAM du jeu ou aux manettes depuis ce fil. */
#include "programmes.h"
#include "horloge.inc"
#include "osd.inc"

typedef struct {
    int course;
    uint32_t numero, pal, generation;
    int natif;
} HdSource;

static HdSource hd_replay, hd_slots[PT_MAX_SLOTS];

// À appeler uniquement depuis l'émulation. Une commande différée transporte
// son propre horodatage et sa propre copie des projections.
static HdSource hd_source_courante(void) {
    HdSource source = {.course = PSX_GCS_ACTIVE(), .pal = (uint32_t)s_frame_count};
    return source;
}

// Un seul indice de slot pour l'image et ses métadonnées. Le moteur assure
// le transfert de propriété avec pt_submit_at puis la clôture GPU de retour.
static void hd_publier(int slot) {
    if ((unsigned)slot >= PT_MAX_SLOTS) {
        return;
    }
    int differe = rth_replaying();
    HdSource source = differe ? hd_replay : hd_source_courante();
    source.natif = hd_natif;
    source.generation = hd_generation;
    if (!differe) {
        hd_recevoir_pose(&hd_calcul, hd_octets_pose(source.course));
    }
    hd_transmettre(slot, source.course);
    hd_slots[slot] = source;
}

static struct {
    GLuint programme, interpolation, menu, calques[5], vao, fbo;
    GLuint image[2], champ[5];
    GLuint volumes, faces, relief, atlas;
    int doublon, bilan, rouleau, masques;
    int largeur, hauteur, champ_w, champ_h, multiple, historique, erreur, natif, carte, reference;
    HdHorloge horloge;
    uint32_t pal, generation;
} hd;

static void hd_lier(GLuint programme, int unite, const char *nom, GLuint texture);
#include "menus.inc"
#include "volumes.inc"

static void gl_window_swap(void);

static void hd_close(void) {
    if (hd.programme) {
        p_glDeleteProgram(hd.programme);
    }
    if (hd.interpolation) {
        p_glDeleteProgram(hd.interpolation);
    }
    if (hd.menu) {
        p_glDeleteProgram(hd.menu);
    }
    if (hd.volumes) {
        p_glDeleteProgram(hd.volumes);
    }
    glDeleteTextures(1, &hd.faces);
    glDeleteTextures(1, &hd.relief);
    glDeleteTextures(5, hd.calques);
    if (hd.vao) {
        p_glDeleteVertexArrays(1, &hd.vao);
    }
    if (hd.fbo) {
        p_glDeleteFramebuffers(1, &hd.fbo);
    }
    glDeleteTextures(2, hd.image);
    glDeleteTextures(5, hd.champ);
    memset(&hd, 0, sizeof hd);
    memset(&hd_avant_menu, 0, sizeof hd_avant_menu);
    memset(&hd_ancien, 0, sizeof hd_ancien);
}

static void hd_init(void) {
    const int n = mmv3_hfr.multiple;
    if (n < 2 || !p_glGenerateMipmap || !p_glDeleteProgram) {
        return;
    }
    const char *vs = "#version 330 core\nout vec2 uv;\n"
                     "void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
                     "gl_Position=vec4(uv*2.-1.,0.,1.);}";
    hd.programme = build_program(vs, mouvement);
    hd.interpolation = build_program(vs, intervalle);
    if (!hd.programme || !hd.interpolation) {
        goto echec;
    }
    p_glGenVertexArrays(1, &hd.vao);
    p_glBindVertexArray(hd.vao);
    p_glGenFramebuffers(1, &hd.fbo);
    glGenTextures(2, hd.image);
    glGenTextures(5, hd.champ);
    hd_menu_init();
    hd.volumes = build_program(sommets, volumes);
    glGenTextures(1, &hd.faces);
    glGenTextures(1, &hd.relief);
    if (!hd.menu || !hd.volumes || !hd.vao || !hd.fbo || !hd.faces || !hd.relief) {
        goto echec;
    }
    hd_texture_relief();
    hd_menu_texture(hd.faces, 0x8814, 7, 2 * HD_FACES, GL_RGBA, GL_FLOAT);
    glDisable(GL_DITHER);
    if (glGetError() != GL_NO_ERROR) {
        goto echec;
    }
    hd.multiple = n;
    fprintf(stdout, "High Frame Rate: OpenGL x%d (%d fps)\n", n, HD_HZ * n);
    return;
echec:
    fprintf(stderr, "High Frame Rate: OpenGL setup failed, using 50 Hz\n");
    hd_close();
}

static void hd_texture(GLuint id, int w, int h, int image) {
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                    image == 1 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); /* CLAMP_TO_EDGE */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glTexImage2D(GL_TEXTURE_2D, 0, image ? GL_RGBA8 : 0x881A /* RGBA16F */, w, h, 0, GL_RGBA,
                 image ? GL_UNSIGNED_BYTE : GL_FLOAT, NULL);
}

static void hd_lier(GLuint programme, int unite, const char *nom, GLuint texture) {
    p_glActiveTexture(PSXGL_TEXTURE0 + unite);
    glBindTexture(GL_TEXTURE_2D, texture);
    p_glUniform1i(p_glGetUniformLocation(programme, nom), unite);
}

static void hd_afficher(int slot, int phase, uint64_t date) {
    uint64_t now = rt_now_ns();
    if (date > now) {
        SDL_DelayPrecise(date - now);
    }
    gl_window_swap();
}

static void hd_zone(GLuint programme, const float zone[4]) {
    p_glUniform4f(p_glGetUniformLocation(programme, "zone"), zone[0], zone[1], zone[2], zone[3]);
}

static void hd_projection(const char *nom, const HdPlan *p, HdVolume v) {
    float x = p->lw / (320.f * hd.largeur), y = p->lh / (256.f * hd.hauteur);
    p_glUniform4f(
        p_glGetUniformLocation(hd.interpolation, nom), (float)p->lx / hd.largeur + v.gauche * x,
        (float)p->ly / hd.hauteur + (256 - v.bas) * y, (v.droite - v.gauche) * x, (v.bas - v.haut) * y);
}

static void hd_contours(const HdPlan *a, const HdPlan *b) {
    GLint axe = p_glGetUniformLocation(hd.interpolation, "axe");
    if (!b) {
        p_glUniform2f(axe, 0, 0);
        return;
    }
    float limites[64][4];
    for (int i = 0; i < 64; i++) {
        HdBord x = a->bords[i], y = b->bords[i];
        float dx = b->lw / (320.f * hd.largeur), base = (float)b->lx / hd.largeur;
        limites[i][0] = base + x.gauche * dx;
        limites[i][1] = base + x.droite * dx;
        limites[i][2] = base + y.gauche * dx;
        limites[i][3] = base + y.droite * dx;
    }
    p_glUniform4fv(p_glGetUniformLocation(hd.interpolation, "bandes[0]"), 64, &limites[0][0]);
    p_glUniform2f(axe, (float)(b->ly + b->lh) / hd.hauteur, 64.f * hd.hauteur / b->lh);
}

static void hd_champ(GLuint a, GLuint b, int w, int h, int cw, int ch, const float zone[4]) {
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glUseProgram(hd.programme);
    hd_zone(hd.programme, zone);
    hd_lier(hd.programme, 0, "precedent", a);
    hd_lier(hd.programme, 1, "suivant", b);
    for (int niveau = 4; niveau >= 0; --niveau) {
        glViewport(0, 0, cw >> niveau, ch >> niveau);
        hd_lier(hd.programme, 2, "champ", niveau == 4 ? 0 : hd.champ[niveau + 1]);
        p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                 hd.champ[niveau], 0);
        if (p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) != PSXGL_FRAMEBUFFER_COMPLETE) {
            hd.erreur = 1;
            hd.horloge.prochain = 0;
            fprintf(stderr, "HD-Next: cible OpenGL indisponible, retour a 50 Hz\n");
            break;
        }
        p_glUniform1i(p_glGetUniformLocation(hd.programme, "niveau"), niveau);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
}

static void hd_mouvement(GLuint a, GLuint b, const float zone[4], int superpose, int zoom) {
    p_glUseProgram(hd.interpolation);
    hd_zone(hd.interpolation, zone);
    p_glUniform1i(p_glGetUniformLocation(hd.interpolation, "superpose"), superpose);
    hd_lier(hd.interpolation, 0, "precedent", a);
    hd_lier(hd.interpolation, 1, "suivant", b);
    // Les unités 2 à 5 restent disponibles pour les plans 2D simultanés.
    hd_lier(hd.interpolation, 6, "champ", hd.champ[0]);
    p_glUniform1i(p_glGetUniformLocation(hd.interpolation, "zoom"), zoom);
    hd_lier(hd.interpolation, 7, "reference", hd.calques[4]);
}

static int hd_redimensionner(int w, int h) {
    // Limiter le coût en plein écran. Un champ par niveau de la pyramide.
    int cw = w / 2, ch = h / 2;
    if (cw > 640) {
        ch = (int)((int64_t)ch * 640 / cw);
        cw = 640;
    }
    if (ch < 16) {
        ch = 16;
    }
    p_glActiveTexture(PSXGL_TEXTURE0);
    if (w != hd.largeur || h != hd.hauteur) {
        hd.champ_w = cw;
        hd.champ_h = ch;
        hd.largeur = w;
        hd.hauteur = h;
        hd.historique = 0;
        hd_texture(hd.calques[3], w, h, 2);
        hd_texture(hd.calques[4], w, h, 2);
        for (int i = 0; i < 2; ++i) {
            hd_texture(hd.image[i], w, h, 1);
        }
        for (int i = 0; i < 5; ++i) {
            hd_texture(hd.champ[i], cw >> i, ch >> i, 0);
        }
        if (glGetError() != GL_NO_ERROR) {
            return 0;
        }
    }
    return 1;
}

// Une paire appartient au présentateur pendant un seul intervalle PAL.
// Les listes de dessins et de faces sont calculées une fois pour toutes ses phases.
typedef struct {
    int plans_menu, volume, faces, libelles;
    HdVolume limites;
    float zone[4];
} HdPaire;

static int hd_dessiner_phase(const HdPlan *p, const HdPaire *paire, float phase, int scene,
                             int panneau) {
    int plans_menu = paire->plans_menu;
    int faces = paire->faces;
    int libelles = paire->libelles;
    if (plans_menu) {
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        glClear(GL_COLOR_BUFFER_BIT);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        if (hd.rouleau) {
            float ecart = .5f * ((hd.rouleau > 0) - phase);
            p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), ecart);
            glDrawArrays(GL_TRIANGLES, 6 * hd.masques, 6 * (1 + p->lettres));
        } else {
            p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), phase);
            // Les glyphes additifs partagent le mélange du panneau
            // de collection. Conserver leur place entre les plans.
            for (int i = 0; i < plans_menu;) {
                int encre = hd_dessins[i].valeurs[3][3] == HD_MODE_ENCRE;
                int fin = i + 1;
                while (fin < plans_menu && (hd_dessins[fin].valeurs[3][3] == HD_MODE_ENCRE) == encre) {
                    ++fin;
                }
                glBlendFunc(encre ? GL_ONE : GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
                glDrawArrays(GL_TRIANGLES, i * 6, (fin - i) * 6);
                i = fin;
            }
        }
        glDisable(GL_BLEND);
    }
    if (scene == HD_PISTE || paire->volume) {
        p_glUseProgram(hd.interpolation);
        glViewport(0, 0, hd.largeur, hd.hauteur);
        p_glUniform1f(p_glGetUniformLocation(hd.interpolation, "phase"), phase);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (panneau) {
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), phase);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES, 0, 6 * panneau);
        glDisable(GL_BLEND);
    }
    if (faces && !hd_dessiner_faces(p, faces, phase, plans_menu)) {
        hd.horloge.prochain = 0;
        hd.erreur = 1;
        return 0;
    }
    if (libelles) {
        // Restaurer le premier plan sur la grille des pixels affichés.
        // Le rendu des faces vient d'utiliser l'unité 8 pour le relief.
        p_glUseProgram(hd.menu);
        hd_lier(hd.menu, 8, "atlas", hd.atlas);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), 0.f);
        glDrawArrays(GL_TRIANGLES, 0, 6 * libelles);
    }
    return 1;
}

static int hd_memoriser_fond(const HdPlan *p, int scene, int continu, int w, int h) {
    // Dès qu'une page vierge est présentée, conserver son rendu final,
    // avec le même filtrage et exactement la même grille de pixels.
    if (!continu) {
        hd.carte = 0;
    }
    int collection = scene == HD_INTERFACE && p->famille == HD_LOUPE;
    if (!continu || scene != HD_INTERFACE || (!collection && !hd_modele(p->volume))) {
        hd.reference = 0;
    }
    if (collection) {
        // Mémoriser la loupe vide une fois en place, avant le défilement.
        if (hd.reference != HD_LOUPE || p->verre != 72) {
            hd.reference = 0;
        }
        if (!hd.reference && p->verre == 72 && !p->petites[0].palette && !p->grande.palette) {
            glBindTexture(GL_TEXTURE_2D, hd.calques[4]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
            hd.reference = HD_LOUPE;
        }
    } else if (scene == HD_INTERFACE && hd_modele(p->volume)) {
        HdVolume v = p->volume;
        if (hd.reference != hd_modele(v)) {
            hd.reference = 0;
        }
        // Quand le modèle se réduit à un point, conserver la page avec
        // ses boutons. Elle permet de séparer l'objet du fond lors du zoom.
        if (v.droite - v.gauche <= 1 && v.bas - v.haut <= 1) {
            glBindTexture(GL_TEXTURE_2D, hd.calques[4]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
            hd.reference = hd_modele(v);
        }
    }
    if (scene == HD_INTERFACE && !p->n && !hd_modele(p->volume) && !hd.carte) {
        glBindTexture(GL_TEXTURE_2D, hd.calques[3]);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
        hd.carte = 1;
    }
    return collection;
}

static void hd_rassembler(HdPaire *paire, const HdPlan *p, int slot) {
    int scene = p->scene;
    paire->volume = hd_zone_volume(&hd_avant_menu, p, hd.largeur, hd.hauteur, paire->zone);
    if (hd.volumes) {
        paire->faces = hd_raccorder(&hd_avant_menu, p, &hd_modeles[slot], &paire->limites);
    }
    if (paire->faces && p->famille == HD_PRIX) {
        paire->libelles = hd_avant_menu.devant;
        for (int i = 0; i < paire->libelles; i++) {
            HdRect r = hd_avant_menu.libelles[i];
            hd_ajouter(i, r, r, HD_MODE_LIBELLE, 1);
        }
    } else if (scene != HD_TROPHEE && (!p->faces || p->famille == HD_CHRONO) &&
               p->famille != HD_LOUPE) {
        hd.rouleau = hd_rouleau(&hd_avant_menu, p);
        if (hd.rouleau) {
            hd.bilan = 1;
            paire->plans_menu = hd_premier_plan(p);
            hd.masques = paire->plans_menu - 1 - p->lettres;
        } else {
            if (hd_blocs_actifs(&hd_avant_menu, p)) {
                hd.bilan = p->fond_bilan ? 1 : 2;
            }
            paire->plans_menu = hd_comparer(&hd_avant_menu, p);
        }
    }
}

static int hd_preparer_mouvement(int slot, const HdPlan *p, int scene, GLuint a, GLuint b,
                                 const HdPaire *paire, int zoom, int collection) {
    int w = hd.largeur, h = hd.hauteur;
    int panneau = 0;
    int chute =
        paire->volume && scene == HD_TROPHEE && p->isole ? p->volume.bas - hd_avant_menu.volume.bas : 0;
    if (chute < 20) {
        chute = 0;
    }
    if (paire->volume && scene == HD_TROPHEE &&
        !hd_menu_preparer(slot, hd_occlusions(&hd_avant_menu, chute ? NULL : p), a, b)) {
        hd.horloge.prochain = 0;
        hd.erreur = 1;
        return 0;
    }
    if (scene == HD_PISTE || paire->volume) {
        if (!zoom && !chute) {
            hd_champ(a, b, w, h, hd.champ_w, hd.champ_h, paire->zone);
        }
        if (hd.erreur) {
            return 0;
        }
        hd_mouvement(a, b, paire->zone, paire->plans_menu != 0, zoom);
        p_glUniform1f(p_glGetUniformLocation(hd.interpolation, "chute"), chute / 256.f);
        if (chute) {
            hd_lier(hd.interpolation, 7, "reference", hd_coupes[slot].tex);
        }
        hd_contours(&hd_avant_menu, paire->volume ? p : NULL);
        hd_lier(hd.interpolation, 4, "masques", hd.calques[2]);
        float dx = 0, gros = 0;
        if (collection && hd.reference == HD_LOUPE) {
            panneau = hd_panneau(&hd_avant_menu, p);
            dx = hd_glissement(&hd_avant_menu, p);
            HdAuto x = hd_avant_menu.grande, y = p->grande;
            // La réduction de la page auxiliaire est de deux tiers.
            if (dx && y.palette) {
                gros = x.palette == y.palette ? (y.gauche + y.droite - x.gauche - x.droite) / 3.f
                                              : 3.f * dx;
            }
        }
        p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "collection"), dx, gros,
                      collection ? hd_avant_menu.verre : 0, collection ? p->verre : 0);
        if (scene == HD_TROPHEE || collection) {
            p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "ecran"), p->lx, p->ly + p->lh,
                          320.f / p->lw, -256.f / p->lh);
        } else {
            p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "ecran"), 0, 0, 0, 0);
        }
        if (zoom) {
            hd_projection("cadreA", p, hd_avant_menu.volume);
            hd_projection("cadreB", p, p->volume);
        }
    }
    return panneau;
}

static void hd_entre_images(int slot, int w, int h) {
    hd.bilan = hd.rouleau = hd.doublon = 0;
    if (!hd.multiple || hd.erreur) {
        return;
    }
    if (hd.generation != hd_slots[slot].generation) {
        hd.generation = hd_slots[slot].generation;
        hd.historique = HD_RIEN;
        hd.horloge = (HdHorloge){0};
        hd_avant_menu = (HdPlan){0};
    }
    HdPlan *p = &hd_plans[slot].plan;
    hd.atlas = p->atlas ? p->atlas : hd_avant_menu.atlas;
    int scene = hd_slots[slot].course ? HD_PISTE : hd.menu ? p->scene : HD_RIEN;
    if ((hd_slots[slot].course && !mmv3_hfr.races) ||
        (!hd_slots[slot].course && !mmv3_hfr.menus)) {
        hd.historique = HD_RIEN;
        hd.horloge = (HdHorloge){0};
        return;
    }
    hd.doublon = !scene && hd.historique == HD_INTERFACE && hd_avant_menu.famille == HD_LOUPE &&
                 hd_slots[slot].pal - hd.pal == 1 && hd.natif == hd_slots[slot].natif &&
                 w == hd.largeur && h == hd.hauteur;
    if (hd.doublon) {
        return;
    }
    if (!scene || w != s_pts_w[slot] || h != s_pts_h[slot] || w < 32 || h < 32) {
        hd.historique = 0;
        hd.horloge.prochain = 0;
        return;
    }
    if (!hd_redimensionner(w, h)) {
        hd.erreur = 1;
        hd.horloge.prochain = 0;
        return;
    }
    if (!hd_osd_lire_jeu(slot)) {
        hd.historique = HD_RIEN;
        hd.horloge.prochain = 0;
        return;
    }
    // Le slot sera réutilisé dès le retour au moteur. Garder une copie privée.
    GLuint a = hd.image[0], b = hd.image[1];
    glBindTexture(GL_TEXTURE_2D, b);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    // GL_LINEAR_MIPMAP_NEAREST exige une pyramide complète dès la première
    // lecture, même quand le shader des menus ne consulte que le niveau 0.
    p_glGenerateMipmap(GL_TEXTURE_2D);
    hd.image[0] = b;
    hd.image[1] = a;
    int zoom = 0, duree = 1;
    HdPaire paire = {.zone = {0, 0, 1, 1}};
    if (hd.natif != hd_slots[slot].natif) {
        hd.historique = 0;
        hd.natif = hd_slots[slot].natif;
    }
    int continu = hd.historique == scene;
    // La rotation est commandée par les résultats, hors de la boucle de
    // course. Un dessin peut couvrir deux VBlank. Le numéro est celui
    // porté par la commande de présentation, même en rendu différé.
    if (continu && (scene == HD_TROPHEE || p->faces || p->famille == HD_LOUPE)) {
        uint32_t ecart = hd_slots[slot].pal - hd.pal;
        if (ecart == 2) {
            duree = 2;
        } else if (ecart != 1) {
            continu = 0;
        }
    }
    hd.pal = hd_slots[slot].pal;
    int collection = hd_memoriser_fond(p, scene, continu, w, h);
    hd_osd_lire_composition(slot);
    if (scene != HD_PISTE) {
        if (hd.historique == HD_FOND && scene == HD_FICHES) {
            continu = 1;
        }
        if (hd.historique == HD_FICHES && scene == HD_FOND) {
            continu = 1;
        }
        if ((p->famille == HD_LOUPE) != (hd_avant_menu.famille == HD_LOUPE)) {
            continu = 0;
        }
        if (continu) {
            hd_rassembler(&paire, p, slot);
        }
        if (p->faces) {
            hd_ancien = hd_modeles[slot];
        }
        if (paire.volume && hd.reference && !collection) {
            zoom = hd_zoom(hd_avant_menu.volume, p->volume);
        }
        continu = paire.plans_menu > 0 || paire.volume || paire.faces;
    }
    hd.historique = scene;
    if (!continu && scene == HD_PISTE) {
        hd.horloge.prochain = 0;
        return;
    }
    int panneau = hd_preparer_mouvement(slot, p, scene, a, b, &paire, zoom, collection);
    if (hd.erreur) {
        goto fin;
    }
    if (scene != HD_PISTE) {
        hd_avant_menu = *p;
    }
    if (paire.libelles) {
        hd_charger_dessins(slot, paire.libelles, a, b);
    } else if (paire.plans_menu || panneau) {
        if (!hd_menu_preparer(slot, paire.plans_menu + panneau, hd.rouleau ? b : a, b)) {
            hd.horloge.prochain = 0;
            hd.erreur = 1;
            goto fin;
        }
        if (panneau) {
            hd_lier(hd.menu, 5, "fond", hd.calques[4]);
        }
    }
    if (paire.faces) {
        hd_preparer_faces(slot, a, b, paire.faces, paire.limites, paire.plans_menu, paire.libelles);
    }
    int reserve = !continu && (scene == HD_TROPHEE || p->famille == HD_LOUPE);
    uint64_t debut = hd_planifier(&hd.horloge, rt_now_ns(), duree, reserve);
    // Garder le même délai pendant une pose. Le premier déplacement
    // suivant dispose ainsi de ses 20 ms sans inventer d'images fixes.
    int phases = duree * hd.multiple;
    for (int j = 1; continu && j < phases; ++j) {
        float phase = (float)j / phases;
        if (!hd_dessiner_phase(p, &paire, phase, scene, panneau)) {
            break;
        }
        hd_osd_superposer(slot);
        glFlush();
        hd_afficher(slot, j, debut + (uint64_t)HD_PAS_NS * (j - 1) / hd.multiple);
    }
fin:
    p_glUseProgram(0);
    p_glActiveTexture(PSXGL_TEXTURE0);
}

static void hd_fin_rouleau(int slot) {
    // La deuxième occurrence de la même ligne occupe le demi-pixel
    // suivant. Le portrait et le premier plan restent ceux de ce pas.
    if (hd.rouleau && !hd.erreur) {
        HdPlan *p = &hd_plans[slot].plan;
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), hd.rouleau < 0 ? -.5f : 0.f);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES, 6 * hd.masques, 6 * (1 + p->lettres));
        glDisable(GL_BLEND);
        p_glUseProgram(0);
        hd_osd_superposer(slot);
    }
}

static void hd_original(int slot) {
    if (hd.doublon) {
        return;
    }
    uint64_t date =
        hd.horloge.prochain && hd.multiple ? hd.horloge.prochain - HD_PAS_NS / hd.multiple : 0;
    hd_afficher(slot, 0, date);
}
