/* Fil de rendu. Les pages PAL alternent en 320, la carte occupe les deux.
 * Les coordonnées sont celles du dessin, avant agrandissement et recadrage.
 * Les projections 3D restent dans des tampons bornés hors des plans 2D. */
#include "projections.inc"

enum {
    HD_RIEN,
    HD_CARTE,
    HD_CIRCUIT,
    HD_FICHES,
    HD_LANGUE,
    HD_FOND,
    HD_PISTE,
    HD_INTERFACE,
    HD_ECOLE,
    HD_TROPHEE
};

enum { HD_MAX_RECTS = 240, HD_MAX_BLOCS = 64, HD_MAX_TEXTE = 512 };

typedef struct {
    int x, y, w, h, u, v, du, dv, cx, cy, tp;
    float r, g, b;
    int source, tu, tv;
    float dy;
    int premier, nombre;
} HdRect;

typedef struct {
    int gauche, haut, droite, bas, ombres, textures;
} HdVolume;

typedef struct {
    int gauche, droite;
} HdBord;

typedef struct {
    int palette, gauche, droite;
} HdAuto;

typedef struct {
    int scene, n, lx, ly, lw, lh;
    HdRect rect[HD_MAX_RECTS], photos[8];
    int portraits, resultat, isole;
    int bilan, fond_bilan, nb_blocs, generique;
    HdRect blocs[HD_MAX_BLOCS];
    HdRect texte[HD_MAX_TEXTE];
    int lettres;
    unsigned atlas;
    int famille, faces, etoile, devant;
    HdRect libelles[24];
    HdVolume volume;
    HdBord bords[64];
    int verre;
    HdAuto grande, petites[3];
} HdPlan;

static HdPlan hd_pages[2], *hd_attente;
static HdRect *hd_cible;
static int hd_coupe_posee;
static uint32_t hd_generation;
static HdAuto hd_auxiliaire;

static struct {
    HdPlan plan;
    uint16_t pixels[VRAM_H][VRAM_W];
} *hd_plans;

static void hd_debut(HdPlan *p, int scene) {
    p->scene = scene;
    p->n = p->portraits = p->resultat = p->isole = 0;
    p->bilan = p->fond_bilan = p->nb_blocs = p->generique = 0;
    p->lettres = p->atlas = 0;
    p->famille = p->faces = p->etoile = p->devant = 0;
    p->volume = (HdVolume){.gauche = 320, .haut = 256};
    memset(p->bords, 0, sizeof p->bords);
    p->verre = 0;
    p->grande = (HdAuto){0};
    memset(p->petites, 0, sizeof p->petites);
}

// Après drainage des commandes de rendu, jamais depuis le présentateur.
// Les anciennes présentations déjà en file gardent leurs copies privées.
static void hd_reinitialiser_plans(void) {
    ++hd_generation;
    hd_attente = NULL;
    hd_cible = NULL;
    hd_coupe_posee = 0;
    hd_auxiliaire = (HdAuto){0};
    hd_calcul.n = 0;
    hd_serie = 0;
    for (int i = 0; i < HD_HISTOIRE; i++) {
        hd_poses[i].n = 0;
    }
    for (int i = 0; i < 2; i++) {
        hd_debut(&hd_pages[i], HD_RIEN);
    }
}

static void hd_ouvrir(int y) {
    hd_debut(&hd_pages[y / 256], HD_INTERFACE);
    // La page auxiliaire de la loupe est lue au dessin suivant.
    hd_pages[y / 256].grande = hd_auxiliaire;
    hd_auxiliaire = (HdAuto){0};
}

static void hd_etendre_auto(HdAuto *a, int palette, int x) {
    if (!a->palette) {
        *a = (HdAuto){palette, x, x};
    }
    if (x < a->gauche) {
        a->gauche = x;
    }
    if (x > a->droite) {
        a->droite = x;
    }
}

static void hd_sommet(HdVolume *v, int x, int y) {
    if (x < v->gauche) {
        v->gauche = x;
    }
    if (y < v->haut) {
        v->haut = y;
    }
    if (x > v->droite) {
        v->droite = x;
    }
    if (y > v->bas) {
        v->bas = y;
    }
}

