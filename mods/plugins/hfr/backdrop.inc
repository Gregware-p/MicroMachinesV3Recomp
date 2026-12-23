/* The front end repacks its 4-bit atlas between menus. Identify unscaled
 * title sprites by their native palette and canvas, never a pack index.
 * Most faces start 15 rows above the bottom on the title's sloping axis.
 * Three short marks have extra padding. Two share a size with letters,
 * whose extrusion always touches the first row. */
static int mmv3_title_anchor(int w, int h, const uint16_t *row)
{
    if (w == 12 && h == 27) return 13;
    if ((w == 12 && h == 26) || (w == 16 && h == 27)) {
        int i = 0;
        while (i < w / 4 && !row[i]) ++i;
        if (i == w / 4) return w == 12 ? 24 : 18;
    }
    if ((w == 12 && h == 26) || (w == 16 && h >= 26 && h <= 28) ||
        (w == 20 && h >= 26 && h <= 30) || (w == 24 && (h == 28 || h == 31)) ||
        (w == 28 && h == 32))
        return h - 15;
    return 0;
}

typedef struct {
    uint64_t frame;
    int valid, x, line;
    float dy;
} Mmv3TitleRun;

/* The game emits right to left. On a -1/2 slope, rounding Y to whole
 * pixels can move 2*Y + X by one. Keep the first face's phase until the
 * next run. Never change advances, animation or guest coordinates. */
static float mmv3_title_offset(Mmv3TitleRun *run, uint64_t frame,
                               int x, int y, int w, int h, int cx, int cy,
                               int depth, int page_x, int page_y,
                               const int uv[4], const uint16_t *vram)
{
    if (!vram || depth != 0 || cx != 64 || (cy != 256 && cy != 295) ||
        w < 12 || w > 28 || h < 26 || h > 32 ||
        uv[0] < 0 || uv[1] < 0 || uv[2] > 255 || uv[3] > 255 ||
        (uv[0] & 3) || uv[2] - uv[0] + 1 != w || uv[3] - uv[1] + 1 != h)
        return 0;
    const int u = page_x + uv[0] / 4, v = page_y + uv[1];
    if (u < 0 || u > VRAM_W - w / 4 || (unsigned)v >= VRAM_H) return 0;
    const int top = mmv3_title_anchor(w, h, vram + v * VRAM_W + u);
    if (!top) return 0;
    const int line = 2 * (y + top) + x;
    const int delta = run->line - line;
    if (!run->valid || frame != run->frame || x >= run->x ||
        run->x - x > 25 || delta < -1 || delta > 1)
        run->line = line;
    run->frame = frame;
    run->valid = 1;
    run->x = x;
    return (run->line - line) * 0.5f;
}

/* MMV3 snapshots a 640x512 map in 20x4 tiles, then expands the 320x256
 * background in 10x2 tiles on return. Each tile copies a strip to the
 * same staging area and draws two triangles. Track this exact sequence
 * as it happens. Release builds have no diagnostic event history. */
typedef struct {
    uint64_t hd_frame;
    int source, saved, expanding, step;
} Mmv3Backdrop;

static int mmv3_tile_event(const Mmv3Backdrop *map, int kind,
                           int x, int y, int right, int bottom)
{
    const int up = map->expanding;
    const int tile = map->step / 4;
    const int cols = up ? 10 : 20;
    if (tile >= (up ? 20 : 80)) return 0;
    const int u = tile % cols * 32, v = tile / cols * 128;
    const int sx = up ? 640 + u : u, sy = up ? 256 + v : v;
    const int h = sy == 384 ? 128 : 130;
    switch (map->step % 4) {
    case 0:
        return kind == GL_COH_COPY_SRC && x == sx && y == sy &&
               right == sx + 33 && bottom == sy + h - 1;
    case 1:
        return kind == GL_COH_COPY && x == 960 && y == 0 &&
               right == 993 && bottom == h - 1;
    default:
        return kind == GL_COH_DRAW && x == (up ? u * 2 : 640 + u / 2) &&
               y == (up ? v * 2 : 256 + v / 2) &&
               right == x + (up ? 64 : 16) &&
               bottom == (up ? (v ? 511 : 256) : y + h / 2 - 1);
    }
}

static void mmv3_backdrop_event(Mmv3Backdrop *map, uint64_t frame, int kind,
                                int x, int y, int right, int bottom)
{
    if (kind == GL_COH_PACK || kind == GL_COH_PEEK ||
        kind == GL_COH_ENSURE || kind == GL_COH_PRESENT)
        return;
    if (kind != GL_COH_COPY_SRC && x < 320 && y < 256)
        map->saved = 0;
    if (!map->step) {
        if (kind != GL_COH_COPY_SRC) return;
        map->expanding = x == 640 && y == 256;
        /* The last map draw precedes the snapshot by up to two frames. */
        if (map->expanding ? !map->saved : (!map->source || frame - map->hd_frame > 2))
            return;
    }
    if (mmv3_tile_event(map, kind, x, y, right, bottom)) {
        ++map->step;
        if (map->expanding) map->saved = 0;
        else map->source = 0;
    } else {
        map->step = 0;
    }
}

static int mmv3_snapshot(const Mmv3Backdrop *map, int sx, int sy,
                          int dx, int dy, int w, int h)
{
    return !map->expanding && map->step == 80 * 4 &&
           sx == 640 && sy == 256 && dx == 0 && dy == 0 && w == 320 && h == 256;
}

static int mmv3_restore(const Mmv3Backdrop *map)
{
    return map->expanding && map->step == 20 * 4;
}
