#include "modes.inc"
/* Appariement des dessins PAL. Un changement de vue n'est pas un morphing.
 * Une fiche est un seul rectangle opaque, contenu 3D et textes compris. */
static HdPlan hd_avant_menu;

static int hd_auto(HdRect r) { return r.cx == 640 && r.cy >= 307 && r.cy <= 314; }

static int hd_motif(HdRect a, HdRect b) {
    return a.cx == b.cx && a.cy == b.cy && a.tp == b.tp && a.u == b.u && a.v == b.v && a.du == b.du &&
           a.dv == b.dv;
}

static int hd_associer(HdRect r, const HdPlan *b, const int *pris, int dx, int dy) {
    int choix = -1, min = 64 * 64;
    for (int i = 0; i < b->n; ++i) {
        HdRect s = b->rect[i];
        if (pris[i] || !(hd_motif(r, s) || (hd_ligne(r) && s.cx == r.cx && s.cy == r.cy) ||
                         (hd_auto(r) && hd_auto(s) && r.cy == s.cy) || b->scene == HD_LANGUE)) {
            continue;
        }
        int x = s.x - r.x - dx, y = s.y - r.y - dy;
        if (hd_fiche(r) && y) {
            continue;
        }
        // Une rangée déjà sortie ne doit pas reprendre le bouton voisin.
        if (r.cx < 0 && abs(y) > r.h / 2) {
            continue;
        }
        if (r.cx == 64 && hd_ligne(r)) {
            if (r.h != s.h || (x && y && abs(y) > 8)) {
                continue;
            }
            if (y && r.cy == 295 && r.h == 12 && abs(y) >= 28) {
                continue;
            }
            if (r.x <= 0 || s.x <= 0) {
                x += s.w - r.w;
            }
        }
        if (hd_ligne(r) && r.cy == 2 && y) {
            continue;
        }
        if (hd_grille(r) && (x || y)) {
            continue;
        }
        int64_t distance = (int64_t)x * x + (int64_t)y * y;
        if (distance < min) {
            min = (int)distance;
            choix = i;
        }
    }
    return choix;
}

// Le générique ne réserve des identifiants que pour les dessins qui
// passent devant le texte. Les autres masques stockent un indice sur 8 bits.
enum { HD_ID_MAX = 255, HD_DESSINS = HD_MAX_RECTS + HD_MAX_TEXTE + 1 };

_Static_assert(HD_DESSINS >= 2 * HD_MAX_RECTS + 2 * HD_MAX_BLOCS + 1, "Capacité des paires PAL");

typedef struct {
    float valeurs[6][4];
} HdDessin;

static HdDessin hd_dessins[HD_DESSINS];

static void hd_ajouter(int i, HdRect r, HdRect s, int type, int commun) {
    if ((unsigned)i >= HD_DESSINS) {
        return;
    }
    hd_dessins[i] = (HdDessin){{{r.x, r.y + r.dy, r.w, r.h},
                                {s.x, s.y + s.dy, s.w, s.h},
                                {r.u, r.v, r.du, r.dv},
                                {r.cx, r.cy, r.tp, type},
                                {r.r, r.g, r.b, commun},
                                {r.tu, r.tv, r.source, 0}}};
}