enum { HD_PLAT, HD_GOURAUD, HD_TEXTURE };

static void hd_emprise(HdPlan *p, HdVolume t) {
    hd_sommet(&p->volume, t.gauche, t.haut);
    hd_sommet(&p->volume, t.droite, t.bas);
    // La largeur du ruban ne doit pas agrandir la zone du haut de
    // l'écusson. Garder une enveloppe par bande de quatre lignes PAL.
    int debut = t.haut > 2 ? (t.haut - 2) / 4 : 0;
    for (int i = debut; i < 64 && i * 4 <= t.bas + 2; i++) {
        HdBord *b = &p->bords[i];
        if (b->gauche == b->droite) {
            *b = (HdBord){t.gauche - 2, t.droite + 2};
        } else {
            if (t.gauche - 2 < b->gauche) {
                b->gauche = t.gauche - 2;
            }
            if (t.droite + 2 > b->droite) {
                b->droite = t.droite + 2;
            }
        }
    }
}

static void hd_triangle(int type, int x0, int y0, int x1, int y1, int x2, int y2) {
    int page = s_area_y1 >= 256;
    HdPlan *p = &hd_pages[page];
    int origine;
    if (p->scene == HD_INTERFACE && s_area_x1 >= 640) {
        origine = 640;
    } else if (p->scene == HD_FOND && p->resultat && !s_area_x1) {
        origine = 0;
        if (p->resultat == 1) {
            p->resultat = 2;
            p->isole = !hd_coupe_posee && hd_isoler(page, 0);
        }
    } else {
        return;
    }
    HdVolume *v = &p->volume;
    v->ombres += type == HD_GOURAUD;
    v->textures += type == HD_TEXTURE;
    HdVolume t = {.gauche = 320, .haut = 256};
    hd_sommet(&t, x0 - origine, y0 - 256 * page);
    hd_sommet(&t, x1 - origine, y1 - 256 * page);
    hd_sommet(&t, x2 - origine, y2 - 256 * page);
    hd_emprise(p, t);
}

static int hd_fiche(HdRect r) { return r.w == 72 && r.h == 93 && r.cx == 832 && r.cy == 15; }

static void hd_face(int type, int x0, int y0, int x1, int y1, int x2, int y2, int cx, int cy, int tp,
                    int u0, int v0, int u1, int v1, int u2, int v2, uint32_t c0, uint32_t c1,
                    uint32_t c2) {
    if (cx == 320 && cy >= 64 && cy < 128 && type == HD_TEXTURE) {
        HdAuto *a = NULL;
        if (!s_area_x1 && s_area_y1 == 256 && s_area_x2 == 253 && s_area_y2 == 495) {
            a = &hd_auxiliaire;
        }
        if (s_area_x1 == 640) {
            HdAuto *liste = hd_pages[s_area_y1 >= 256].petites;
            for (int i = 0; i < 3; i++) {
                if (!liste[i].palette || liste[i].palette == cy) {
                    a = liste + i;
                    break;
                }
            }
        }
        if (a) {
            hd_etendre_auto(a, cy, x0);
            hd_etendre_auto(a, cy, x1);
            hd_etendre_auto(a, cy, x2);
        }
    }
    if (s_area_x1 || (s_area_y1 != 0 && s_area_y1 != 256)) {
        return;
    }
    int page = s_area_y1 / 256;
    HdPlan *p = &hd_pages[page];
    if (p->scene == HD_FOND && !p->resultat && tp == 270 && !cx && !cy) {
        p->famille = HD_CHRONO;
    } else if (p->scene != HD_CIRCUIT) {
        return;
    }
    int etoile = 0;
    switch (p->famille) {
    case HD_CHRONO:
        if (tp != 270 || cx || cy) {
            return;
        }
        break;
    case HD_PARTAGE:
        if (type == HD_TEXTURE && !(tp == 13 && cx == 832 && cy == 41)) {
            return;
        }
        break;
    case HD_BOITES:
        if (tp != 23 || cx != 448 || cy < 384 || cy >= 392) {
            return;
        }
        break;
    case HD_PRIX:
        etoile = type == HD_GOURAUD;
        if (!etoile && !(tp == 6 && cx == 384 && cy >= 128 && cy <= 137)) {
            return;
        }
        if (!p->faces && !etoile) {
            return;
        }
        break;
    default:
        return;
    }
    if (p->faces >= HD_FACES) {
        p->isole = 0;
        return;
    }
    if (!p->faces) {
        p->isole = hd_isoler(page, 0);
    }
    p->etoile += etoile;
    HdFace *f = &hd_dessin[page][p->faces++];
    *f = (HdFace){
        .xy = {hd_xy(x0, y0 - s_area_y1), hd_xy(x1, y1 - s_area_y1), hd_xy(x2, y2 - s_area_y1)},
        .couleur = {c0, c1, c2},
        .uv = {u0, v0, u1, v1, u2, v2},
        .cx = cx,
        .cy = cy,
        .page = type == HD_TEXTURE ? tp : -1,
        .indice = -1
    };
    // Les entiers identifient toujours les faces. Pour le dessin, conserver
    // aussi la position effectivement envoyée au pilote sur chaque page.
    if (s_pc_valid) {
        for (int k = 0; k < 3; k++) {
            f->correction[k][0] = s_pc_x[k] - (int16_t)f->xy[k];
            f->correction[k][1] = s_pc_y[k] - s_area_y1 - (int16_t)(f->xy[k] >> 16);
        }
    }
}

