/* Micro Machines V3 (PAL, SLES-00016): race camera zoom (package
 * mods/preloaded/packages/mmv3.zoom, feature "zoom", off by default).
 *
 * Three camera distances in races: Close, Normal (the game's) and Far. The option picks the
 * one a race starts with; Select during a race switches to the next one (Normal, Far, Close).
 *
 * How. Every race frame the race engine (MICRO.xxx) re-initialises its display: a small
 * function (MICRO.ENG 0x80021684) sets the screen offset to (160, 128) and the GTE projection
 * distance H to 256 with SetGeomScreen (MICRO.ENG 0x8008613C, `ctc2 a0,$26`). This plugin wraps
 * SetGeomScreen and, for that one call in a race, passes another H: a larger H narrows the field
 * of view (closer camera), a smaller one widens it (farther camera). The camera itself does not
 * move, so the game's simulation is unchanged.
 *
 * Culling. The race overlay's window builder (FRA 0x8002FEB8, the site mmv3.widescreen hooks)
 * writes a root screen-window node {x0, y0, x1, y1, w, h} = [0, 320] x [0, 256] each frame, and
 * the floor and the objects are culled against it. With a farther camera the picture shows
 * more than that window, so the window is scaled around the screen centre by 256 / H (on top of
 * the widescreen margin when mmv3.widescreen is on). The world's polygons are prebuilt one packet
 * each (0x80140000.., 0x801A4000..), so drawing more of them needs no larger buffer.
 *
 * Select. Read from the BIOS pad buffer of port 1 (0x800139F8: status, id, buttons active-low),
 * the same in the five language builds, once per race frame; a new press switches the zoom.
 * The change runs over ZOOM_STEPS frames.
 *
 * Netplay. This title negotiates content, so the host's mod plan reaches every peer. The zoom
 * state (level, Select edge, transition) lives in the plugin, outside the guest state that
 * rollback snapshots and digests cover, and the scaled window is guest RAM; so during a netplay
 * session (psx_netplay_active) the plugin changes nothing and every peer races with the game's
 * camera.
 *
 * TCP: {"cmd":"mod_cmd","name":"mmv3_zoom_stats"} reports the level, the H in use and counters. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "psx_netplay.h"

#define GAME_H 256          /* race H set every frame by the display init */
#define ZOOM_STEPS 12       /* frames of a zoom change */

typedef struct {
    const char* lang;
    uint32_t geom_screen;   /* SetGeomScreen */
    uint32_t display_ra;    /* return address of the display init's SetGeomScreen(256) call */
    uint32_t win_site;      /* instruction after `jal <root window builder>` (mmv3.widescreen's site) */
    uint32_t win_word;
    uint32_t root_gp;       /* gp offset of the root screen-window node pointer */
} ZoomSite;

static const ZoomSite k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {"ENG", 0x8008723Cu, 0x80021B48u, 0x8004BC9Cu, 0x8F900F40u, 3504u},
    {"FRA", 0x80086F48u, 0x80021B5Cu, 0x8004BD0Cu, 0x8F900F14u, 3460u},
    {"GER", 0x80086E9Cu, 0x80021AB4u, 0x8004BC64u, 0x8F900F00u, 3440u},
    {"ITA", 0x800870E4u, 0x80021C54u, 0x8004BE04u, 0x8F900EE0u, 3408u},
    {"SPA", 0x80086230u, 0x8002185Cu, 0x8004B9F8u, 0x8F900F08u, 3448u},
#else
    {"ENG", 0x8008613Cu, 0x800216ACu, 0x8004B858u, 0x8F900F3Cu, 3500u},
    {"FRA", 0x80086200u, 0x8002175Cu, 0x8004B908u, 0x8F900F40u, 3504u},
    {"GER", 0x80086198u, 0x80021704u, 0x8004B8B0u, 0x8F900F24u, 3476u},
    {"ITA", 0x8008647Cu, 0x800218B0u, 0x8004BA5Cu, 0x8F900F04u, 3444u},
    {"SPA", 0x8008638Cu, 0x800218A0u, 0x8004BA4Cu, 0x8F900F08u, 3448u},
#endif
};
#define N_SITES (sizeof k_sites / sizeof k_sites[0])
static const uint32_t k_geom_guard[4] = {0x48C4D000u, 0x03E00008u, 0x00000000u, 0x48C4D800u};
#define ORI_A0_256 0x34040100u    /* delay slot of the display init's call: ori a0,zero,0x100 */

#define PAD_STATUS 0x800139F8u    /* BIOS pad buffer, port 1: status 0 = ok, id, buttons */
#define PAD_SELECT 0x0001u

/* Levels in switching order: Normal, Far, Close. */
enum { LEVEL_NORMAL, LEVEL_FAR, LEVEL_CLOSE, N_LEVELS };
static const char* const k_level_names[N_LEVELS] = {"normal", "far", "close"};
static const int k_level_h[N_LEVELS] = {256, 192, 320};

static int s_level;             /* current level */
static int s_h = GAME_H;        /* H in use (moves towards the level's H) */
static int s_from = GAME_H, s_step = ZOOM_STEPS;
static int s_select_held;
static uint32_t s_vblanks, s_race_vblank;
static int s_race_seen;
static uint64_t s_set, s_scaled, s_declined, s_switches;

static int race_running(void)
{
    return s_race_seen && s_vblanks - s_race_vblank <= 4u;
}

static void set_level(int level)
{
    s_level = level;
    s_from = s_h;
    s_step = 0;
}