// Déplacer l'encre seule sur le fond courant. Au bord de l'écran une
// pose peut contenir plus de lettres que l'autre. Si la source manque,
// conserver le traitement de la ligne entière, sans mélange des deux.
static int hd_italiques(const HdPlan *a, const HdPlan *b, HdRect r, HdRect s, int dx, int dy, int *n) {
    if ((!dx && !dy) || (!r.nombre && !s.nombre)) {
        return 0;
    }
    if (1 + a->n + b->n + a->nb_blocs + b->nb_blocs + a->lettres + b->lettres > HD_ID_MAX) {
        return 0;
    }
    int fin = s.nombre > r.nombre;
    HdRect ligne = fin ? s : r;
    const HdPlan *p = fin ? b : a;
    if (ligne.premier < 0 || ligne.nombre <= 0 || ligne.nombre > p->lettres ||
        ligne.premier > p->lettres - ligne.nombre || *n > HD_ID_MAX - ligne.nombre) {
        return 0;
    }
    const HdRect *lettres = p->texte + ligne.premier;
    for (int i = 0; i < ligne.nombre; i++) {
        if (lettres[i].source != 3) {
            return 0;
        }
    }
    for (int i = 0; i < ligne.nombre; i++) {
        HdRect x = lettres[i], y = x;
        if (fin) {
            x.x -= dx;
            x.y -= dy;
        } else {
            y.x += dx;
            y.y += dy;
        }
        hd_ajouter((*n)++, x, y, HD_MODE_ENCRE, 1);
    }
    return 1;
}

static int hd_decalage(int n, int periode) {
    n %= periode;
    return n > periode / 2 ? n - periode : n < -periode / 2 ? n + periode : n;
}

// Le portrait est dessiné avant le cadre. Interpoler sa taille seulement
// quand la fiche est immobile, sans agrandir le nom ni la bordure.
static int hd_portraits(const HdPlan *a, const HdPlan *b, int n) {
    if (a->portraits != b->portraits || a->n != b->n) {
        return n;
    }
    for (int i = 0; i < a->portraits; i++) {
        HdRect r = a->photos[i], s = b->photos[i];
        if (r.w >= s.w || !hd_motif(r, s)) {
            continue;
        }
        for (int j = 0; j < a->n; j++) {
            HdRect f = a->rect[j];
            if (!hd_fiche(f) || f.x != b->rect[j].x || f.y != b->rect[j].y || r.x < f.x ||
                r.x >= f.x + f.w || r.y < f.y || r.y >= f.y + f.h) {
                continue;
            }
            r.u = f.x + 3;
            r.v = f.y + 15;
            r.du = f.x + 67;
            r.dv = f.y + 90;
            hd_ajouter(n++, r, s, HD_MODE_PORTRAIT, 1);
            break;
        }
    }
    return n;
}

static int hd_bord(HdRect *r) {
    if (r->x + r->w <= 24) {
        r->x = -r->w;
    } else if (r->x >= 296) {
        r->x = 320;
    } else if (r->y + r->h <= 24) {
        r->y = -r->h;
    } else if (r->y >= 232) {
        r->y = 256;
    } else {
        return 0;
    }
    return 1;
}

// Les faces visibles changent d'un pas à l'autre. Reconnaître le groupe
// indépendamment de leur ordre et des quelques triangles isolés du décor.
static int hd_modele(HdVolume v) {
    if (v.textures >= 64) {
        return HD_TEXTURE;
    }
    if (v.ombres >= 64) {
        return HD_GOURAUD;
    }
    return 0;
}

// À l'entrée de la collection, les petites voitures parcourent jusqu'à
// 35 unités PAL par pose. Mesurer la translation sur le modèle commun
// le plus éloigné du bord droit, où les triangles sont encore rognés.
static float hd_glissement(const HdPlan *a, const HdPlan *b) {
    int gauche = 960;
    float dx = 0;
    for (int i = 0; i < 3; i++) {
        HdAuto x = a->petites[i];
        if (!x.palette || x.gauche >= gauche) {
            continue;
        }
        for (int j = 0; j < 3; j++) {
            HdAuto y = b->petites[j];
            if (y.palette != x.palette) {
                continue;
            }
            gauche = x.gauche;
            dx = x.droite >= 960 ? y.gauche - x.gauche
                                 : .5f * (y.gauche + y.droite - x.gauche - x.droite);
        }
    }
    if (!a->petites[0].palette && b->petites[0].gauche > 920) {
        dx = b->petites[0].gauche - 960;
    }
    return dx <= -3 && dx >= -48 ? dx : 0;
}