static int hd_grille(HdRect r) { return r.w == 80 && r.h == 80 && r.cx == 640; }

static int hd_ligne(HdRect r) {
    return (r.cx == 832 && (r.cy == 1 || r.cy == 2)) ||
           (r.cx == 64 && (r.h == 12 || r.h == 18) && r.cy >= 295);
}

// La ligne sert à mesurer le déplacement. Conserver séparément la suite
// des canevas dans l'ordre exact du jeu, même quand la ligne est rognée.
static void hd_italique(HdPlan *p, HdRect *r) {
    if (r->h != 18 || !hd_ligne(*r) || p->generique || p->lettres >= HD_MAX_TEXTE) {
        return;
    }
    r->premier = p->lettres;
    r->nombre = 1;
    hd_cible = &p->texte[p->lettres++];
    *hd_cible = *r;
}

static void hd_prolonger(HdRect *ligne, HdRect lettre) {
    if (ligne->nombre && lettre.nombre && ligne->premier + ligne->nombre == lettre.premier) {
        ligne->nombre++;
    } else {
        ligne->nombre = 0;
    }
}

// Un aplat noir semi-transparent en mode moyenne divise par deux
// l'éclairage des dessins déjà émis. Le message qui suit reste lumineux.
static void hd_voile(HdPlan *p) {
    for (int i = 0; i < p->n + p->lettres; i++) {
        HdRect *r = i < p->n ? &p->rect[i] : &p->texte[i - p->n];
        if (!r->source) {
            continue;
        }
        r->r *= .5f;
        r->g *= .5f;
        r->b *= .5f;
    }
}

// Le nom et les cinq lignes ont une seule translation, même lorsque
// le bord de la page coupe une partie du nom centré.
static int hd_caracteristique(HdRect r) {
    return r.cx == 320 && ((r.cy == 1 && r.h == 18) || (r.cy == 2 && r.h == 12)) && r.y >= 64 &&
           r.y < 144;
}

static int hd_besoin_vram(const HdPlan *p) {
    if (p->scene != HD_INTERFACE) {
        return p->scene != HD_LANGUE;
    }
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (r.source == 1) {
            return 1;
        }
        if (r.cx == 64 && r.cy == 265 && r.w == 128) {
            return 1;
        }
    }
    return 0;
}

