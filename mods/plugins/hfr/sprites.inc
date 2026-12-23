// Le premier triangle connaît la texture effectivement choisie et le
// décalage déjà calculé par le moteur. Conserver l'ordre et les avances.
static void hd_source_rect(int x, int y, int w, int h, int cx, int cy, int semi, float dy,
                           const GpuHdTextureImage *image) {
    HdRect *r = hd_cible;
    hd_cible = NULL;
    if (!r || r->cx != cx || r->cy != cy || r->w != w || r->h != h || x != r->x + s_area_x1 ||
        y != r->y + s_area_y1 || w != r->du || h != r->dv || w <= 0 || h <= 0) {
        return;
    }
    HdPlan *p = &hd_pages[s_area_y1 >= 256];
    int additif = hd_caracteristique(*r) || (hd_ligne(*r) && h == 18);
    if (semi >= 0 && !(additif && semi == 1)) {
        return;
    }
    int texte = p->generique == 2 || additif;
    if (!image) {
        if (texte || (cx == 64 && w >= 32 && h >= 24)) {
            r->source = 1;
        }
        return;
    }
    const uint32_t width = (uint32_t)w, height = (uint32_t)h;
    if ((image->alpha_mode != 2 && !(additif && image->alpha_mode == 3)) || image->origin_u != r->u ||
        image->origin_v != r->v || image->source_width != width || image->source_height != height ||
        image->width != width * 16u || image->height != height * 16u ||
        (!texte && !(cx == 832 && h <= 32 && (w <= 36 || h <= 4)) && (h < 26 || h > 32 || w > 28))) {
        return;
    }
    const HdCase *c = hd_canevas(image);
    if (!c) {
        return;
    }
    r->tu = c->x;
    r->tv = c->y;
    r->dy = dy;
    r->source = image->alpha_mode;
    p->atlas = hd_atlas.tex;
}
