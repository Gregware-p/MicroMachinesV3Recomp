// Pure atlas geometry shared with the disc-free renderer checks.
#include <math.h>
#include <stdint.h>
#include <stddef.h>

enum { HD_CANVAS_LIMIT = 4096, HD_CANVAS_ROWS = 128 };

// Canvas coordinates feed texelFetch, which does not clamp to the texture.
// Test sizes before subtracting so even a corrupted extent cannot overflow.
static int hd_canvas_contains(int width, int height, int x, int y, int w, int h) {
    return w > 0 && h > 0 && w <= width && h <= height &&
           x >= 0 && y >= 0 && x <= width - w && y <= height - h;
}

// Use the mapped UV span, not the screen rectangle or the whole PNG.
// The renderer supplies dimensions even when only the GL copy survives.
static int hd_source_extent(float a, float b, float c, uint32_t pixels, uint32_t units) {
    if (!pixels || !units) return 0;
    double span = fmaxf(a, fmaxf(b, c)) - fminf(a, fminf(b, c));
    double size = ceil(span * pixels / units);
    return size >= 0 && size <= HD_CANVAS_LIMIT ? (size < 1 ? 1 : (int)size) : 0;
}

typedef struct {
    int x, y, height;
} HdShelf;

// Compact captures retain the viewport budget even if a pack fills every
// extra row. Both pools use the same GPU surface and append in draw order.
typedef struct {
    HdShelf shelves[2][HD_CANVAS_ROWS];
    int rows[2], used[2], side, width, height;
} HdLayout;

// Propose a placement. Commit the row only after the GPU allocation succeeds.
static HdShelf *hd_find_shelf(HdLayout *layout, int w, int h, int extra) {
    int width = extra ? layout->width : layout->side;
    int height = extra ? layout->height - layout->side : layout->side;
    if (w < 1 || h < 1 || w > width || h > height) return NULL;
    HdShelf *row = NULL;
    for (int i = 0; i < layout->rows[extra]; i++) {
        HdShelf *candidate = &layout->shelves[extra][i];
        if (candidate->height >= h && candidate->x + w <= width &&
            (!row || candidate->height < row->height))
            row = candidate;
    }
    if (row) return row;
    if (layout->rows[extra] == HD_CANVAS_ROWS || layout->used[extra] + h > height)
        return NULL;
    row = &layout->shelves[extra][layout->rows[extra]];
    *row = (HdShelf){0, layout->used[0] + layout->used[1], h};
    return row;
}

static void hd_commit_shelf(HdLayout *layout, HdShelf *row, int w, int extra) {
    if (row == &layout->shelves[extra][layout->rows[extra]]) {
        layout->used[extra] += row->height;
        layout->rows[extra]++;
    }
    row->x += w;
}