// Le jeu dessine le contenu des résultats AVANT son bandeau. Conserver
// les deux extrémités de chaque ligne, même quand une partie est hors
// écran. Les coordonnées, l'espacement et l'ordre sont ceux du jeu.
static void hd_bloc(HdPlan *p, HdRect r, int page) {
    if (r.cx == 832 && r.cy == 256 && r.w == 136 && r.h == 101) {
        p->generique = 1;
        p->lettres = 0;
        return;
    }
    if (r.cx == 896 && r.cy == 256 && r.w == 95 && r.h == 127) {
        // Suivant le rognage, la photo est dessinée en deux triangles
        // ou en un rectangle. Le cadre qui suit englobe aussi le nom.
        if (!p->fond_bilan) {
            p->fond_bilan = hd_isoler(page, 0) ? 1 : -1;
        }
        return;
    }
    if (r.cx < 0) {
        r.x -= 8;
        r.y -= 8;
        r.w += 16;
        r.h += 16;
    } else if (r.cx == 896 && r.cy == 256 && r.w == 100 && r.h == 133) {
        if (!p->fond_bilan) {
            return;
        }
        if (p->nb_blocs) {
            HdRect f = p->blocs[p->nb_blocs - 1];
            if (hd_ligne(f) && f.x >= r.x && f.y >= r.y && f.x + f.w <= r.x + r.w &&
                f.y + f.h <= r.y + r.h) {
                --p->nb_blocs;
            }
        }
    } else if (r.cx == 832 && (hd_ligne(r) || r.cy == 43)) {
        // Pour une ligne de classement, le premier et le dernier
        // caractère peuvent être identiques sur plusieurs rangées.
        // Garder aussi la séquence complète des motifs et des avances.
        int motif = (r.tp & 255) * 65536 + (r.v & 255) * 256 + (r.u & 255);
        hd_italique(p, &r);
        if (p->nb_blocs) {
            HdRect *f = &p->blocs[p->nb_blocs - 1];
            if (f->cx < 0 && r.x >= f->x && r.x + r.w <= f->x + f->w && r.y >= f->y &&
                r.y + r.h <= f->y + f->h) {
                return;
            }
            if (f->cx == r.cx && f->cy == r.cy && f->y == r.y && f->h == r.h && f->r == r.r &&
                f->g == r.g && f->b == r.b && r.x <= f->x && f->x - r.x <= 64) {
                f->tp = (int)(((uint32_t)f->tp * 16777619u ^ (uint32_t)motif ^
                               ((uint32_t)(f->x - r.x) << 24)) &
                              0x7fffffffu);
                f->w += f->x - r.x;
                f->x = r.x;
                f->u = r.u;
                f->v = r.v;
                hd_prolonger(f, r);
                return;
            }
        }
        r.tp = motif;
    } else {
        return;
    }
    if (!p->fond_bilan) {
        p->fond_bilan = hd_isoler(page, 0) ? 1 : -1;
    }
    if (p->nb_blocs == HD_MAX_BLOCS) {
        p->fond_bilan = -1;
        return;
    }
    r.du = r.u;
    r.dv = r.v;
    p->blocs[p->nb_blocs++] = r;
}

