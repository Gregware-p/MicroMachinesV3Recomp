/* Les jeux de sommets passent par la même file que les présentations.
 * Aucun verrou par triangle ni consultation de la GTE sur le fil OpenGL. */
#include <stddef.h>

enum {
    HD_CHRONO = 27,
    HD_PARTAGE = 28,
    HD_BOITES = 26,
    HD_PRIX = 25,
    HD_LOUPE = 20,
    HD_POINTS = 4096,
    HD_FACES = 768,
    HD_HISTOIRE = 4
};

typedef struct {
    uint32_t xy, cle;
} HdPoint;

typedef struct {
    uint32_t date;
    int camera, n;
    HdPoint points[HD_POINTS];
} HdPose;

typedef struct {
    uint32_t xy[3], couleur[3];
    int16_t uv[6], cx, cy, page;
    int indice;
    float correction[3][2];
} HdFace;

typedef struct {
    HdFace faces[HD_FACES];
    HdPose pose;
} HdMaillage;

// La GTE écrit hd_calcul sur le fil d'émulation. En différé, seule
// la copie sérialisée est accessible au fil de rendu. Les slots PT
// appartiennent à ce dernier jusqu'à la publication sous le verrou du moteur.
static HdPose hd_calcul;
static HdPose hd_poses[HD_HISTOIRE];
static unsigned hd_serie;
static HdMaillage hd_modeles[PT_MAX_SLOTS], hd_ancien;
static HdFace hd_dessin[2][HD_FACES];

void hd_projeter(uint32_t date, int x, int y, int h, uint32_t xy, const int16_t *v) {
    int camera = 0;
    if (x == 224 && y == 144 && h == 300) {
        camera = HD_CHRONO;
    }
    if (x == 160 && y == 128) {
        camera = h == 300 ? HD_PARTAGE : HD_BOITES;
    }
    if (!camera) {
        return;
    }
    HdPose *s = &hd_calcul;
    if (date != s->date || camera != s->camera) {
        s->date = date;
        s->camera = camera;
        s->n = 0;
    }
    // Indice dans la liste complète, faces rejetées comprises. La clé
    // interdit un raccord entre deux modèles à l'occasion d'un changement.
    uint32_t cle = ((uint32_t)v[0] * 65537u + (uint16_t)v[1]) * 65537u + (uint16_t)v[2];
    if (s->n < HD_POINTS) {
        s->points[s->n++] = (HdPoint){xy, cle};
    }
}

static unsigned hd_octets_pose(int course) {
    if (course || !hd_calcul.n || hd_calcul.n == HD_POINTS) {
        return 0;
    }
    return (unsigned)(offsetof(HdPose, points) + hd_calcul.n * sizeof(HdPoint));
}

// Les images OSD et la pose empruntent une commande dont la longueur
// est un uint32_t. Refuser un total tronqué avant la réservation du moteur.
static uint32_t hd_taille_commande(size_t entete, unsigned pose, int masque, const int32_t largeur[4],
                                   const int32_t hauteur[4]) {
    if (pose > sizeof(HdPose) || entete > UINT32_MAX - pose || (masque & ~15)) {
        return 0;
    }
    uint32_t total = (uint32_t)entete + pose;
    for (int i = 0; i < 4; i++) {
        if (!(masque & (1 << i))) {
            continue;
        }
        if (largeur[i] <= 0 || hauteur[i] <= 0) {
            return 0;
        }
        uint64_t pixels = (uint64_t)largeur[i] * hauteur[i];
        if (pixels > (UINT32_MAX - total) / 4) {
            return 0;
        }
        total += (uint32_t)pixels * 4;
    }
    return total;
}

static void hd_recevoir_pose(const void *source, unsigned octets) {
    const size_t debut = offsetof(HdPose, points);
    if (!source || octets < debut || octets > sizeof(HdPose)) {
        return;
    }
    // La commande n'a pas nécessairement l'alignement de HdPose.
    int n;
    memcpy(&n, (const uint8_t *)source + offsetof(HdPose, n), sizeof n);
    if (n <= 0 || n > HD_POINTS || octets != debut + (size_t)n * sizeof(HdPoint)) {
        return;
    }
    memcpy(&hd_poses[hd_serie], source, octets);
    hd_serie = (hd_serie + 1) % HD_HISTOIRE;
}

static uint32_t hd_xy(int x, int y) { return (uint16_t)x | ((uint32_t)y << 16); }

// Les boîtes et l'auto du prix ont la même caméra. Le prix projette
// d'abord les quatre coins de l'ombre. Le jeu trie ensuite les triangles.
static int hd_indice(const HdPose *s, const HdFace *f, int prix) {
    if (prix && f->cy == 137) {
        if (s->n < 4 || f->xy[1] != s->points[1].xy) {
            return -1;
        }
        if (f->xy[0] == s->points[0].xy && f->xy[2] == s->points[2].xy) {
            return -2;
        }
        if (f->xy[0] == s->points[2].xy && f->xy[2] == s->points[3].xy) {
            return -3;
        }
        return -1;
    }
    for (int i = prix ? 4 : 0; i + 2 < s->n; i += 3) {
        if (s->points[i].xy == f->xy[0] && s->points[i + 1].xy == f->xy[1] &&
            s->points[i + 2].xy == f->xy[2]) {
            return i;
        }
    }
    return -1;
}

static int hd_apparier(int slot, int page, int famille, int n, int etoile) {
    if ((unsigned)slot >= PT_MAX_SLOTS || (unsigned)page >= 2 || n <= 0 || n > HD_FACES || etoile < 0 ||
        etoile > n) {
        return 0;
    }
    HdMaillage *m = &hd_modeles[slot];
    memcpy(m->faces, hd_dessin[page], sizeof(HdFace) * n);
    m->pose.n = 0;
    int prix = famille == HD_PRIX;
    if (prix && etoile != 64) {
        return 0;
    }
    if (n == etoile) {
        return 1;
    }
    // La page exposée peut avoir été projetée avant le VBlank courant.
    // Ne jamais associer une projection sur le seul numéro de trame.
    int meilleur = 0, choix = -1;
    for (int i = 0; i < HD_HISTOIRE; i++) {
        int j = (hd_serie + HD_HISTOIRE - 1 - i) % HD_HISTOIRE;
        const HdPose *s = &hd_poses[j];
        if (!s->n || s->camera != (prix ? HD_BOITES : famille)) {
            continue;
        }
        int score = 0;
        for (int k = etoile; k < n; k++) {
            score += hd_indice(s, &m->faces[k], prix) != -1;
        }
        if (score > meilleur) {
            meilleur = score;
            choix = j;
        }
        if (score == n - etoile) {
            break;
        }
    }
    if (choix < 0 || meilleur != n - etoile) {
        return 0;
    }
    m->pose = hd_poses[choix];
    for (int i = etoile; i < n; i++) {
        m->faces[i].indice = hd_indice(&m->pose, &m->faces[i], prix);
    }
    return 1;
}