static int hd_ancre_fiche(const HdPlan *p) {
    int x = 320;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (hd_caracteristique(r) && r.cy == 2 && r.x < x) {
            x = r.x;
        }
    }
    return x;
}

// Reprendre tous les caractères de la pose la plus complète et déplacer
// le groupe sur le fond libre. Aucun recalcul des espaces ni du centrage.
static int hd_panneau(const HdPlan *a, const HdPlan *b) {
    int x = hd_ancre_fiche(a), y = hd_ancre_fiche(b);
    if (x == y || abs(x - y) > 48) {
        return 0;
    }
    const HdPlan *p = x < y ? a : b;
    int n = 1, gauche = 320, haut = 256, bas = 0;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (!hd_caracteristique(r)) {
            continue;
        }
        if (!r.source) {
            return 0;
        }
        if (r.x < gauche) {
            gauche = r.x;
        }
        if (r.y < haut) {
            haut = r.y;
        }
        if (r.y + r.h > bas) {
            bas = r.y + r.h;
        }
        HdRect s = r;
        if (x < y) {
            s.x += y - x;
        } else {
            r.x += x - y;
        }
        hd_ajouter(n++, r, s, HD_MODE_ENCRE, 1);
    }
    if (n == 1) {
        return 0;
    }
    HdRect fond = {.x = gauche - 2, .y = haut - 1, .w = 322 - gauche, .h = bas - haut + 2};
    hd_ajouter(0, fond, fond, HD_MODE_FOND_PANNEAU, 1);
    return n;
}

static int hd_zone_volume(const HdPlan *a, const HdPlan *b, int w, int h, float zone[4]) {
    if (a->scene != b->scene || (a->scene != HD_INTERFACE && a->scene != HD_TROPHEE) ||
        a->lx != b->lx || a->ly != b->ly || a->lw != b->lw || a->lh != b->lh) {
        return 0;
    }
    HdVolume v = a->volume, s = b->volume;
    if (a->famille != b->famille) {
        return 0;
    }
    if (a->scene == HD_INTERFACE && a->famille != HD_LOUPE &&
        (!hd_modele(v) || hd_modele(v) != hd_modele(s))) {
        return 0;
    }
    hd_sommet(&v, s.gauche, s.haut);
    hd_sommet(&v, s.droite, s.bas);
    if (v.gauche >= v.droite || v.haut >= v.bas) {
        return 0;
    }
    // Même conversion que pour les plans 2D, avec la frange du filtrage.
    float dx = b->lw / 320.f, dy = b->lh / 256.f;
    zone[0] = (b->lx + (v.gauche - 2) * dx) / w;
    zone[1] = (b->ly + (256 - v.bas - 2) * dy) / h;
    zone[2] = (b->lx + (v.droite + 2) * dx) / w;
    zone[3] = (b->ly + (256 - v.haut + 2) * dy) / h;
    return 1;
}

// Le premier plan des résultats garde la pose native. Réutiliser les
// masques des menus pour exclure les pixels occultés à l'une des bornes,
// sans apparier ni déplacer les dessins qui recouvrent le trophée.
static int hd_occlusions(const HdPlan *a, const HdPlan *b) {
    int n = 0;
    for (int i = 0; i < a->n; i++) {
        hd_ajouter(n++, a->rect[i], a->rect[i], a->rect[i].source ? HD_MODE_CANEVAS : HD_MODE_TUILE, 1);
    }
    if (b) {
        for (int i = 0; i < b->n; i++) {
            hd_ajouter(n++, b->rect[i], b->rect[i], b->rect[i].source ? HD_MODE_CANEVAS : HD_MODE_TUILE,
                       1);
        }
    }
    return n;
}

