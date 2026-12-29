/* Micro Machines V3 (PAL, SLES-00016) widescreen as a trusted static plugin.
 *
 * Package: mods/preloaded/packages/mmv3.widescreen. Activation selects the
 * host display aspect; the framework's native-wide path renders the wider
 * view ([widescreen] in game.toml). The plugin carries no netplay class on
 * purpose: in multiplayer races the visible area is part of the match, so
 * the host's plan, aspect included, applies to every peer. Modelled on
 * MicroManRecomp's mmr.widescreen.
 *
 * Floor window. Each race frame, the race overlay's window builder (FRA
 * 0x8002FEB8, called from the ground-patch pass at 0x8004B900) resets the root
 * screen-window node to [0, W] x [0, H], W = 320. Every floor frustum and its
 * clip planes derive from that node, so the floor stops at the 4:3 edges. The
 * instruction hook runs right after the builder returns and widens the root
 * node by the widescreen culling margin m on both sides: x0 = -m, x1 = W + m,
 * w = W + 2m. The centre (x0 + x1 - W) / 2 stays 0, and y is untouched. At 4:3
 * m is 0 and nothing is written. The node pointer is the word the builder
 * stores at a gp offset, which differs per language. */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"
#include "mod_plugins.h"

typedef struct {
    uint32_t site;      /* instruction after `jal <root window builder>` */
    uint32_t word;      /* its full word: lw s0, <off>(gp) */
    uint32_t root_gp;   /* gp offset of the root node pointer */
} Mmv3WindowSite;

static const Mmv3WindowSite k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {0x8004BD0Cu, 0x8F900F14u, 3460u},   /* MICRO.FRA */
    {0x8004BC9Cu, 0x8F900F40u, 3504u},   /* MICRO.ENG */
    {0x8004BC64u, 0x8F900F00u, 3440u},   /* MICRO.GER */
    {0x8004BE04u, 0x8F900EE0u, 3408u},   /* MICRO.ITA */
    {0x8004B9F8u, 0x8F900F08u, 3448u},   /* MICRO.SPA */
#else
    {0x8004B908u, 0x8F900F40u, 3504u},   /* MICRO.FRA */
    {0x8004B858u, 0x8F900F3Cu, 3500u},   /* MICRO.ENG */
    {0x8004B8B0u, 0x8F900F24u, 3476u},   /* MICRO.GER */
    {0x8004BA5Cu, 0x8F900F04u, 3444u},   /* MICRO.ITA */
    {0x8004BA4Cu, 0x8F900F08u, 3448u},   /* MICRO.SPA */
#endif
};

static uint32_t s_widened;    /* frames whose root node was widened */
static uint32_t s_declined;   /* frames where the node did not look stock */
static uint32_t s_vblanks;    /* vblanks since activation */
static uint32_t s_race_vblank;   /* s_vblanks at the last race frame */
static int s_race_seen;

static void widen_root_window(struct CPUState* cpu, uint32_t address)
{
    s_race_vblank = s_vblanks;   /* the race frame ran: a 3D race scene */
    s_race_seen = 1;
    int32_t m = psx_mod_widescreen_x_margin();
    if (m <= 0) return;
    for (unsigned i = 0; i < sizeof k_sites / sizeof k_sites[0]; ++i) {
        if ((k_sites[i].site & 0x1FFFFFFFu) != (address & 0x1FFFFFFFu)) continue;
        uint32_t node = psx_mod_read_word(cpu->gpr[28] + k_sites[i].root_gp);
        int16_t x0 = (int16_t)psx_mod_read_half(node + 0u);
        int16_t x1 = (int16_t)psx_mod_read_half(node + 4u);
        int16_t w = (int16_t)psx_mod_read_half(node + 8u);
        /* Only the stock full-screen node the builder just wrote. */
        if ((node & 0xFF000000u) != 0x80000000u || x0 != 0 || x1 != w || w < 256 || w > 640) {
            ++s_declined;
            return;
        }
        psx_mod_write_half(node + 0u, (uint16_t)(int16_t)(-m));
        psx_mod_write_half(node + 4u, (uint16_t)(int16_t)(w + m));
        psx_mod_write_half(node + 8u, (uint16_t)(int16_t)(w + 2 * m));
        ++s_widened;
        return;
    }
}

/* Native-wide only while races run. The pre-race screen (vehicle card, target
 * time, a 3D stopwatch) also projects through the GTE, so the GTE heuristic
 * took it for a world scene and revealed the cards and the second stopwatch
 * the game parks just off the 4:3 edges. game.toml turns that heuristic off;
 * this predicate marks a frame as a world scene while the race frame function
 * ran within the last few vblanks (races run at 25 or 50 Hz). Guest-driven,
 * so every netplay peer classifies the same frames.
 *
 * Side shutters (presentation only, psx_mod_set_widescreen_shutter). Once a
 * race is decided they close on the countdown below, so they are shut when
 * the race picture freezes. Any other end (quit, demo timeout) closes them
 * over the frozen last race frame, which the game leaves on screen while it
 * loads the next screen; the scene stays classified wide until they are shut,
 * so the hand-off to the 4:3 pillarbox shows the same bars. A race opens them from closed, starting with its
 * first race frames (the display is masked before the race; nothing earlier
 * can be shown). Pause keeps the race frame running, so nothing moves. */
enum { SHUTTER_FULL = 65536, SHUTTER_VBLANKS = 20 };   /* opening: 0.4 s at 50 Hz */
static uint32_t s_shutter = 0;   /* current opening, 0 = shut */

