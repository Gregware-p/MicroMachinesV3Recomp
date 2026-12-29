/* HD shadows of the objects on the tracks (part of mmv3.hd-textures).
 *
 * The shadows are on the disc in no form: while a race loads, the game draws
 * every object from above, shrinks the drawing into cells of 64x64 and keeps
 * one bit a pixel, four cells to a 4-bit picture. The renderer has the same
 * drawing at the internal resolution, so its outline is read there instead and
 * given to the engine as the HD picture of the texture the game uploads.
 * OpenGL only, and only while an HD pack is on: otherwise nothing is read and
 * the shadows stay as they were. The game's own data is never written. */
#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>

#include "cpu_state.h"
#include "gpu_gl_renderer.h"
#include "gpu_hd_textures.h"
#include "hd_texture_pack.h"
#include "mod_plugins.h"
#include "mmv3_shadows.h"

/* AGREE_MIN is only a safety net: a drawing under it is refused, but a wrong one of nearly the same shape can score
 * more (909 to 984 seen, right ones start at 917). What proves a language is the right address in the game's code
 * and the pictures compared with English and looked at. */
enum { SP_U0 = 120, SP_U1 = 124, SP_V1 = 48, AGREE_MIN = 900 };

enum { CELL_WORD = 0x3BC20001, END_WORD = 0x26E40070, LOAD_BIT = 0x8F83 };

/* MICRO.<language>, in the order ENG FRA GER ITA SPA: where a cell has been uploaded (with the word found there) and
 * where the last object is done. Each disc has its own program, so its own build of this file and its own table.
 * American ENG to ITA load the bit number first and compare after: there the site is the load itself. */
static const struct { uint32_t cell, word, end; } k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {0x8006E148u, 0x8F830CACu, 0x8006D564u}, {0x8006DEBCu, 0x8F830C80u, 0x8006D2D8u},
    {0x8006DE10u, 0x8F830C6Cu, 0x8006D22Cu}, {0x8006E058u, 0x8F830C4Cu, 0x8006D474u},
    {0x8006D354u, CELL_WORD, 0x8006C7C4u}};
#else
    {0x8006D15Cu, CELL_WORD, 0x8006C5CCu}, {0x8006D1F4u, CELL_WORD, 0x8006C664u},
    {0x8006D1A0u, CELL_WORD, 0x8006C610u}, {0x8006D3ECu, CELL_WORD, 0x8006C85Cu},
    {0x8006D374u, CELL_WORD, 0x8006C7E4u}};
#endif

static ShadowPicture s_pic;
static uint32_t *s_argb;
static int s_argb_px;
static int s_off;    /* debug command: "off" / "on" */
static struct { unsigned cells, read, differ, given, refused, us; } s_n;

static void give(void) {
    static uint8_t rgba[SH_HD * SH_HD * 4];
    if (!s_pic.cells) return;
    for (int i = 0; i < SH_HD * SH_HD; ++i) {
        rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = s_pic.px[i];
        rgba[i * 4 + 3] = 255;
    }
    if (gpu_hd_textures_add_picture(s_pic.words, 16, SH_CELL, HD_TEXTURE_PALETTE_INDEXED, rgba, SH_HD, SH_HD)) ++s_n.given;
    else ++s_n.refused;
    s_pic.cells = 0;
}

static void on_cell(CPUState *cpu, uint32_t address) {
    if (s_off || !gpu_hd_textures_replacements_enabled()) return;
    /* The instruction here or the next one loads the number of the bit, from an address of its own in each language. */
    uint32_t load = psx_mod_read_word(address);
    if (load >> 16 != LOAD_BIT) load = psx_mod_read_word(address + 4u);
    if (load >> 16 != LOAD_BIT) return;
    const Uint64 t0 = SDL_GetTicksNS();
    const uint32_t sp = cpu->gpr[29], src = cpu->gpr[16];
    const int bit = (int)(psx_mod_read_word(cpu->gpr[28] + (uint32_t)(int16_t)load) & 3u);
    const int u0 = psx_mod_read_byte(sp + SP_U0), u1 = psx_mod_read_byte(sp + SP_U1);
    const int v0 = (int)(cpu->gpr[23] & 255u), v1 = psx_mod_read_byte(sp + SP_V1);
    ++s_n.cells;
    if (bit == 0) give();
    for (int i = 0; i < SH_WORDS; ++i) s_pic.words[i] = psx_mod_read_half(src + (uint32_t)i * 2u);
    /* Bits still to come hold what was in video memory before: keep them as the game has them. The same for
     * the bits before this one when the picture was begun without us (HD turned on while the race loads). */
    shadow_native_bits(&s_pic, s_pic.cells ? (15u << bit) & 15u : 15u);
    ++s_pic.cells;
    if (u1 > u0 && v1 > v0) {
        int ow = 0, oh = 0;
        const int cap = (u1 - u0) * (v1 - v0) * 256;    /* up to 16x */
        if (cap > s_argb_px) {
            uint32_t *more = (uint32_t *)realloc(s_argb, (size_t)cap * 4u);
            if (!more) return;
            s_argb = more; s_argb_px = cap;
        }
        if (gl_renderer_read_display_hires(u0, v0, u1 - u0, v1 - v0, s_argb, s_argb_px, &ow, &oh) > 0) {
            shadow_hd_bit(&s_pic, bit, s_argb, ow, oh);
            if (shadow_agree(&s_pic, bit) >= AGREE_MIN) ++s_n.read;
            else { shadow_native_bits(&s_pic, 1u << bit); ++s_n.differ; }    /* not the drawing we expected */
        }
    }
    if (bit == 3) give();
    s_n.us += (unsigned)((SDL_GetTicksNS() - t0) / 1000u);
}

static void on_end(CPUState *cpu, uint32_t address) { (void)cpu; (void)address; give(); }

static int shadow_stats(const char *args, char *out, int cap) {
    if (args && *args) s_off = args[0] == 'o' && args[1] == 'f';
    snprintf(out, (size_t)cap, "cells=%u read=%u differ=%u given=%u refused=%u us=%u", s_n.cells, s_n.read, s_n.differ, s_n.given, s_n.refused, s_n.us);
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_register_shadows) {
    for (size_t i = 0; i < sizeof k_sites / sizeof *k_sites; ++i) {
        psx_mod_register_instruction_plugin("mmv3.hd-textures", k_sites[i].cell, k_sites[i].word, on_cell);
        psx_mod_register_instruction_plugin("mmv3.hd-textures", k_sites[i].end, END_WORD, on_end);
    }
    psx_mod_register_command("mmv3_shadow_stats", shadow_stats);
}