// Pendant un zoom les deux dimensions varient ensemble. Les variations
// d'une seule dimension dues à la rotation restent traitées par le champ.
static int hd_zoom(HdVolume a, HdVolume b) {
    int dx = (b.droite - b.gauche) - (a.droite - a.gauche);
    int dy = (b.bas - b.haut) - (a.bas - a.haut);
    if (dx >= 3 && dy >= 3) {
        return 1;
    }
    if (dx <= -3 && dy <= -3) {
        return -1;
    }
    return 0;
}

// Les lignes d'une colonne arrivent rognées au bord droit. L'autre
// extrémité sert de repère quand le texte sort par la gauche. Rattacher
// les mots à une ligne commune évite de faire sauter des lettres isolées.
static int hd_lier_bloc(HdRect r, HdRect s, int *dx, int *dy) {
    if (r.cx != s.cx || r.cy != s.cy || r.h != s.h) {
        return 0;
    }
    int gauche = r.u == s.u && r.v == s.v;
    int droite = r.du == s.du && r.dv == s.dv;
    if (!gauche && !droite) {
        return 0;
    }
    *dx = s.x - r.x;
    if (droite && (!gauche || r.x < 12 || s.x < 12)) {
        *dx += s.w - r.w;
    }
    *dy = s.y - r.y;
    if (abs(*dx) > 52 || abs(*dy) > 52 || (*dx && *dy)) {
        return 0;
    }
    // Une colonne peut ensuite descendre. Ne jamais sauter sur la ligne
    // d'un autre pilote lorsque le classement ou les points changent.
    if (!*dx && r.cy == 2 && r.tp != s.tp) {
        return 0;
    }
    if (*dy && (r.cy == 43 || r.cx == 896 || !gauche || !droite || r.tp != s.tp)) {
        return 0;
    }
    return 1;
}

static int hd_entree_bloc(HdRect r, int *dx, int *dy) {
    *dx = *dy = 0;
    if (r.y >= 232) {
        *dy = 256 - r.y;
    } else if (r.x >= 290) {
        *dx = 320 - r.x;
    } else if (r.x + r.w <= 30) {
        *dx = -r.x - r.w;
    } else {
        return 0;
    }
    return 1;
}

static void hd_paire_bloc(int n, HdRect r, HdRect s, int dx, int dy) {
    // L'intersection avec le bord de l'écran se fait dans le shader.
    // Les deux prises ont toujours la même taille, sans étirer le texte.
    int debut = r.x < s.x - dx ? r.x : s.x - dx;
    int fin = r.x + r.w > s.x + s.w - dx ? r.x + r.w : s.x + s.w - dx;
    r.x = debut - 1;
    r.w = fin - debut + 2;
    r.y--;
    r.h += 2;
    s = r;
    s.x += dx;
    s.y += dy;
    hd_ajouter(n, r, s, HD_MODE_RESULTAT, 1);
}

static int hd_resultats(const HdPlan *a, const HdPlan *b, int n, int *mobile) {
    int pris[HD_MAX_BLOCS] = {0};
    for (int i = 0; i < a->nb_blocs; i++) {
        HdRect r = a->blocs[i], s = r;
        int j = -1, dx = 0, dy = 0, cout = 1000;
        for (int k = 0; k < b->nb_blocs; k++) {
            HdRect f = b->blocs[k];
            int x, y;
            if (pris[k] || !hd_lier_bloc(r, f, &x, &y)) {
                continue;
            }
            int distance = abs(x) + abs(y);
            if (distance >= cout) {
                continue;
            }
            j = k;
            dx = x;
            dy = y;
            cout = distance;
        }
        if (j >= 0) {
            pris[j] = 1;
            s = b->blocs[j];
        } else if (hd_entree_bloc(r, &dx, &dy)) {
            s.x += dx;
            s.y += dy;
        }
        if (dx || dy) {
            *mobile = 1;
        }
        if (!hd_italiques(a, b, r, j >= 0 ? s : (HdRect){0}, dx, dy, &n)) {
            hd_paire_bloc(n++, r, s, dx, dy);
        }
    }
    for (int i = 0; i < b->nb_blocs; i++) {
        if (!pris[i]) {
            HdRect s = b->blocs[i], r = s;
            int x, y;
            if (!hd_entree_bloc(s, &x, &y)) {
                continue;
            }
            r.x += x;
            r.y += y;
            if (!hd_italiques(a, b, (HdRect){0}, s, -x, -y, &n)) {
                hd_paire_bloc(n++, r, s, -x, -y);
            }
            *mobile = 1;
        }
    }
    return n;
}