/* Race decided. The victory camera (FRA 0x8003F3A4) is the only writer of the
 * pause-inhibit flag (set at 0x8003F458, cleared at race init 0x8004EA3C). The
 * race loop then exits on a timer: 320, 350 or 400 logic ticks later depending
 * on how the race ended (AI finisher, human finisher, result message). The
 * tick counter advances once per logic tick and stops while paused. The
 * shutters close over the last SHUTTER_CLOSE_TICKS of the shortest delay, so
 * they are shut by the time the race picture freezes. RAM reads only. */
enum { RACE_EXIT_MIN_TICKS = 320, SHUTTER_CLOSE_TICKS = 25 };
typedef struct {
    uint32_t probe, word;          /* race frame call site and its jal word */
    uint32_t inhibit, tick;        /* u16 pause_inhibit and logic tick counter */
} Mmv3RaceVars;
static const Mmv3RaceVars k_race_vars[] = {
#ifdef MMV3_AMERICAN_DISC
    {0x8004F234u, 0x0C013D1Eu, 0x800BB83Au, 0x800BBFC8u},   /* FRA */
    {0x8004F1C4u, 0x0C013D08u, 0x800BB60Au, 0x800BBDACu},   /* ENG */
    {0x8004F18Cu, 0x0C013CF4u, 0x800BB782u, 0x800BBF08u},   /* GER */
    {0x8004F32Cu, 0x0C013D5Cu, 0x800BB9CAu, 0x800BC130u},   /* ITA */
    {0x8004EDBCu, 0x0C013BFBu, 0x800BAB22u, 0x800BB2A4u},   /* SPA */
#else
    {0x8004ECA4u, 0x0C013BBBu, 0x800BAB0Au, 0x800BB2ACu},   /* FRA */
    {0x8004EBF4u, 0x0C013B8Fu, 0x800BAA3Eu, 0x800BB1E4u},   /* ENG */
    {0x8004EC4Cu, 0x0C013BA5u, 0x800BAA8Eu, 0x800BB228u},   /* GER */
    {0x8004EDF8u, 0x0C013C10u, 0x800BAD72u, 0x800BB4ECu},   /* ITA */
    {0x8004EDE8u, 0x0C013C0Cu, 0x800BAC7Eu, 0x800BB400u},   /* SPA */
#endif
};
static int s_decided;
static uint16_t s_decided_tick;

static int race_running(void)
{
    return s_race_seen && s_vblanks - s_race_vblank <= 4u;
}

static int race_world_scene(void)
{
    return race_running() || s_shutter > 0;
}

/* Opening the race allows, from the decided-race countdown; FULL otherwise. */
static uint32_t race_shutter_limit(void)
{
    const Mmv3RaceVars* v = NULL;
    for (unsigned i = 0; i < sizeof k_race_vars / sizeof k_race_vars[0]; ++i)
        if (psx_mod_read_word(k_race_vars[i].probe) == k_race_vars[i].word) { v = &k_race_vars[i]; break; }
    if (!v) { s_decided = 0; return SHUTTER_FULL; }
    uint16_t tick = psx_mod_read_half(v->tick);
    if (!psx_mod_read_half(v->inhibit)) { s_decided = 0; return SHUTTER_FULL; }
    if (!s_decided) { s_decided = 1; s_decided_tick = tick; }
    int left = RACE_EXIT_MIN_TICKS - (int)(uint16_t)(tick - s_decided_tick);
    if (left <= 0) return 0;
    if (left >= SHUTTER_CLOSE_TICKS) return SHUTTER_FULL;
    return (uint32_t)left * SHUTTER_FULL / SHUTTER_CLOSE_TICKS;
}

static void widescreen_vblank(void)
{
    ++s_vblanks;
    const uint32_t step = (SHUTTER_FULL + SHUTTER_VBLANKS - 1) / SHUTTER_VBLANKS;
    uint32_t next;
    if (race_running()) {
        uint32_t limit = race_shutter_limit();
        next = s_shutter + step >= limit ? limit : s_shutter + step;
        if (s_shutter > limit) next = limit;   /* closing follows the countdown */
    } else {
        s_decided = 0;
        next = s_shutter > step ? s_shutter - step : 0;
    }
    if (next != s_shutter) {
        s_shutter = next;
        psx_mod_set_widescreen_shutter(s_shutter);
    }
}

static void widescreen_activate(void)
{
    char value[16] = "16:9";
    psx_mod_current_option_value("aspect", value, sizeof value);
    psx_mod_set_fixed_display_aspect(16, 9);
    psx_mod_set_world_scene_predicate(race_world_scene);
    /* 4:3 screens at the wide frame's scale: a shut shutter and a real 4:3
     * present match on any window aspect (fullscreen 16:10 included). */
    psx_mod_set_widescreen_fixed_frame(1);
    s_shutter = 0;
    psx_mod_set_widescreen_shutter(0);
    if (strcmp(value, "fit") == 0)
        psx_mod_set_adaptive_display_aspect(0, 0);
}

static int widescreen_stats(const char* args, char* out, int cap)
{
    (void)args;
    return snprintf(out, (size_t)cap, "{\"widened\":%u,\"declined\":%u,\"margin\":%d,\"race_scene\":%d,\"shutter\":%u}",
                    s_widened, s_declined, (int)psx_mod_widescreen_x_margin(), race_world_scene(), s_shutter) > 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_widescreen_register)
{
    psx_mod_register_activation_plugin("mmv3.widescreen", widescreen_activate);
    psx_mod_register_vblank_plugin("mmv3.widescreen", widescreen_vblank);
    for (unsigned i = 0; i < sizeof k_sites / sizeof k_sites[0]; ++i)
        psx_mod_register_instruction_plugin("mmv3.widescreen", k_sites[i].site,
                                            k_sites[i].word, widen_root_window);
    psx_mod_register_command("mmv3_widescreen_stats", widescreen_stats);
}
