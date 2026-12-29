/* Micro Machines V3 (PAL, SLES-00016): hidden stages (package mmv3.stages).
 *
 * The single-player Challenge ladder visits 29 of the game's 43 tracks (6 groups: BEGINNERS 4 races, then
 * TRICKY, DIFFICULT, ADVANCED, MASTERS, ROCK HARD 5 each). The other 14 only appear in the multiplayer
 * tournaments. Once ROCK HARD is won, this plugin shows three extra groups, SECRET 1 (4 tracks),
 * SECRET 2 (5) and SECRET 3 (4), with 13 of them (see k_secret_track), in the CHALLENGE group list. Select on the group list switches
 * between the secret page and the original page.
 *
 * The group list can only lay out 6 rows, so the secret page reuses rows 0..2 (BEGINNERS, TRICKY,
 * DIFFICULT, all won by then) and keeps rows 3..5 (ADVANCED, MASTERS, ROCK HARD). Both executables carry
 * their own copy of the ladder library (FRONTEND for the group list, MICRO for the races); the plugin
 * wraps both copies: group size, group name, read / write / reset of a race result. The race -> track and
 * the AI speed lookups belong to the ladder core (mmv3_ladder.c, required package mmv3.ladder): this plugin
 * registers filters with it (track_filter, speed_filter) and a foreign handler for the two addresses
 * the ladder shares with stages functions of another language.
 * The game keeps the group ROW in G+0x2958 everywhere, so a secret group is "row 0..2 while the page
 * is secret". Per-race AI speeds are read straight from a table by row; the plugin makes a secret
 * race read the ROCK HARD row.
 *
 * Results: each of the 29 result bytes (profile + 0x375 + cum) holds 2-bit fields for Challenge
 * (bits 0-1), TT challenge (2-3) and head-to-head (4-5); bits 6-7 are never used by the game and start
 * at 0. The 13 secret results live in bits 6-7 of bytes 0..12, stored as 3 - value so that 0 (any
 * existing save) reads as "not raced" (3). The memory-card save format does not change.
 *
 * Mode: CHALLENGE (G+0x70 == 0) only. Not in netplay.
 *
 * Every wrapper first checks the function's first four words and a fifth word further in, so it declines
 * whenever the other executable (or another language) is resident. Addresses for the five
 * builds were found by matching the ENG functions with absolute operands masked (gen_sites.py).
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"
#include "func_override.h"
#include "mmv3_ladder.h"
#include "mod_plugins.h"
#include "psx_netplay.h"

enum { F_SIZE, F_NAME, F_READ, F_WRITE, F_RESET, N_FN };
static const char* const k_fn_names[N_FN] = {"size", "name", "read", "write", "reset"};

typedef struct {
    uint32_t addr;
    uint32_t guard[4];      /* the function's first four words */
    uint32_t check_off;     /* a fifth word further in (a jal or a G field load) */
    uint32_t check_word;
} Fn;

typedef struct {
    const char* lang;
    const char* exe;        /* "FE" or "M" */
    uint32_t gptr;          /* address of the pointer to G */
    Fn fn[N_FN];            /* addr 0 = not wrapped in this executable */
} Site;

