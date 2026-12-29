/* Micro Machines V3 (PAL, SLES-00016): ladder core (hidden package mmv3.ladder).
 *
 * Owns the two lookups of the single-player Challenge ladder that read the group row (G+0x2958) and
 * the race slot (G+0x2959): the race -> track function ("track") and the per-race AI speed function
 * ("speed"), one pair per language in the MICRO executable. The framework allows ONE override per
 * address (a duplicate between two enabled plugins aborts the plan), so every plugin that needs
 * these two functions goes through the filters of mmv3_ladder.h (hidden stages does).
 *
 * Random race order (option "order" = "random" of feature mmv3.cup/cup): a per-cup permutation of the
 * race slot inside the group, applied by presenting perm[race] as the race to the original function
 * (G+0x2959 is rewritten around the call, then restored), so every other table keeps working.
 * Challenge mode (G+0x70 == 0) only, offline only. Storage in guest RAM (savestate-safe):
 *
 *   0x8000D0C0 u8 valid     1 = perm is a drawn permutation
 *   0x8000D0C1 u8 row       group row it was drawn for
 *   0x8000D0C2 u8 size      group size n (<= 5)
 *   0x8000D0C3 u8 locked    1 = race 0 of this cup is being set up / played (draw done)
 *   0x8000D0C4 u8 perm[8]   perm[race] = race slot actually played (identity for race >= n)
 *   0x8000D0CC u32 seed     last seed (diagnostics)
 *   0x8000D0D0 u8 tracks[8] tracks drawn for the cup (option "tracks" = "all")
 *   0x8000D0D8 u8 all       1 = tracks[] is valid for this permutation
 *
 * Any Challenge track (option "tracks" = "all" of mmv3.cup/cup): the race-0 draw also picks the
 * cup's n tracks, all different, among the 29 tracks of the Challenge ladder (k_pool, track indices
 * read from the ladder table of MICRO, the same in every language); the track lookup returns them
 * (before any track filter, so a secret group draws from the same pool). The AI speed stays the
 * group's (the original lookup for the race slot played), so a group keeps its difficulty.
 *
 * Draw rule, by the caller's return address: the race setup reads the track many times per race
 * start; its first read for race 0 draws a new permutation and sets locked, a setup read for a later
 * race clears locked, so the next race 0 is a new cup. The next-race screen (never shown before
 * race 0) and any other caller only read the permutation.
 *
 * Every wrapper first checks the function's first four words and a fifth word further in, so it
 * declines whenever another executable or language is resident.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"
#include "func_override.h"
#include "mmv3_ladder.h"
#include "mod_plugins.h"
#include "psx_netplay.h"

enum { F_TRACK, F_SPEED, N_FN };
static const char* const k_fn_names[N_FN] = {"track", "speed"};

typedef struct {
    uint32_t addr;
    uint32_t guard[4];      /* the function's first four words */
    uint32_t check_off;     /* a fifth word further in */
    uint32_t check_word;
} Fn;

typedef struct {
    const char* lang;
    uint32_t gptr;          /* address of the pointer to G (MICRO executable) */
    uint32_t size_fn;       /* group size function (guest call) */
    uint32_t ra_preview;    /* return address of the next-race screen's call of the track lookup */
    uint32_t ra_setup;      /* return address of the race setup's call */
    Fn fn[N_FN];
} Site;