// Le texte du générique monte d'un pixel un pas sur deux. Chercher une
// même ligne dans les deux listes, sans confondre deux lignes successives.
static int hd_rouleau(const HdPlan *a, const HdPlan *b) {
    if (!a->bilan || !b->bilan || a->generique != 3 || b->generique != 3) {
        return 0;
    }
    for (int i = 0; i < a->n; i++) {
        HdRect r = a->rect[i];
        if (r.cx != 832 || r.cy != 2) {
            continue;
        }
        for (int j = 0; j < b->n; j++) {
            HdRect s = b->rect[j];
            if (r.x != s.x || r.w != s.w || !hd_motif(r, s)) {
                continue;
            }
            if (r.y == s.y + 1) {
                return 1;
            }
            if (r.y == s.y) {
                return -1;
            }
        }
    }
    return 0;
}

static int hd_premier_plan(const HdPlan *p) {
    int n = 0;
    for (int i = 0; i < p->n; i++) {
        HdRect r = p->rect[i];
        if (r.cx == 832 && r.cy >= 51 && r.cy <= 54) {
            hd_ajouter(n++, r, r, HD_MODE_TUILE, 1);
        }
    }
    HdRect ecran = {.w = 320, .h = 256};
    hd_ajouter(n++, ecran, ecran, HD_MODE_PAGE_TEXTE, 1);
    for (int i = 0; i < p->lettres; i++) {
        HdRect r = p->texte[i], s = r;
        s.y++;
        hd_ajouter(n++, r, s, HD_MODE_GLYPHE, 1);
    }
    return n;
}

static int hd_blocs_actifs(const HdPlan *a, const HdPlan *b) {
    return a->bilan && b->bilan && !a->generique && !b->generique && a->fond_bilan >= 0 &&
           b->fond_bilan >= 0 && (a->nb_blocs || b->nb_blocs) &&
           a->n + b->n + a->nb_blocs + b->nb_blocs <= HD_ID_MAX;
}

static int hd_mode_dessin(HdRect r, int superpose, int bloc) {
    if (r.source) {
        return HD_MODE_CANEVAS;
    }
    if (superpose) {
        return HD_MODE_ELEMENT;
    }
    if (bloc || hd_fiche(r)) {
        return HD_MODE_BLOC;
    }
    if (r.cx == 1008 && r.cy == 137) {
        return HD_MODE_OMBRE;
    }
    return hd_ligne(r) ? HD_MODE_LIGNE : HD_MODE_TUILE;
}