static void hd_rect(int x, int y, int w, int h, int u, int v, int u1, int v1, int cx, int cy, int tp) {
    hd_cible = NULL;
    int page = s_area_y1 >= 256;
    HdPlan *p = &hd_pages[page];
    HdRect r = {
        .x = x, .y = y - 256 * page, .w = w, .h = h,
        .u = u, .v = v, .du = u1 - u, .dv = v1 - v,
        .cx = cx, .cy = cy, .tp = tp,
        .r = s_mod_raw ? 1.f : s_mod_r / 128.f,
        .g = s_mod_raw ? 1.f : s_mod_g / 128.f,
        .b = s_mod_raw ? 1.f : s_mod_b / 128.f
    };
    if (p->scene == HD_INTERFACE && s_area_x1 >= 640) {
        if (!cx && !cy && w == 196 && h == 184) {
            p->verre = r.y;
        }
        if (cx == 320 && cy == 33 && w == 24 && h == 17) {
            // La loupe vient d'une page auxiliaire. Garder son bord droit
            // en deçà du panneau des caractéristiques (x=192). Pour les
            // miniatures, hd_emprise ajoute deux lignes puis arrondit par
            // bandes de quatre. Commencer à 144 après cette extension,
            // sinon la dernière ligne du panneau est coupée en deux.
            p->famille = HD_LOUPE;
            hd_emprise(p, (HdVolume){.haut = 64, .droite = 188, .bas = 256});
            hd_emprise(p, (HdVolume){.gauche = 188, .haut = 146, .droite = 320, .bas = 196});
        }
        x -= 640;
        r.x = x;
        // Quand une photo sort du cadre le jeu peut remplacer ses deux
        // triangles par un rectangle. La pellicule la contient déjà.
        if (cx == 0 && cy == 0 && w == 95 && h == 127) {
            return;
        }
        // Les boutons ont une partie plate (parfois de hauteur nulle)
        // suivie des coins et bords en tuiles de 8. Déplacer le tout une
        // seule fois, même si le curseur change la couleur des tuiles.
        if (cx < 0) {
            r.x -= 8;
            r.y -= 8;
            r.w += 16;
            r.h += 16;
        } else if (p->n && cx == 64 && ((w == 8 && h == 8) || hd_ligne(r))) {
            HdRect f = p->rect[p->n - 1];
            if (f.cx < 0 && r.x >= f.x && r.y >= f.y && r.x + w <= f.x + f.w && r.y + h <= f.y + f.h) {
                return;
            }
        }
    } else if (hd_grille(r)) {
        if (p->scene != HD_CARTE) {
            hd_debut(p, HD_CARTE);
        }
    } else if (w == 64 && h == 64 && cx == 960 && x == 256 && r.y == 192) {
        hd_debut(p, HD_FOND);
    } else if (w == 56 && h == 40 && x == 132 && cx == 640 && (cy == 262 || cy == 263)) {
        hd_debut(p, HD_LANGUE);
    } else if (p->scene == HD_FOND || p->scene == HD_FICHES) {
        if (p->scene == HD_FOND && p->n == 20 && !s_area_x1 && !p->faces) {
            hd_bloc(p, r, page);
        }
        if (cx == 432 && cy == 10 && p->portraits < 8) {
            p->photos[p->portraits++] = r;
            return;
        }
        // Résultats PAL : le cadre du vainqueur précède les faces de la
        // coupe. La barre du haut puis les autres dessins passent devant.
        if (p->scene == HD_FOND && p->n == 20 && cx == 896 && cy == 256 && w == 100 && h == 133) {
            p->resultat = 1;
        }
        if (p->resultat && p->volume.ombres >= 12 && w == 36 && h == 25 && cx == 832 && cy == 15) {
            p->scene = HD_TROPHEE;
            if (p->isole) {
                p->isole = hd_isoler(page, 1);
            }
            p->n = 0;
        } else if (cx == 704 && cy == 256 && w == 240 && h == 200) {
            p->scene = HD_ECOLE;
        } else if (hd_fiche(r)) {
            p->scene = HD_FICHES;
        } else if ((w == 200 && h == 136 && cx == 576) ||
                   (w == 36 && h == 25 && cx == 832 && cy == 15)) {
            p->scene = HD_CIRCUIT;
        } else if (cx != 960 || w != 64 || h != 64) {
            return;
        }
    } else if (!p->scene || p->scene == HD_LANGUE || p->scene == HD_ECOLE || p->scene == HD_INTERFACE ||
               cx < 0) {
        return;
    }
    if (p->scene == HD_CIRCUIT && !p->famille && cx == 832 && w == 24 && h == 17) {
        if (cy == 22) {
            p->bilan = 1;
        }
        if (cy == 27) {
            p->famille = HD_PARTAGE;
        }
        if (cy == 20) {
            p->famille = HD_BOITES;
        }
        if (cy == 18) {
            p->famille = HD_PRIX;
        }
    }
    // Conserver chaque glyphe du rouleau avant le regroupement des lignes.
    // Une encre blanche sur fond blanc n'est pas observable par différence.
    if (p->bilan && p->generique == 1 && cx == 832 && cy == 2) {
        p->generique = hd_isoler(page, 2) ? 2 : 0;
    }
    if (p->generique == 2 && cx == 832 && cy == 2) {
        if (p->lettres >= HD_MAX_TEXTE) {
            p->generique = 0;
        } else {
            hd_cible = &p->texte[p->lettres++];
            *hd_cible = r;
        }
    }
    if (p->generique == 2 && cx == 832 && cy >= 51 && cy <= 54) {
        p->generique = 3;
    }
    if (p->famille == HD_PRIX && p->faces && p->devant < 24) {
        // Garder le canevas de chaque lettre avant de fusionner la ligne.
        HdRect *devant = &p->libelles[p->devant++];
        *devant = r;
        if (hd_ligne(r)) {
            hd_cible = devant;
        }
    }
    if (!hd_cible && (p->scene == HD_INTERFACE || p->scene == HD_CIRCUIT)) {
        hd_italique(p, &r);
    }
    // Garder le cadre commun pour l'appariement et les avances du jeu.
    if ((p->scene == HD_CIRCUIT || p->scene == HD_INTERFACE) && hd_ligne(r) && p->n) {
        HdRect *fin = &p->rect[p->n - 1];
        if (fin->cx == cx && fin->cy == cy && fin->y == r.y && fin->h == h &&
            (cx != 64 || (x + w + 10 >= fin->x && fin->x + fin->w + 10 >= x))) {
            int droite = fin->x + fin->w;
            if (fin->x > x) {
                fin->x = x;
            }
            fin->w = (droite > x + w ? droite : x + w) - fin->x;
            hd_prolonger(fin, r);
            return;
        }
    }
    if (p->n >= HD_MAX_RECTS) {
        p->scene = HD_RIEN;
        p->n = 0;
        return;
    }
    if (p->scene == HD_INTERFACE && cx >= 0 && !hd_ligne(r) && !(cx == 64 && cy == 265 && w == 128)) {
        hd_cible = &p->rect[p->n];
    }
    if (cx == 832 && !hd_ligne(r) && !hd_fiche(r) && !hd_cible) {
        hd_cible = &p->rect[p->n];
    }
    p->rect[p->n++] = r;
}

