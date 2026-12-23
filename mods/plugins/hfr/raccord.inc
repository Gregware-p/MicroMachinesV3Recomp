static int hd_raccorder(const HdPlan *a, const HdPlan *b, const HdMaillage *nouveau,
                        HdVolume *limites) {
    if (a->faces <= 0 || a->faces > HD_FACES || b->faces <= 0 || b->faces > HD_FACES ||
        (unsigned)nouveau->pose.n > HD_POINTS || (unsigned)hd_ancien.pose.n > HD_POINTS ||
        a->famille != b->famille || a->scene != b->scene || a->lw != b->lw || a->lh != b->lh ||
        a->lx != b->lx || a->ly != b->ly) {
        return 0;
    }
    int n = 0, mobile = 0;
    *limites = (HdVolume){.gauche = 320, .haut = 256};
    int arrivee[HD_POINTS] = {0};
    for (int i = 0; i < b->faces; i++) {
        int j = nouveau->faces[i].indice;
        if (j < -3 || j > HD_POINTS - 3) {
            return 0;
        }
        if (j >= 0) {
            arrivee[j] = i + 1;
        }
    }
    // Dessiner d'abord les faces communes dans l'ordre de la pose de
    // départ. Compléter avec les faces nouvellement visibles de l'arrivée.
    for (int cote = 0; cote < 2; cote++) {
        const HdMaillage *source = cote ? nouveau : &hd_ancien;
        const HdMaillage *autre = cote ? &hd_ancien : nouveau;
        for (int i = 0; i < (cote ? b : a)->faces; i++) {
            const HdFace *f = &source->faces[i];
            int j = f->indice;
            // -1 désigne une face ordonnée de l'étoile, -2 et -3 l'ombre.
            if (j < -3 || j > HD_POINTS - 3) {
                return 0;
            }
            if (cote && (j < 0 || !arrivee[j])) {
                continue;
            }
            if (j == -1 && i >= b->faces) {
                return 0;
            }
            const HdFace *fin = f;
            if (!cote && j == -1) {
                fin = &autre->faces[i];
            }
            if (j >= 0 && arrivee[j]) {
                fin = &nouveau->faces[arrivee[j] - 1];
                arrivee[j] = 0;
            }
            float (*ligne)[4] = hd_noeuds[n++];
            int change = 0;
            for (int k = 0; k < 3; k++) {
                uint32_t xy = f->xy[k], cible = xy;
                if (j == -1) {
                    cible = autre->faces[i].xy[k]; // rayons de l'étoile
                } else {
                    // Les deux triangles de l'ombre partagent leur diagonale.
                    static const int coins[2][3] = {{0, 1, 2}, {2, 1, 3}};
                    int r = j >= 0 ? j + k : coins[-j - 2][k];
                    if (r < autre->pose.n && r < source->pose.n) {
                        if (autre->pose.points[r].cle != source->pose.points[r].cle) {
                            return 0;
                        }
                        cible = autre->pose.points[r].xy;
                    }
                }
                // La précision de deux pages fixes peut différer. Seule
                // une animation du jeu doit déclencher le redessin.
                if (xy != cible) {
                    mobile = 1;
                }
                if (xy != cible || f->couleur[k] != fin->couleur[k]) {
                    change = 1;
                }
                for (int l = 0; l < 2; l++) {
                    uint32_t point = l == cote ? xy : cible;
                    // Une face cachée à l'autre pose n'a que sa projection GTE.
                    const HdFace *pose = l == cote ? f : fin == f ? NULL : fin;
                    ligne[2 * k][l * 2] = (int16_t)point + (pose ? pose->correction[k][0] : 0);
                    ligne[2 * k][l * 2 + 1] =
                        (int16_t)(point >> 16) + (pose ? pose->correction[k][1] : 0);
                }
                ligne[2 * k + 1][0] = f->uv[k * 2];
                ligne[2 * k + 1][1] = f->uv[k * 2 + 1];
                ligne[2 * k + 1][2] = (float)(f->couleur[k] & 0xffffff);
                ligne[2 * k + 1][3] = (float)(fin->couleur[k] & 0xffffff);
            }
            // Garder les faces fixes pour les occultations mais limiter la
            // recomposition aux triangles qui bougent ou changent de teinte.
            if (change) {
                for (int k = 0; k < 3; k++) {
                    hd_sommet(limites, ligne[2 * k][0], ligne[2 * k][1]);
                    hd_sommet(limites, ligne[2 * k][2], ligne[2 * k][3]);
                }
            }
            ligne[6][0] = f->cx;
            ligne[6][1] = f->cy;
            ligne[6][2] = f->page;
        }
    }
    if (b->famille == HD_CHRONO && limites->haut < 49) {
        limites->haut = 49;
    }
    return mobile ? n : 0;
}
