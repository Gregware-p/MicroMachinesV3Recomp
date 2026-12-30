// Synthetic mapped spans and interleaved atlas allocations. No game or GL.
#include <assert.h>
#include "sampling.inc"

int main(void) {
    assert(hd_canvas_contains(128, 96, 8, 16, 120, 80));
    assert(!hd_canvas_contains(128, 96, 9, 16, 120, 80));
    assert(!hd_canvas_contains(128, 96, 8, 17, 120, 80));
    assert(!hd_canvas_contains(128, 96, -1, 0, 1, 1));
    assert(!hd_canvas_contains(128, 96, 0, 0, 1, 0));
    assert(!hd_canvas_contains(128, 96, INT32_MAX, 0, 1, 1));
    assert(!hd_canvas_contains(0, 0, 0, 0, 1, 1));
    // Same draw size, different packs, cropped and mirrored UVs.
    assert(hd_source_extent(8, 20, 8, 192, 12) == 192);
    assert(hd_source_extent(8, 20, 8, 90, 12) == 90);
    assert(hd_source_extent(20, 8, 20, 512, 32) == 192);
    assert(hd_source_extent(8, 8, 20, 31, 16) == 24);
    assert(hd_source_extent(2, 2, 2, 192, 12) == 1);
    assert(hd_source_extent(0, 12, 0, 192, 0) == 0);
    assert(hd_source_extent(0, 12, 0, HD_CANVAS_LIMIT + 1, 12) == 0);

    HdLayout layout = {.side = 16, .width = 32, .height = 40};
    // An abandoned growth request must not consume a row.
    assert(hd_find_shelf(&layout, 32, 24, 1));
    HdShelf *a = hd_find_shelf(&layout, 24, 12, 1);
    assert(a && !a->x && !a->y);
    hd_commit_shelf(&layout, a, 24, 1);
    HdShelf *b = hd_find_shelf(&layout, 16, 8, 0);
    assert(b && b->y == 12);
    hd_commit_shelf(&layout, b, 16, 0);
    assert(hd_find_shelf(&layout, 8, 10, 1) == a && a->x == 24);
    hd_commit_shelf(&layout, a, 8, 1);
    HdShelf *c = hd_find_shelf(&layout, 32, 12, 1);
    assert(c && c->y == 20);
    hd_commit_shelf(&layout, c, 32, 1);
    assert(!hd_find_shelf(&layout, 1, 1, 1));
    HdShelf *last = hd_find_shelf(&layout, 16, 8, 0);
    assert(last && last->y == 32);
    hd_commit_shelf(&layout, last, 16, 0);
    assert(!hd_find_shelf(&layout, 1, 1, 0));
    return 0;
}
