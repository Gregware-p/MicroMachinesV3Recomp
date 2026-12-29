/* Micro Machines V3 (PAL, SLES-00016): more cars in single-player Challenge (package
 * mods/preloaded/packages/mmv3.challenge, feature "cars", off by default).
 *
 * The race engine (MICRO.xxx) sets the number of vehicles of a race in one small function,
 * RaceSetVehicleCount (MICRO.ENG 0x80077ED0): in single-player Challenge it stores the literal 5
 * (the player and four computer opponents); Head-to-Head gets 2, multiplayer the number of
 * players (up to 8, so the engine's per-vehicle arrays already hold 8). This plugin wraps that
 * function: the original runs, then in single-player Challenge the count it stored is replaced
 * by the chosen one (5 to 8). Nothing else changes.
 *
 * Per language build (the five MICRO executables hold the code at different addresses):
 * the function, the 16-bit flag it tests first, the game state pointer G (G+0x71 = category,
 * 0 = single player; G+0x70 = mode, 0 = Challenge) and the vehicle count word. Each override is
 * guarded by the function's first four words; the wrap also checks that the `ori v0,zero,5`
 * of the Challenge branch is where it should be before changing anything.
 *
 * TCP: {"cmd":"mod_cmd","name":"mmv3_challenge_stats"} reports the chosen count and how many
 * race setups were changed. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"

typedef struct {
    const char* lang;
    uint32_t fn;          /* RaceSetVehicleCount */
    uint32_t flag;        /* u16 tested first: non-zero -> one vehicle */
    uint32_t g_ptr;       /* word holding the game state pointer G */
    uint32_t count;       /* word the vehicle count is stored to */
    uint32_t guard[4];
    uint32_t norm;        /* SlotNormalize */
    uint32_t norm_guard[4];
} ChallengeSite;

#define ORI_V0_5 0x34020005u          /* ori v0,zero,5 at fn + 0x88 in every build */
#define ORI_OFFSET 0x88u