static int wrap_geom(struct CPUState* cpu)
{
    uint32_t ra = cpu->gpr[31];
    if ((cpu->gpr[4] & 0xFFFFu) == GAME_H && s_h != GAME_H && race_running() && !psx_netplay_active()) {
        for (unsigned i = 0; i < N_SITES; ++i) {
            if (ra != k_sites[i].display_ra) continue;
            if (psx_mod_read_word(ra - 4u) == ORI_A0_256 &&
                psx_mod_read_word(ra - 8u) == (0x0C000000u | ((k_sites[i].geom_screen >> 2) & 0x03FFFFFFu))) {
                cpu->gpr[4] = (uint32_t)s_h;
                s_set++;
            }
            break;
        }
    }
    func_override_call_original(cpu);
    return 1;
}

/* One race frame: read Select, advance a zoom change, scale the culling window. */
static void on_window(struct CPUState* cpu, uint32_t address)
{
    if (psx_netplay_active()) return;
    s_race_vblank = s_vblanks;
    s_race_seen = 1;

    if (psx_mod_read_byte(PAD_STATUS) == 0u) {
        int held = (psx_mod_read_half(PAD_STATUS + 2u) & PAD_SELECT) == 0;
        if (held && !s_select_held) {
            set_level((s_level + 1) % N_LEVELS);
            s_switches++;
        }
        s_select_held = held;
    }
    int target = k_level_h[s_level];
    if (s_step < ZOOM_STEPS) {
        s_step++;
        s_h = s_from + (target - s_from) * s_step / ZOOM_STEPS;
    } else {
        s_h = target;
    }

    if (s_h >= GAME_H) return;   /* closer or stock camera: the stock window covers the picture */
    for (unsigned i = 0; i < N_SITES; ++i) {
        if ((k_sites[i].win_site & 0x1FFFFFFFu) != (address & 0x1FFFFFFFu)) continue;
        uint32_t node = psx_mod_read_word(cpu->gpr[28] + k_sites[i].root_gp);
        int x0 = (int16_t)psx_mod_read_half(node + 0u), y0 = (int16_t)psx_mod_read_half(node + 2u);
        int x1 = (int16_t)psx_mod_read_half(node + 4u), y1 = (int16_t)psx_mod_read_half(node + 6u);
        int w = (int16_t)psx_mod_read_half(node + 8u), h = (int16_t)psx_mod_read_half(node + 10u);
        int m = psx_mod_widescreen_x_margin();
        if (m < 0) m = 0;
        int base = 0;
        if (x0 == 0 && x1 == w) base = w;                               /* stock */
        else if (m > 0 && x0 == -m && x1 == w - m) base = w - 2 * m;    /* widened by mmv3.widescreen */
        if ((node & 0xFF000000u) != 0x80000000u || base < 256 || base > 640 ||
            y0 != 0 || y1 != h || h < 200 || h > 512) {
            s_declined++;
            return;
        }
        int hx = (base / 2 + m) * GAME_H / s_h, hy = (h / 2) * GAME_H / s_h;
        int cx = base / 2, cy = h / 2;
        psx_mod_write_half(node + 0u, (uint16_t)(int16_t)(cx - hx));
        psx_mod_write_half(node + 2u, (uint16_t)(int16_t)(cy - hy));
        psx_mod_write_half(node + 4u, (uint16_t)(int16_t)(cx + hx));
        psx_mod_write_half(node + 6u, (uint16_t)(int16_t)(cy + hy));
        psx_mod_write_half(node + 8u, (uint16_t)(int16_t)(2 * hx));
        psx_mod_write_half(node + 10u, (uint16_t)(int16_t)(2 * hy));
        s_scaled++;
        return;
    }
}

static void zoom_vblank(void)
{
    ++s_vblanks;
}

static void zoom_activate(void)
{
    char value[16] = "far";
    psx_mod_current_option_value("start", value, sizeof value);
    s_level = LEVEL_FAR;
    for (int i = 0; i < N_LEVELS; ++i)
        if (strcmp(value, k_level_names[i]) == 0) s_level = i;
    s_h = s_from = k_level_h[s_level];
    s_step = ZOOM_STEPS;
    s_select_held = 1;   /* a Select already held does not switch */
    s_race_seen = 0;
    s_set = s_scaled = s_declined = s_switches = 0;
}

static int zoom_stats(const char* args, char* reply, int cap)
{
    (void)args;
    snprintf(reply, (size_t)cap, "level=%s h=%d race=%d set=%llu scaled=%llu declined=%llu switches=%llu",
             k_level_names[s_level], s_h, race_running(), (unsigned long long)s_set,
             (unsigned long long)s_scaled, (unsigned long long)s_declined, (unsigned long long)s_switches);
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_zoom_register)
{
    char id[64];
    psx_mod_register_activation_plugin("mmv3.zoom", zoom_activate);
    psx_mod_register_vblank_plugin("mmv3.zoom", zoom_vblank);
    for (unsigned i = 0; i < N_SITES; ++i) {
        snprintf(id, sizeof id, "mmv3.zoom:camera.%s", k_sites[i].lang);
        psx_mod_register_function_override(id, k_sites[i].geom_screen, wrap_geom, k_geom_guard, 4, FO_CREDIT_SELF);
        psx_mod_register_instruction_plugin("mmv3.zoom", k_sites[i].win_site, k_sites[i].win_word, on_window);
    }
    psx_mod_register_command("mmv3_zoom_stats", zoom_stats);
}