static const Site k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {"ENG", 0x800BAFD4u, 0x80018C94u, 0x80061554u, 0x80072338u, {
        [F_TRACK] = {0x80018D5Cu, {0x3C03800Cu, 0x8C63AFD4u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022D48u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C0076D1u},
    }},
    {"FRA", 0x800BB208u, 0x80018CC8u, 0x800612D8u, 0x800720ACu, {
        [F_TRACK] = {0x80018D90u, {0x3C03800Cu, 0x8C63B208u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022D60u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C0076D8u},
    }},
    {"GER", 0x800BB154u, 0x80018C50u, 0x8006122Cu, 0x80072000u, {
        [F_TRACK] = {0x80018D18u, {0x3C03800Cu, 0x8C63B154u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022CB8u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C0076AEu},
    }},
    {"ITA", 0x800BB39Cu, 0x80018DC8u, 0x80061474u, 0x80072248u, {
        [F_TRACK] = {0x80018E90u, {0x3C03800Cu, 0x8C63B39Cu, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022E58u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C007716u},
    }},
    {"SPA", 0x800BA4F0u, 0x80018A3Cu, 0x800607D4u, 0x80071410u, {
        [F_TRACK] = {0x80018B04u, {0x3C03800Cu, 0x8C63A4F0u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022A68u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C00761Au},
    }},
#else
    {"ENG", 0x800BA404u, 0x80018848u, 0x800605DCu, 0x80071218u, {
        [F_TRACK] = {0x80018910u, {0x3C03800Cu, 0x8C63A404u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x800228B8u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C007594u},
    }},
    {"FRA", 0x800BA4C8u, 0x80018908u, 0x80060674u, 0x800712B0u, {
        [F_TRACK] = {0x800189D0u, {0x3C03800Cu, 0x8C63A4C8u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022968u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C0075C0u},
    }},
    {"GER", 0x800BA458u, 0x800188B4u, 0x80060620u, 0x8007125Cu, {
        [F_TRACK] = {0x8001897Cu, {0x3C03800Cu, 0x8C63A458u, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022910u, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C0075AAu},
    }},
    {"ITA", 0x800BA73Cu, 0x80018A38u, 0x8006086Cu, 0x800714A8u, {
        [F_TRACK] = {0x80018B00u, {0x3C03800Cu, 0x8C63A73Cu, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022ABCu, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C007615u},
    }},
    {"SPA", 0x800BA64Cu, 0x80018A40u, 0x800607F4u, 0x80071430u, {
        [F_TRACK] = {0x80018B08u, {0x3C03800Cu, 0x8C63A64Cu, 0x27BDFFE8u, 0xAFBF0014u}, 0x14u, 0x90642958u},
        [F_SPEED] = {0x80022AACu, {0x27BDFFD0u, 0xAFBF0028u, 0xAFB30024u, 0xAFB20020u}, 0x1Cu, 0x0C007611u},
    }},
#endif
};
#define N_SITES (int)(sizeof k_sites / sizeof k_sites[0])

#define G_MODE   0x70u
#define G_ROW    0x2958u
#define G_RACE   0x2959u

#define PERM_BASE   0x8000D0C0u
#define P_VALID     0x00u
#define P_ROW       0x01u
#define P_SIZE      0x02u
#define P_LOCKED    0x03u
#define P_PERM      0x04u
#define P_SEED      0x0Cu
#define P_TRACKS    0x10u
#define P_ALL       0x18u
#define MAX_N       5

/* The 29 tracks of the Challenge ladder, BEGINNERS to ROCK HARD (MICRO.ENG ladder codes 0x8009CD04
 * mapped through the track code table 0x8009CD80). */
static const uint8_t k_pool[] = {2, 37, 0, 5, 36, 24, 19, 18, 21, 12, 8, 16, 17, 25, 22,
                                 34, 26, 38, 7, 27, 9, 29, 28, 10, 23, 31, 1, 4, 20};
#define N_POOL (uint32_t)(sizeof k_pool)

static MMV3LadderTrackFilter s_track_filter;
static MMV3LadderSpeedFilter s_speed_filter;
static MMV3LadderForeign s_foreign;

static int s_random;                /* option "order" == "random" and the cup feature is active */
static int s_all;                   /* option "tracks" == "all" and the cup feature is active */
static uint32_t s_frames;           /* host vblank counter, only feeds the draw */
static uint32_t s_seed_state = 0x9E3779B9u;
static uint64_t s_calls[N_SITES][N_FN];
static uint64_t s_ra_preview, s_ra_setup, s_ra_other, s_draws, s_perm_hits;
static uint32_t s_last_g;

void mmv3_ladder_set_hooks(MMV3LadderTrackFilter track, MMV3LadderSpeedFilter speed, MMV3LadderForeign foreign)
{
    s_track_filter = track;
    s_speed_filter = speed;
    s_foreign = foreign;
}

static uint32_t g_of(int site) { return psx_mod_read_word(k_sites[site].gptr); }

static int g_ok(uint32_t g) { return (g & 0xFFE00000u) == 0x80000000u; }

static uint8_t pget(uint32_t off) { return psx_mod_read_byte(PERM_BASE + off); }
static void pset(uint32_t off, uint8_t v) { psx_mod_write_byte(PERM_BASE + off, v); }

static int resident(const Fn* f)
{
    for (int w = 0; w < 4; ++w)
        if (psx_mod_read_word(f->addr + 4u * (uint32_t)w) != f->guard[w]) return 0;
    return psx_mod_read_word(f->addr + f->check_off) == f->check_word;
}

/* Challenge mode, offline, random order or any-track pool selected. */
static int order_on(uint32_t g)
{
    return (s_random || s_all) && g_ok(g) && !psx_netplay_active() && psx_mod_read_byte(g + G_MODE) == 0u;
}

static uint32_t xorshift(void)
{
    uint32_t x = s_seed_state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_seed_state = x ? x : 0x9E3779B9u;
    return s_seed_state;
}

static uint32_t group_size(int site, struct CPUState* cpu, uint32_t row)
{
    uint32_t save[8];
    memcpy(save, &cpu->gpr[0], sizeof save);
    cpu->gpr[4] = row;
    func_override_guest_call(cpu, k_sites[site].size_fn, cpu->gpr[31]);
    uint32_t n = cpu->gpr[2];
    memcpy(&cpu->gpr[0], save, sizeof save);
    return n;
}

/* Fisher-Yates over 0..n-1 (xorshift32), identity above. */
static void draw(int site, struct CPUState* cpu, uint32_t row)
{
    uint32_t n = group_size(site, cpu, row);
    if (n > MAX_N) n = 0;           /* implausible size: identity */
    s_seed_state ^= s_frames * 2654435761u + 0x7F4A7C15u;
    uint32_t seed = xorshift();
    uint8_t p[8];
    for (uint32_t i = 0; i < 8; ++i) p[i] = (uint8_t)i;
    for (uint32_t i = n; i > 1; --i) {
        uint32_t j = xorshift() % i;
        uint8_t t = p[i - 1];
        p[i - 1] = p[j];
        p[j] = t;
    }
    for (uint32_t i = 0; i < 8; ++i) pset(P_PERM + i, p[i]);
    /* Any-track pool: n distinct tracks (partial Fisher-Yates over the pool). */
    uint8_t pool[N_POOL];
    memcpy(pool, k_pool, sizeof pool);
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t j = i + xorshift() % (N_POOL - i);
        uint8_t t = pool[i];
        pool[i] = pool[j];
        pool[j] = t;
        pset(P_TRACKS + i, pool[i]);
    }
    pset(P_ALL, s_all && n ? 1u : 0u);
    pset(P_ROW, (uint8_t)row);
    pset(P_SIZE, (uint8_t)n);
    pset(P_LOCKED, 0);
    pset(P_VALID, 1);
    psx_mod_write_word(PERM_BASE + P_SEED, seed);
    s_draws++;
}

/* The race slot to present for (row, race), without drawing. */
static int perm_lookup(uint32_t row, int race)
{
    if (race < 0 || race >= 8) return race;
    if (!pget(P_VALID) || pget(P_ROW) != row || race >= pget(P_SIZE)) return race;
    uint32_t p = pget(P_PERM + (uint32_t)race);
    if (p >= pget(P_SIZE)) return race;
    s_perm_hits++;
    return (int)p;
}

static int track_body(int site, struct CPUState* cpu)
{
    uint32_t g = g_of(site);
    s_calls[site][F_TRACK]++;
    s_last_g = g;
    if (!g_ok(g)) return 0;
    uint32_t row = psx_mod_read_byte(g + G_ROW);
    int race = (int)psx_mod_read_byte(g + G_RACE);
    int race2 = race;
    if (order_on(g)) {
        uint32_t ra = cpu->gpr[31];
        if (ra == k_sites[site].ra_preview) {
            s_ra_preview++;                       /* never shown for race 0: no draw here */
        } else if (ra == k_sites[site].ra_setup) {
            /* The setup reads the track many times per race start. The first read for race 0 of a
             * cup draws the order and locks it; a later race unlocks, so the next race 0 is a new
             * cup (with the cup on, a lost race never replays: only a new cup restarts race 0). */
            s_ra_setup++;
            if (race == 0) {
                if (!pget(P_VALID) || pget(P_ROW) != row || !pget(P_LOCKED)) draw(site, cpu, row);
                pset(P_LOCKED, 1);
            } else if (pget(P_LOCKED)) {
                pset(P_LOCKED, 0);
            }
        } else {
            s_ra_other++;
        }
        if (s_random) race2 = perm_lookup(row, race);
    }
    uint32_t track;
    if (s_all && order_on(g) && pget(P_VALID) && pget(P_ALL) && pget(P_ROW) == row && race >= 0 &&
        race < pget(P_SIZE)) {
        cpu->gpr[2] = pget(P_TRACKS + (uint32_t)race);
        return 1;
    }
    if (s_track_filter && s_track_filter(g, (int)row, race2, &track)) {
        cpu->gpr[2] = track;
        return 1;
    }
    if (race2 == race) return 0;
    psx_mod_write_byte(g + G_RACE, (uint8_t)race2);
    func_override_call_original(cpu);
    psx_mod_write_byte(g + G_RACE, (uint8_t)race);
    return 1;
}

static int speed_body(int site, struct CPUState* cpu)
{
    uint32_t g = g_of(site);
    s_calls[site][F_SPEED]++;
    s_last_g = g;
    if (!g_ok(g)) return 0;
    uint32_t row = psx_mod_read_byte(g + G_ROW), race = psx_mod_read_byte(g + G_RACE);
    uint32_t row_o = row, race_o = race;
    if (order_on(g) && s_random) race_o = (uint32_t)perm_lookup(row, (int)race);
    if (s_speed_filter) s_speed_filter(g, (int)row, (int)race_o, &row_o, &race_o);
    if (row_o == row && race_o == race) return 0;
    psx_mod_write_byte(g + G_ROW, (uint8_t)row_o);
    psx_mod_write_byte(g + G_RACE, (uint8_t)race_o);
    func_override_call_original(cpu);
    psx_mod_write_byte(g + G_ROW, (uint8_t)row);
    psx_mod_write_byte(g + G_RACE, (uint8_t)race);
    return 1;
}

/* One override per address, as in the stages plugin: each override runs the function resident there,
 * else forwards to the foreign handler (another plugin's function sharing the address). */
#define MAX_ADDR (N_SITES * N_FN)
typedef struct { uint32_t addr; int n; uint8_t site[N_SITES], fn[N_SITES]; } Addr;
static Addr s_addr[MAX_ADDR];
static int s_n_addr;

int mmv3_ladder_owns(uint32_t addr)
{
    for (int s = 0; s < N_SITES; ++s)
        for (int f = 0; f < N_FN; ++f)
            if (k_sites[s].fn[f].addr == addr) return 1;
    return 0;
}

static int dispatch(int u, struct CPUState* cpu)
{
    const Addr* a = &s_addr[u];
    for (int i = 0; i < a->n; ++i)
        if (resident(&k_sites[a->site[i]].fn[a->fn[i]]))
            return a->fn[i] == F_TRACK ? track_body(a->site[i], cpu) : speed_body(a->site[i], cpu);
    return s_foreign ? s_foreign(a->addr, cpu) : 0;
}

#define T1(u) static int t_##u(struct CPUState* c) { return dispatch(u, c); }
#define T10(d) T1(d##0) T1(d##1) T1(d##2) T1(d##3) T1(d##4) T1(d##5) T1(d##6) T1(d##7) T1(d##8) T1(d##9)
#define R10(d) t_##d##0, t_##d##1, t_##d##2, t_##d##3, t_##d##4, t_##d##5, t_##d##6, t_##d##7, t_##d##8, t_##d##9
T10()
static const PSXModFunctionOverrideFn k_tramp[] = {R10()};
_Static_assert(sizeof k_tramp / sizeof k_tramp[0] >= MAX_ADDR, "one trampoline per address");

/* Re-read the options: the cup package's "order" and "tracks" choices, only while the cup runs. */
static void refresh_order(void)
{
    char v[16] = "", t[16] = "";
    int cup = psx_mod_feature_active("mmv3.cup", "cup");
    int on = cup && psx_mod_option_value("mmv3.cup", "cup", "order", v, sizeof v) && strcmp(v, "random") == 0;
    int all = cup && psx_mod_option_value("mmv3.cup", "cup", "tracks", t, sizeof t) && strcmp(t, "all") == 0;
    if ((s_random && !on) || (s_all != all)) pset(P_VALID, 0);   /* the new choice applies at once */
    s_random = on;
    s_all = all;
}

static void ladder_vblank(void)
{
    ++s_frames;
    if ((s_frames & 15u) == 0u) refresh_order();
}

static void ladder_activate(void)
{
    memset(s_calls, 0, sizeof s_calls);
    s_ra_preview = s_ra_setup = s_ra_other = s_draws = s_perm_hits = 0;
    s_random = 0;
    s_all = 0;
    refresh_order();
}

static int ladder_stats(const char* args, char* reply, int cap)
{
    (void)args;
    int len = snprintf(reply, (size_t)cap,
                       "random=%d all=%d tracks=%u,%u,%u,%u,%u valid=%u row=%u size=%u locked=%u perm=%u%u%u%u%u%u%u%u seed=%08X draws=%llu hits=%llu "
                       "ra_preview=%llu ra_setup=%llu ra_other=%llu",
                       s_random, s_all, pget(P_TRACKS), pget(P_TRACKS + 1), pget(P_TRACKS + 2),
                       pget(P_TRACKS + 3), pget(P_TRACKS + 4), pget(P_VALID), pget(P_ROW), pget(P_SIZE), pget(P_LOCKED), pget(P_PERM),
                       pget(P_PERM + 1), pget(P_PERM + 2), pget(P_PERM + 3), pget(P_PERM + 4), pget(P_PERM + 5),
                       pget(P_PERM + 6), pget(P_PERM + 7), psx_mod_read_word(PERM_BASE + P_SEED),
                       (unsigned long long)s_draws, (unsigned long long)s_perm_hits,
                       (unsigned long long)s_ra_preview, (unsigned long long)s_ra_setup,
                       (unsigned long long)s_ra_other);
    if (g_ok(s_last_g))
        len += snprintf(reply + len, (size_t)(cap - len), " mode=%u g_row=%u g_race=%u",
                        psx_mod_read_byte(s_last_g + G_MODE), psx_mod_read_byte(s_last_g + G_ROW),
                        psx_mod_read_byte(s_last_g + G_RACE));
    for (int s = 0; s < N_SITES && len < cap - 40; ++s) {
        len += snprintf(reply + len, (size_t)(cap - len), "\n%s", k_sites[s].lang);
        for (int f = 0; f < N_FN && len < cap - 24; ++f)
            len += snprintf(reply + len, (size_t)(cap - len), " %s@%08X=%llu", k_fn_names[f],
                            k_sites[s].fn[f].addr, (unsigned long long)s_calls[s][f]);
    }
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_ladder_register)
{
    char id[64];
    psx_mod_register_activation_plugin("mmv3.ladder", ladder_activate);
    psx_mod_register_vblank_plugin("mmv3.ladder", ladder_vblank);
    for (int s = 0; s < N_SITES; ++s)
        for (int f = 0; f < N_FN; ++f) {
            uint32_t addr = k_sites[s].fn[f].addr;
            int u = 0;
            while (u < s_n_addr && s_addr[u].addr != addr) ++u;
            if (u == s_n_addr) s_addr[s_n_addr++].addr = addr;
            Addr* a = &s_addr[u];
            a->site[a->n] = (uint8_t)s;
            a->fn[a->n] = (uint8_t)f;
            a->n++;
        }
    for (int u = 0; u < s_n_addr; ++u) {
        const Addr* a = &s_addr[u];
        snprintf(id, sizeof id, "mmv3.ladder:%s.%s%s", k_fn_names[a->fn[0]], k_sites[a->site[0]].lang,
                 a->n > 1 ? "+" : "");
        psx_mod_register_function_override(id, a->addr, k_tramp[u], NULL, 0, FO_CREDIT_SELF);
    }
    psx_mod_register_command("mmv3_ladder_stats", ladder_stats);
}
