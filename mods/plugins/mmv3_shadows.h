/* HD shadows of the objects on the tracks: the arithmetic, apart from the engine (mmv3_shadows.c). */
#ifndef MMV3_SHADOWS_H
#define MMV3_SHADOWS_H
#include <stdint.h>
#include <string.h>

enum { SH_CELL = 64, SH_HD = 256, SH_WORDS = 16 * SH_CELL };

/* One 4-bit picture holds four silhouettes, one per bit. */
typedef struct {
    uint8_t px[SH_HD * SH_HD];   /* the index of every HD pixel */
    uint16_t words[SH_WORDS];    /* the picture as the game last uploaded it */
    int cells;                   /* silhouettes read since the picture was begun */
} ShadowPicture;

/* The game's own picture, enlarged without smoothing, for the bits of `mask`. */
static inline void shadow_native_bits(ShadowPicture *s, unsigned mask) {
    for (int y = 0; y < SH_HD; ++y)
        for (int x = 0; x < SH_HD; ++x) {
            const int u = x * SH_CELL / SH_HD, v = y * SH_CELL / SH_HD;
            const unsigned n = (s->words[v * 16 + u / 4] >> ((u & 3) * 4)) & 15u;
            uint8_t *p = &s->px[y * SH_HD + x];
            *p = (uint8_t)((*p & ~mask) | (n & mask));
        }
}

/* The drawing the game shrinks into this cell, ow x oh pixels read from the renderer: any colour is shadow. */
static inline void shadow_hd_bit(ShadowPicture *s, int bit, const uint32_t *argb, int ow, int oh) {
    for (int y = 0; y < SH_HD; ++y) {
        const uint32_t *row = argb + (size_t)((2 * y + 1) * oh / (2 * SH_HD)) * (size_t)ow;
        for (int x = 0; x < SH_HD; ++x) {
            const unsigned on = (row[(2 * x + 1) * ow / (2 * SH_HD)] & 0xFFFFFFu) != 0;
            uint8_t *p = &s->px[y * SH_HD + x];
            *p = (uint8_t)((*p & ~(1u << bit)) | (on << bit));
        }
    }
}

/* How much of the shadow, in thousandths, the game's picture and the drawing share for one bit. The game thins its
 * drawing by dropping pixels, so an edge may be one pixel off: only shadow with none of the other's within one pixel
 * counts against it. 1000 when both are empty, 0 when one of them has lost the shadow. */
static inline int shadow_agree(const ShadowPicture *s, int bit) {
    uint8_t game[SH_CELL + 2][SH_CELL + 2] = {{0}}, some[SH_CELL + 2][SH_CELL + 2] = {{0}}, most[SH_CELL + 2][SH_CELL + 2] = {{0}};
    const int k = SH_HD / SH_CELL;
    int alone = 0, either = 0;
    for (int v = 0; v < SH_CELL; ++v)
        for (int u = 0; u < SH_CELL; ++u) {
            int on = 0;
            for (int j = 0; j < k; ++j) for (int i = 0; i < k; ++i) on += (s->px[(v * k + j) * SH_HD + u * k + i] >> bit) & 1;
            game[v + 1][u + 1] = (uint8_t)((s->words[v * 16 + u / 4] >> ((u & 3) * 4 + bit)) & 1);
            some[v + 1][u + 1] = on > 0; most[v + 1][u + 1] = on * 2 >= k * k;
        }
    for (int v = 1; v <= SH_CELL; ++v)
        for (int u = 1; u <= SH_CELL; ++u) {
            int by_game = 0, by_drawing = 0;
            for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) { by_game |= game[v + j][u + i]; by_drawing |= some[v + j][u + i]; }
            alone += (game[v][u] && !by_drawing) || (most[v][u] && !by_game);
            either += game[v][u] || most[v][u];
        }
    return either ? 1000 - alone * 1000 / either : 1000;
}
#endif