static const Site k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {"ENG", "FE", 0x801AE428u, {
        [F_SIZE] = {0x8015609Cu, {0x3C02801Bu, 0x8C42E428u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80156250u, {0x3C02801Bu, 0x8C42E428u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C05583Au},
        [F_READ] = {0x801562A0u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C05583Au},
        [F_WRITE] = {0x8015635Cu, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C05583Au},
    }},
    {"ENG", "M", 0x800BAFD4u, {
        [F_SIZE] = {0x80018C94u, {0x3C02800Cu, 0x8C42AFD4u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018E48u, {0x3C02800Cu, 0x8C42AFD4u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006338u},
        [F_READ] = {0x80018E98u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006338u},
        [F_WRITE] = {0x80018F54u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006338u},
        [F_RESET] = {0x800192B8u, {0x3C04800Cu, 0x8C84AFD4u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"FRA", "FE", 0x801AE5E8u, {
        [F_SIZE] = {0x80156308u, {0x3C02801Bu, 0x8C42E5E8u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x801564BCu, {0x3C02801Bu, 0x8C42E5E8u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C0558D5u},
        [F_READ] = {0x8015650Cu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C0558D5u},
        [F_WRITE] = {0x801565C8u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C0558D5u},
    }},
    {"FRA", "M", 0x800BB208u, {
        [F_SIZE] = {0x80018CC8u, {0x3C02800Cu, 0x8C42B208u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018E7Cu, {0x3C02800Cu, 0x8C42B208u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006345u},
        [F_READ] = {0x80018ECCu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006345u},
        [F_WRITE] = {0x80018F88u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006345u},
        [F_RESET] = {0x800192ECu, {0x3C04800Cu, 0x8C84B208u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"GER", "FE", 0x801AE354u, {
        [F_SIZE] = {0x801560C4u, {0x3C02801Bu, 0x8C42E354u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80156278u, {0x3C02801Bu, 0x8C42E354u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C055844u},
        [F_READ] = {0x801562C8u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C055844u},
        [F_WRITE] = {0x80156384u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C055844u},
    }},
    {"GER", "M", 0x800BB154u, {
        [F_SIZE] = {0x80018C50u, {0x3C02800Cu, 0x8C42B154u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018E04u, {0x3C02800Cu, 0x8C42B154u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006327u},
        [F_READ] = {0x80018E54u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006327u},
        [F_WRITE] = {0x80018F10u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006327u},
        [F_RESET] = {0x80019274u, {0x3C04800Cu, 0x8C84B154u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"ITA", "FE", 0x801A186Cu, {
        [F_SIZE] = {0x801495BCu, {0x3C02801Au, 0x8C42186Cu, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80149770u, {0x3C02801Au, 0x8C42186Cu, 0x00000000u, 0x90430070u}, 0x64u, 0x0C052582u},
        [F_READ] = {0x801497C0u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C052582u},
        [F_WRITE] = {0x8014987Cu, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C052582u},
    }},
    {"ITA", "M", 0x800BB39Cu, {
        [F_SIZE] = {0x80018DC8u, {0x3C02800Cu, 0x8C42B39Cu, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018F7Cu, {0x3C02800Cu, 0x8C42B39Cu, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006385u},
        [F_READ] = {0x80018FCCu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006385u},
        [F_WRITE] = {0x80019088u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006385u},
        [F_RESET] = {0x800193ECu, {0x3C04800Cu, 0x8C84B39Cu, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"SPA", "FE", 0x801A3EF8u, {
        [F_SIZE] = {0x8014BC68u, {0x3C02801Au, 0x8C423EF8u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x8014BE1Cu, {0x3C02801Au, 0x8C423EF8u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C052F2Du},
        [F_READ] = {0x8014BE6Cu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C052F2Du},
        [F_WRITE] = {0x8014BF28u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C052F2Du},
    }},
    {"SPA", "M", 0x800BA4F0u, {
        [F_SIZE] = {0x80018A3Cu, {0x3C02800Cu, 0x8C42A4F0u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018BECu, {0x3C02800Cu, 0x8C42A4F0u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C0062A2u},
        [F_READ] = {0x80018C3Cu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C0062A2u},
        [F_WRITE] = {0x80018CF4u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C0062A2u},
        [F_RESET] = {0x80019058u, {0x3C04800Cu, 0x8C84A4F0u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
#else
    {"ENG", "FE", 0x801AE8B0u, {
        [F_SIZE] = {0x80156098u, {0x3C02801Bu, 0x8C42E8B0u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80156248u, {0x3C02801Bu, 0x8C42E8B0u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C055839u},
        [F_READ] = {0x80156298u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C055839u},
        [F_WRITE] = {0x80156350u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C055839u},
    }},
    {"ENG", "M", 0x800BA404u, {
        [F_SIZE] = {0x80018848u, {0x3C02800Cu, 0x8C42A404u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x800189F8u, {0x3C02800Cu, 0x8C42A404u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006225u},
        [F_READ] = {0x80018A48u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006225u},
        [F_WRITE] = {0x80018B00u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006225u},
        [F_RESET] = {0x80018E64u, {0x3C04800Cu, 0x8C84A404u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"FRA", "FE", 0x801AEA88u, {
        [F_SIZE] = {0x80156270u, {0x3C02801Bu, 0x8C42EA88u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80156420u, {0x3C02801Bu, 0x8C42EA88u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C0558AFu},
        [F_READ] = {0x80156470u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C0558AFu},
        [F_WRITE] = {0x80156528u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C0558AFu},
    }},
    {"FRA", "M", 0x800BA4C8u, {
        [F_SIZE] = {0x80018908u, {0x3C02800Cu, 0x8C42A4C8u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018AB8u, {0x3C02800Cu, 0x8C42A4C8u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006255u},
        [F_READ] = {0x80018B08u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006255u},
        [F_WRITE] = {0x80018BC0u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006255u},
        [F_RESET] = {0x80018F24u, {0x3C04800Cu, 0x8C84A4C8u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"GER", "FE", 0x801AE858u, {
        [F_SIZE] = {0x8015606Cu, {0x3C02801Bu, 0x8C42E858u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x8015621Cu, {0x3C02801Bu, 0x8C42E858u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C05582Eu},
        [F_READ] = {0x8015626Cu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C05582Eu},
        [F_WRITE] = {0x80156324u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C05582Eu},
    }},
    {"GER", "M", 0x800BA458u, {
        [F_SIZE] = {0x800188B4u, {0x3C02800Cu, 0x8C42A458u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018A64u, {0x3C02800Cu, 0x8C42A458u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C006240u},
        [F_READ] = {0x80018AB4u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C006240u},
        [F_WRITE] = {0x80018B6Cu, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C006240u},
        [F_RESET] = {0x80018ED0u, {0x3C04800Cu, 0x8C84A458u, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"ITA", "FE", 0x801AE9C0u, {
        [F_SIZE] = {0x801561ACu, {0x3C02801Bu, 0x8C42E9C0u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x8015635Cu, {0x3C02801Bu, 0x8C42E9C0u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C05587Eu},
        [F_READ] = {0x801563ACu, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C05587Eu},
        [F_WRITE] = {0x80156464u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C05587Eu},
    }},
    {"ITA", "M", 0x800BA73Cu, {
        [F_SIZE] = {0x80018A38u, {0x3C02800Cu, 0x8C42A73Cu, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018BE8u, {0x3C02800Cu, 0x8C42A73Cu, 0x00000000u, 0x90430070u}, 0x64u, 0x0C0062A1u},
        [F_READ] = {0x80018C38u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C0062A1u},
        [F_WRITE] = {0x80018CF0u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C0062A1u},
        [F_RESET] = {0x80019054u, {0x3C04800Cu, 0x8C84A73Cu, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
    {"SPA", "FE", 0x801AE9C4u, {
        [F_SIZE] = {0x801561D0u, {0x3C02801Bu, 0x8C42E9C4u, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80156380u, {0x3C02801Bu, 0x8C42E9C4u, 0x00000000u, 0x90430070u}, 0x64u, 0x0C055887u},
        [F_READ] = {0x801563D0u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C055887u},
        [F_WRITE] = {0x80156488u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C055887u},
    }},
    {"SPA", "M", 0x800BA64Cu, {
        [F_SIZE] = {0x80018A40u, {0x3C02800Cu, 0x8C42A64Cu, 0x00000000u, 0x90430070u}, 0xDCu, 0x90642958u},
        [F_NAME] = {0x80018BF0u, {0x3C02800Cu, 0x8C42A64Cu, 0x00000000u, 0x90430070u}, 0x64u, 0x0C0062A3u},
        [F_READ] = {0x80018C40u, {0x27BDFFE8u, 0xAFB00010u, 0x00808021u, 0x00A02021u}, 0x14u, 0x0C0062A3u},
        [F_WRITE] = {0x80018CF8u, {0x27BDFFE0u, 0xAFB00010u, 0x00808021u, 0xAFB10014u}, 0x1Cu, 0x0C0062A3u},
        [F_RESET] = {0x8001905Cu, {0x3C04800Cu, 0x8C84A64Cu, 0x27BDFFD8u, 0xAFBF0024u}, 0x1Cu, 0x9083295Bu},
    }},
#endif
};
#define N_SITES (int)(sizeof k_sites / sizeof k_sites[0])

/* Secret groups: track INDICES (0..42) into the track table, in race order. The 14th track the
 * Challenge never visits, TOAD RAGE (index 15), is left out: its computer cars never finish a race
 * (a race without the player driving was still running after 10 minutes; every other track ends in
 * 40 s to 2 min). */
#define N_SECRET 3
#define N_SLOTS 13
static const uint8_t k_secret_size[N_SECRET] = {4, 5, 4};
static const uint8_t k_secret_first[N_SECRET] = {0, 4, 9};
static const uint8_t k_secret_track[N_SLOTS] = {
    14, 35, 40, 41,         /* BREAKFAST AT CHERRY'S, WIPEUP, BRAKE-FAST BENDS, CRASH AND FERN */
    30, 3, 42, 11, 32,      /* LOVE TRIANGLE, STINKY SINKS, CHEMICAL WARFARE, BIKINI BLAZER, SAND BLASTER */
    33, 6, 13, 39,          /* FAST FOOD, CALCULATOR RISK, TRUCKER'S LUCK, SCHOOL RULEZ */
};
static const char* const k_secret_name[N_SECRET] = {"SECRET 1", "SECRET 2", "SECRET 3"};

/* Group names live in guest RAM: the top of the kernel area, which the game and the bundled BIOS
 * leave at zero (checked from boot through races). 16 bytes per name. */
#define NAME_BASE 0x8000C000u

#define G_MODE      0x70u
#define G_ROW       0x2958u
#define G_RACE      0x2959u
#define G_PROFILE   0x295Bu
#define PROFILE_0   0xB0u
#define PROFILE_SZ  0x510u
#define RESULTS     0x375u
#define ROCK_HARD_CUM 24u     /* first cum index of ROCK HARD (4 + 5*4) */

#define PAD_BUF    0x800139F8u   /* BIOS pad buffer, port 1: status, id, buttons (active low) */
#define PAD_SELECT 0x0001u

#ifdef MMV3_STAGES_TEST
/* Test builds only (mmv3_stages_test.c): force the secret race slot (0..12, -1 = off). */
extern int mmv3_stages_test_slot;
#endif

static int s_secret_page = 1;   /* page shown once the secret groups are unlocked */
static int s_select_held = 1;
static uint64_t s_calls[N_SITES][N_FN], s_secret_calls;
static uint32_t s_toggles, s_last_g, s_last_unlocked;
static uint64_t s_filter_calls[2];   /* track, speed (calls through the ladder filters) */

static uint32_t g_of(int site) { return psx_mod_read_word(k_sites[site].gptr); }

static int g_ok(uint32_t g) { return (g & 0xFFE00000u) == 0x80000000u; }

static uint32_t profile_of(uint32_t g)
{
    return g + PROFILE_0 + PROFILE_SZ * psx_mod_read_byte(g + G_PROFILE);
}

static int rock_hard_won(uint32_t profile)
{
    for (uint32_t r = 0; r < 5; ++r)
        if ((psx_mod_read_byte(profile + RESULTS + ROCK_HARD_CUM + r) & 3u) == 3u) return 0;
    return 1;
}

/* Secret groups shown: CHALLENGE mode, offline, ROCK HARD won, secret page. */
static int secret_on(uint32_t g)
{
    if (!g_ok(g) || psx_netplay_active()) return 0;
    if (psx_mod_read_byte(g + G_MODE) != 0u) return 0;
    s_last_unlocked = (uint32_t)rock_hard_won(profile_of(g));
    return s_last_unlocked && s_secret_page;
}

static uint32_t name_ptr(int k)
{
    uint32_t p = NAME_BASE + 16u * (uint32_t)k;
    const char* s = k_secret_name[k];
    for (uint32_t i = 0; i <= strlen(s); ++i)
        if (psx_mod_read_byte(p + i) != (uint8_t)s[i]) psx_mod_write_byte(p + i, (uint8_t)s[i]);
    return p;
}

static void poll_select(void)
{
    uint32_t w = psx_mod_read_word(PAD_BUF);
    if (((w >> 8) & 0xFFu) != 0x41u) return;   /* digital pad */
    int held = ((w >> 16) & PAD_SELECT) == 0;
    if (held && !s_select_held) {
        s_secret_page = !s_secret_page;
        s_toggles++;
    }
    s_select_held = held;
}

static int secret_slot(int row, int race)
{
    if (row < 0 || row >= N_SECRET || race < 0 || race >= k_secret_size[row]) return -1;
    return k_secret_first[row] + race;
}

static int resident(const Fn* f)
{
    for (int w = 0; w < 4; ++w)
        if (psx_mod_read_word(f->addr + 4u * (uint32_t)w) != f->guard[w]) return 0;
    return psx_mod_read_word(f->addr + f->check_off) == f->check_word;
}

static int body(int site, int fn, struct CPUState* cpu)
{
    uint32_t g = g_of(site);
    s_calls[site][fn]++;
    s_last_g = g;
    int on = secret_on(g);
    int fe = k_sites[site].exe[0] == 'F';
    switch (fn) {
    case F_SIZE: {
        int row = (int)cpu->gpr[4];
        if (!on || row >= N_SECRET) return 0;
        cpu->gpr[2] = k_secret_size[row];
        break;
    }
    case F_NAME: {
        int row = (int)cpu->gpr[4];
        if (fe && s_last_unlocked && row == 0) poll_select();   /* once per drawn group list frame */
        if (!on || row >= N_SECRET) return 0;
        cpu->gpr[2] = name_ptr(row);
        break;
    }
    case F_READ: {
        int row = (int)(cpu->gpr[5] & 0xFFu), race = (int)(cpu->gpr[6] & 0xFFu);
        if (!on || row >= N_SECRET) return 0;
        int k = secret_slot(row, race);
        uint32_t v = 3u;
        if (k >= 0) v = 3u - ((psx_mod_read_byte(cpu->gpr[4] + RESULTS + (uint32_t)k) >> 6) & 3u);
        cpu->gpr[2] = v;
        break;
    }
    case F_WRITE: {
        int row = (int)(cpu->gpr[5] & 0xFFu), race = (int)(cpu->gpr[6] & 0xFFu);
        if (!on || row >= N_SECRET) return 0;
        int k = secret_slot(row, race);
        if (k >= 0) {
            uint32_t a = cpu->gpr[4] + RESULTS + (uint32_t)k;
            uint32_t v = (3u - (cpu->gpr[7] & 3u)) & 3u;
            psx_mod_write_byte(a, (uint8_t)((psx_mod_read_byte(a) & 0x3Fu) | (v << 6)));
        }
        break;
    }
    case F_RESET: {
        int row = (int)psx_mod_read_byte(g + G_ROW);
        if (!on || row >= N_SECRET) return 0;
        uint32_t p = profile_of(g);
        for (int r = 0; r < k_secret_size[row]; ++r) {
            uint32_t a = p + RESULTS + (uint32_t)secret_slot(row, r);
            psx_mod_write_byte(a, (uint8_t)(psx_mod_read_byte(a) & 0x3Fu));   /* stored 0 = not raced */
        }
        break;
    }
    default:
        return 0;
    }
    s_secret_calls++;
    return 1;
}

/* Ladder filters (mmv3_ladder.h): the ladder core owns the race -> track and the AI speed overrides and
 * calls these with the race slot after any random-order permutation. */
static int track_filter(uint32_t g, int row, int race, uint32_t* track)
{
    s_filter_calls[0]++;
    s_last_g = g;
    if (!secret_on(g) || row >= N_SECRET) return 0;
    int k = secret_slot(row, race);
#ifdef MMV3_STAGES_TEST
    if (mmv3_stages_test_slot >= 0 && mmv3_stages_test_slot < N_SLOTS) k = mmv3_stages_test_slot;
#endif
    *track = k >= 0 ? k_secret_track[k] : k_secret_track[k_secret_first[row]];
    s_secret_calls++;
    return 1;
}

/* A secret race reads the ROCK HARD row of the speed table. */
static int speed_filter(uint32_t g, int row, int race, uint32_t* row_out, uint32_t* race_out)
{
    s_filter_calls[1]++;
    s_last_g = g;
    if (!secret_on(g) || row >= N_SECRET) return 0;
    *row_out = 5u;
    *race_out = (uint32_t)(race > 4 ? 4 : race);
    s_secret_calls++;
    return 1;
}

/* One override per address: functions of different builds can share an address (ENG MICRO's result
 * write and ITA MICRO's track lookup both start at 0x80018B00), and the framework allows one override per
 * address. Each override tries the functions registered at its address and runs the one resident. */
#define MAX_ADDR (N_SITES * N_FN)
typedef struct { uint32_t addr; int n; uint8_t site[N_SITES], fn[N_SITES]; } Addr;
static Addr s_addr[MAX_ADDR];
static int s_n_addr;

static int dispatch(int u, struct CPUState* cpu)
{
    const Addr* a = &s_addr[u];
    for (int i = 0; i < a->n; ++i)
        if (resident(&k_sites[a->site[i]].fn[a->fn[i]])) return body(a->site[i], a->fn[i], cpu);
    return 0;
}

#define T1(u) static int t_##u(struct CPUState* c) { return dispatch(u, c); }
#define T10(d) T1(d##0) T1(d##1) T1(d##2) T1(d##3) T1(d##4) T1(d##5) T1(d##6) T1(d##7) T1(d##8) T1(d##9)
#define R10(d) t_##d##0, t_##d##1, t_##d##2, t_##d##3, t_##d##4, t_##d##5, t_##d##6, t_##d##7, t_##d##8, t_##d##9
T10() T10(1) T10(2) T10(3) T10(4) T10(5) T10(6)
static const PSXModFunctionOverrideFn k_tramp[] = {R10(), R10(1), R10(2), R10(3), R10(4), R10(5), R10(6)};
_Static_assert(sizeof k_tramp / sizeof k_tramp[0] >= MAX_ADDR, "one trampoline per address");

/* Addresses the ladder core owns (ITA track lookup = ENG result write, SPA track lookup = FRA result
 * read) are armed by the ladder only; it forwards them here when its own function is not resident. */
static int ladder_foreign(uint32_t addr, struct CPUState* cpu)
{
    for (int u = 0; u < s_n_addr; ++u)
        if (s_addr[u].addr == addr) return dispatch(u, cpu);
    return 0;
}

static void stages_session_reset(void)
{
    mmv3_ladder_set_hooks(NULL, NULL, NULL);
}

static void stages_activate(void)
{
    mmv3_ladder_set_hooks(track_filter, speed_filter, ladder_foreign);
    memset(s_filter_calls, 0, sizeof s_filter_calls);
    s_secret_page = 1;
    s_select_held = 1;
    memset(s_calls, 0, sizeof s_calls);
    s_secret_calls = 0;
    s_toggles = 0;
}

static int stages_stats(const char* args, char* reply, int cap)
{
    (void)args;
    uint32_t g = s_last_g;
    int len = snprintf(reply, (size_t)cap, "page=%s unlocked=%u toggles=%u secret_calls=%llu",
                       s_secret_page ? "secret" : "original", s_last_unlocked, s_toggles,
                       (unsigned long long)s_secret_calls);
    if (g_ok(g))
        len += snprintf(reply + len, (size_t)(cap - len), " mode=%u row=%u race=%u",
                        psx_mod_read_byte(g + G_MODE), psx_mod_read_byte(g + G_ROW), psx_mod_read_byte(g + G_RACE));
    len += snprintf(reply + len, (size_t)(cap - len), " track_filter=%llu speed_filter=%llu",
                    (unsigned long long)s_filter_calls[0], (unsigned long long)s_filter_calls[1]);
    for (int s = 0; s < N_SITES && len < cap - 40; ++s) {
        len += snprintf(reply + len, (size_t)(cap - len), "\n%s.%s", k_sites[s].lang, k_sites[s].exe);
        for (int f = 0; f < N_FN && len < cap - 24; ++f)
            if (k_sites[s].fn[f].addr)
                len += snprintf(reply + len, (size_t)(cap - len), " %s=%llu", k_fn_names[f],
                                (unsigned long long)s_calls[s][f]);
    }
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_stages_register)
{
    char id[64];
    psx_mod_register_activation_plugin("mmv3.stages", stages_activate);
    psx_mod_register_session_reset_plugin("mmv3.stages", stages_session_reset);
    for (int s = 0; s < N_SITES; ++s)
        for (int f = 0; f < N_FN; ++f) {
            uint32_t addr = k_sites[s].fn[f].addr;
            if (!addr) continue;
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
        if (mmv3_ladder_owns(a->addr)) continue;   /* armed by mmv3.ladder, forwarded to ladder_foreign */
        snprintf(id, sizeof id, "mmv3.stages:%s.%s.%s%s", k_fn_names[a->fn[0]], k_sites[a->site[0]].exe,
                 k_sites[a->site[0]].lang, a->n > 1 ? "+" : "");
        psx_mod_register_function_override(id, a->addr, k_tramp[u], NULL, 0, FO_CREDIT_SELF);
    }
    psx_mod_register_command("mmv3_stages_stats", stages_stats);
}