static const ChallengeSite k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {"ENG", 0x80078F98u, 0x800BB5D4u, 0x800BAFD4u, 0x800BB5DCu, {0x3C02800Cu, 0x9442B5D4u, 0x00000000u, 0x14400037u},
     0x8001DBD0u, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"FRA", 0x80078CD4u, 0x800BB804u, 0x800BB208u, 0x800BB80Cu, {0x3C02800Cu, 0x9442B804u, 0x00000000u, 0x14400037u},
     0x8001DBECu, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"GER", 0x80078C28u, 0x800BB74Cu, 0x800BB154u, 0x800BB754u, {0x3C02800Cu, 0x9442B74Cu, 0x00000000u, 0x14400037u},
     0x8001DB44u, {0x8F860098u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"ITA", 0x80078E70u, 0x800BB994u, 0x800BB39Cu, 0x800BB99Cu, {0x3C02800Cu, 0x9442B994u, 0x00000000u, 0x14400037u},
     0x8001DCE4u, {0x8F860098u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"SPA", 0x80077FC4u, 0x800BAAECu, 0x800BA4F0u, 0x800BAAF4u, {0x3C02800Cu, 0x9442AAECu, 0x00000000u, 0x14400037u},
     0x8001D8F4u, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
#else
    {"ENG", 0x80077ED0u, 0x800BAA08u, 0x800BA404u, 0x800BAA10u, {0x3C02800Cu, 0x9442AA08u, 0x00000000u, 0x14400037u},
     0x8001D6DCu, {0x8F8600A8u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"FRA", 0x80077F94u, 0x800BAAD4u, 0x800BA4C8u, 0x800BAADCu, {0x3C02800Cu, 0x9442AAD4u, 0x00000000u, 0x14400037u},
     0x8001D78Cu, {0x8F8600A8u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"GER", 0x80077F2Cu, 0x800BAA58u, 0x800BA458u, 0x800BAA60u, {0x3C02800Cu, 0x9442AA58u, 0x00000000u, 0x14400037u},
     0x8001D734u, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"ITA", 0x80078210u, 0x800BAD3Cu, 0x800BA73Cu, 0x800BAD44u, {0x3C02800Cu, 0x9442AD3Cu, 0x00000000u, 0x14400037u},
     0x8001D8E0u, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
    {"SPA", 0x80078120u, 0x800BAC48u, 0x800BA64Cu, 0x800BAC50u, {0x3C02800Cu, 0x9442AC48u, 0x00000000u, 0x14400037u},
     0x8001D8D0u, {0x8F8600A0u, 0x27BDFFB8u, 0xAFBF0040u, 0xAFB1003Cu}},
#endif
};
#define N_SITES (sizeof k_sites / sizeof k_sites[0])

static uint32_t s_cars = 8;           /* chosen at activation (option "cars") */
static uint64_t s_changed, s_calls;   /* statistics only */
static uint64_t s_distinct;            /* race setups whose opponents were made distinct */
#define SLOTS_OFF 0x2990u
#define NORM_COUNT_LOAD_OFF 0x60u           /* lw v0,<count>(v0) in SlotNormalize */

static int wrap_site(unsigned i, struct CPUState* cpu)
{
    const ChallengeSite* s = &k_sites[i];
    uint32_t g;
    func_override_call_original(cpu);
    s_calls++;
    if (psx_mod_read_word(s->fn + ORI_OFFSET) != ORI_V0_5)
        return 1;                                     /* not the expected build: leave it */
    if (psx_mod_read_half(s->flag) != 0)
        return 1;
    g = psx_mod_read_word(s->g_ptr);
    if (psx_mod_read_byte(g + 0x71u) != 0 || psx_mod_read_byte(g + 0x70u) != 0)
        return 1;                                     /* not single-player Challenge */
    if (psx_mod_read_word(s->count) == 5u && s_cars != 5u) {
        psx_mod_write_word(s->count, s_cars);
        s_changed++;
    }
    return 1;
}

static int wrap_norm(unsigned i, struct CPUState* cpu)
{
    const ChallengeSite* s = &k_sites[i];
    uint32_t g, count, humans, k;
    func_override_call_original(cpu);
    if (psx_mod_read_word(s->norm + NORM_COUNT_LOAD_OFF) != (0x8C420000u | (s->count & 0xFFFFu)))
        return 1;                                     /* not the expected build: leave it */
    g = psx_mod_read_word(s->g_ptr);
    count = psx_mod_read_word(s->count);
    if (psx_mod_read_byte(g + 0x71u) != 0 || psx_mod_read_byte(g + 0x70u) != 0 || count <= 5u || count > 8u)
        return 1;                                     /* only a Challenge we enlarged */
    humans = psx_mod_read_byte(g + 0x6Eu);
    for (k = 1; k < count; ++k) {
        uint32_t slot = g + SLOTS_OFF + 16u * k;
        if (psx_mod_read_byte(slot + 1u) >= humans)
            psx_mod_write_byte(slot + 2u, psx_mod_read_byte(slot + 3u));
    }
    s_distinct++;
    return 1;
}

static int on_eng(struct CPUState* cpu) { return wrap_norm(0, cpu); }
static int on_fra(struct CPUState* cpu) { return wrap_norm(1, cpu); }
static int on_ger(struct CPUState* cpu) { return wrap_norm(2, cpu); }
static int on_ita(struct CPUState* cpu) { return wrap_norm(3, cpu); }
static int on_spa(struct CPUState* cpu) { return wrap_norm(4, cpu); }
static PSXModFunctionOverrideFn const k_norm_fns[] = {on_eng, on_fra, on_ger, on_ita, on_spa};

static int ov_eng(struct CPUState* cpu) { return wrap_site(0, cpu); }
static int ov_fra(struct CPUState* cpu) { return wrap_site(1, cpu); }
static int ov_ger(struct CPUState* cpu) { return wrap_site(2, cpu); }
static int ov_ita(struct CPUState* cpu) { return wrap_site(3, cpu); }
static int ov_spa(struct CPUState* cpu) { return wrap_site(4, cpu); }
static PSXModFunctionOverrideFn const k_fns[N_SITES] = {ov_eng, ov_fra, ov_ger, ov_ita, ov_spa};

static void challenge_activate(void)
{
    char value[8] = "8";
    long n;
    psx_mod_current_option_value("cars", value, sizeof value);
    n = strtol(value, NULL, 10);
    s_cars = (n >= 5 && n <= 8) ? (uint32_t)n : 8u;
    s_changed = s_calls = s_distinct = 0;
}

static int challenge_stats(const char* args, char* reply, int cap)
{
    (void)args;
    snprintf(reply, (size_t)cap, "cars=%u setups=%llu changed=%llu distinct=%llu", (unsigned)s_cars,
             (unsigned long long)s_calls, (unsigned long long)s_changed, (unsigned long long)s_distinct);
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_challenge_register)
{
    char id[64];
    psx_mod_register_activation_plugin("mmv3.challenge", challenge_activate);
    for (unsigned i = 0; i < N_SITES; ++i) {
        snprintf(id, sizeof id, "mmv3.challenge:cars.%s", k_sites[i].lang);
        psx_mod_register_function_override(id, k_sites[i].fn, k_fns[i], k_sites[i].guard, 4, FO_CREDIT_SELF);
        snprintf(id, sizeof id, "mmv3.challenge:opponents.%s", k_sites[i].lang);
        psx_mod_register_function_override(id, k_sites[i].norm, k_norm_fns[i], k_sites[i].norm_guard, 4, FO_CREDIT_SELF);
    }
    psx_mod_register_command("mmv3_challenge_stats", challenge_stats);
}