static int hd_comparer(const HdPlan *a, const HdPlan *b) {
    if ((unsigned)a->n > HD_MAX_RECTS || (unsigned)b->n > HD_MAX_RECTS) {
        return 0;
    }
    int dx = 0, dy = 0, n = 0, mobile = 0;
    int pris[HD_MAX_RECTS] = {0};
    int superpose = a->scene == HD_INTERFACE;
    if (superpose) {
        HdRect fond = {.w = 320, .h = 256};
        hd_ajouter(n++, fond, fond, HD_MODE_DECOR, 1);
    }
    if (a->scene == HD_CARTE) {
        if (!a->n || !b->n) {
            return 0;
        }
        // Le réseau de cases en quinconce est périodique de 80 par 40.
        HdRect x = a->rect[0], y = b->rect[0];
        if (!hd_grille(x) || !hd_grille(y)) {
            return 0;
        }
        dx = hd_decalage(y.x % 80 - x.x % 80, 80);
        dy = hd_decalage(y.y % 40 - x.y % 40, 40);
    }
    for (int i = 0; i < a->n; ++i) {
        if (i == 20 && hd_blocs_actifs(a, b)) {
            n = hd_resultats(a, b, n, &mobile);
        }
        HdRect r = a->rect[i], s = r;
        int j = hd_associer(r, b, pris, dx, dy);
        int bloc = (r.cx == 704 && r.cy == 256) || a->scene == HD_LANGUE;
        int type = hd_mode_dessin(r, superpose, bloc);
        if (j >= 0) {
            pris[j] = 1;
            s = b->rect[j];
            if (hd_ligne(r)) {
                // Les lettres hors cadre sont éliminées en amont. Conserver
                // l'étendue de la plus longue des deux lignes sans l'étirer.
                if (superpose && (s.x <= 0 || r.x <= 0)) {
                    if (s.w > r.w) {
                        r.x += r.w - s.w;
                    } else {
                        s.x += s.w - r.w;
                    }
                }
                if (s.w > r.w) {
                    r.w = s.w;
                }
                s.w = r.w;
            }
            if (hd_auto(r)) {
                // L'ancrage au sol reste le même quand la voiture tourne.
                s.x += (s.w - r.w) / 2;
                s.y += s.h - r.h;
                s.w = r.w;
                s.h = r.h;
            }
        } else if (superpose) {
            hd_bord(&s);
        } else if (hd_fiche(r)) {
            s.x = -r.w;
        } else if (type == HD_MODE_LIGNE && r.x > 300) {
            s.x = 320;
        } else if (type == HD_MODE_LIGNE && r.y > 236) {
            s.y = 256;
        } else if (a->scene == HD_CARTE) {
            s.x += dx;
            s.y += dy;
        } else if (r.cx == 576 && b->scene == HD_CIRCUIT && r.x > -160 && r.x < 280) {
            return 0;
        }
        if (s.x != r.x || s.y != r.y || s.w != r.w || s.h != r.h) {
            mobile = 1;
        }
        if (!hd_italiques(a, b, r, j >= 0 ? s : (HdRect){0}, s.x - r.x, s.y - r.y, &n)) {
            hd_ajouter(n++, r, s, type, j >= 0 && (hd_ligne(r) || hd_motif(r, s)));
        }
    }
    for (int i = 0; i < b->n; ++i) {
        if (!pris[i]) {
            HdRect s = b->rect[i], r = s;
            if (superpose) {
                if (!hd_bord(&r)) {
                    continue;
                }
                mobile = 1;
            } else if (hd_fiche(s)) {
                r.x = -r.w;
                mobile = 1;
            } else if (hd_ligne(s) && s.x > 300) {
                r.x = 320;
            } else if (hd_ligne(s) && s.y > 236) {
                r.y = 256;
            } else if (s.cx == 1008 && s.cy == 136 && s.y < 0) {
                r.y = -s.h;
            } else if (b->scene == HD_CARTE && (dx || dy) &&
                       (s.x < abs(dx) || s.x + s.w > 640 - abs(dx) || s.y < abs(dy) ||
                        s.y + s.h > 512 - abs(dy))) {
                r.x -= dx;
                r.y -= dy;
            } else {
                continue;
            }
            int type = hd_mode_dessin(s, superpose, 0);
            if (!hd_italiques(a, b, (HdRect){0}, s, s.x - r.x, s.y - r.y, &n)) {
                hd_ajouter(n++, r, s, type, 1);
            }
        }
    }
    if (!mobile && a->scene == HD_FICHES && b->scene == HD_FICHES) {
        int total = hd_portraits(a, b, n);
        mobile = total > n;
        n = total;
    }
    return mobile && n <= HD_ID_MAX ? n : 0;
}