static void hd_page(int x, int y, int w, int h, int lx, int ly, int lw, int lh) {
    hd_attente = NULL;
    if ((y != 0 && y != 256) || lw <= 0 || lh <= 0) {
        return;
    }
    HdPlan *p = &hd_pages[y / 256];
    if (p->scene == HD_INTERFACE ? x != 640 : (x || !p->n || !p->scene)) {
        return;
    }
    if (p->scene == HD_CARTE ? (w != 640 || h != 512 || p->n < 40) : (w != 320 || h != 256)) {
        return;
    }
    if (p->scene == HD_FOND && p->n != 20) {
        return;
    }
    p->lx = lx;
    p->ly = ly;
    p->lw = lw;
    p->lh = lh;
    hd_attente = p;
}

static void hd_transmettre(int slot, int course) {
    HdPlan *p = hd_attente;
    hd_attente = NULL;
    if ((unsigned)slot >= PT_MAX_SLOTS) {
        return;
    }
    hd_debut(&hd_plans[slot].plan, HD_RIEN);
    hd_coupe_posee = !course && p && p->scene == HD_TROPHEE && p->volume.bas >= 185;
    if (course) {
        hd_pages[0].scene = hd_pages[1].scene = HD_RIEN;
    } else if (p && s_vram) {
        int page = (int)(p - hd_pages);
        if (p->scene == HD_CIRCUIT && p->bilan && !p->faces) {
            if (p->generique == 3 || p->fond_bilan == 1) {
                hd_transmettre_coupe(page, slot);
            }
        } else {
            p->bilan = 0;
        }
        if (p->faces) {
            if (p->isole && p->scene == HD_CIRCUIT &&
                hd_apparier(slot, page, p->famille, p->faces, p->etoile)) {
                hd_transmettre_coupe(page, slot);
            } else {
                p->faces = 0;
            }
        }
        hd_plans[slot].plan = *p;
        if (p->scene == HD_TROPHEE && p->isole) {
            hd_transmettre_coupe(page, slot);
        }
        /* Le miroir privé est encore stable ici. Le consommateur ne doit
         * jamais aller chercher une palette dans la page en cours de dessin. */
        if (hd_besoin_vram(p)) {
            memcpy(hd_plans[slot].pixels, s_vram, sizeof hd_plans[slot].pixels);
        }
        p->scene = HD_RIEN;
    }
}
