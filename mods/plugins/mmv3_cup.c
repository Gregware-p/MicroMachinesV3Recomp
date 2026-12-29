/*
 * mmv3_cup.c — Micro Machines V3: Golden Grommet cup (package mmv3.cup).
 *
 * With the feature on, every single-player CHALLENGE group is raced as a cup, Grand Prix style:
 * every race gives points by finishing place (k_points), nobody loses a life, every race leads to the
 * next one, and after each race's results the game's own CURRENT STANDINGS screen shows the cup
 * totals. The cup is won by finishing the last race first on points; only then does the group count
 * as won (and the next group unlocks as usual). Otherwise the game's fail screen ends the cup and
 * offers to race it again.
 *
 * How (MICRO, five language builds; ENG addresses):
 * - QualifyTest 0x8005A9F4 decides whether a race is "qualified". Called from ProcessRaceEnd
 *   (0x8005ADD4) it gates the result write: the wrapper scores the race there (records G+0x2988, 16
 *   bytes per car, already sorted by place: +8 place, +9 kind (0 = the player), +10 profile / character
 *   id), lets the write store "won" for every race but a lost last one. Called from the results screen it
 *   always answers qualified, so the flow never takes a life.
 * - ResultsContinue 0x8005D018 (the button on RACE RESULTS) does not leave the screen: the plugin
 *   switches it to standings. ResultsScreen 0x80061C18 is then drawn with state 5 (CURRENT STANDINGS)
 *   over the cup-sorted records, and RowDraw 0x800614F4 prints each car's cup points through the
 *   tournament points cell (mode 5 branch, profile+0x370).
 * - Transition 0x8005CC74: the button on the standings asks for the play-again prompt (0xB); the
 *   plugin turns it into the next-race screen (6), as RACE RESULTS would, or into the fail screen (8)
 *   with one life left when the cup is lost.
 *
 * All state lives in guest RAM (CUP_BASE), at the top of the kernel area that the game and the bundled
 * BIOS leave at zero. Offline single-player CHALLENGE only.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "cpu_state.h"
#include "func_override.h"
#include "mod_plugins.h"
#include "psx_netplay.h"

enum { F_QUAL, F_TRANS, F_CONT, F_SCREEN, F_ROW, N_FN };
static const char* const k_fn_names[N_FN] = {"qualify", "transition", "continue", "screen", "row"};

typedef struct {
    uint32_t addr;
    uint32_t guard[8];      /* the function's first eight words */
} Fn;

typedef struct {
    const char* lang;
    uint32_t gptr;          /* address of the pointer to G */
    uint32_t race_end;      /* ProcessRaceEnd: QualifyTest calls from here gate the result write */
    uint32_t group_size;    /* ladder group size (the hidden-stages plugin may wrap it) */
    uint32_t n_cars;        /* vehicle count word */
    uint16_t r_gp;          /* gp offset of the pointer to the front-end block R (portrait clip state) */
    Fn fn[N_FN];
} Site;

static const Site k_sites[] = {
#ifdef MMV3_AMERICAN_DISC
    {"ENG", 0x800BAFD4u, 0x8005BC84u, 0x80018C94u, 0x800BB5DCu, 0x78Cu, {
        [F_QUAL] = {0x8005B8ACu, {0x3C02800Cu, 0x8C42B5DCu, 0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005DB60u, {0x8F83078Cu, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005DF00u, {0x3C02800Cu, 0x8C42AFD4u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006325u}},
        [F_SCREEN] = {0x80062B90u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x8006245Cu, {0x8F82078Cu, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"FRA", 0x800BB208u, 0x8005BA98u, 0x80018CC8u, 0x800BB80Cu, 0x770u, {
        [F_QUAL] = {0x8005B6C0u, {0x3C02800Cu, 0x8C42B80Cu, 0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005D958u, {0x8F830770u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005DCF8u, {0x3C02800Cu, 0x8C42B208u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006332u}},
        [F_SCREEN] = {0x8006292Cu, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x800621F8u, {0x8F820770u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"GER", 0x800BB154u, 0x8005B9F0u, 0x80018C50u, 0x800BB754u, 0x770u, {
        [F_QUAL] = {0x8005B618u, {0x3C02800Cu, 0x8C42B754u, 0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005D8B0u, {0x8F830770u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005DC50u, {0x3C02800Cu, 0x8C42B154u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006314u}},
        [F_SCREEN] = {0x80062880u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x8006214Cu, {0x8F820770u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"ITA", 0x800BB39Cu, 0x8005BB90u, 0x80018DC8u, 0x800BB99Cu, 0x764u, {
        [F_QUAL] = {0x8005B7B8u, {0x3C02800Cu, 0x8C42B99Cu, 0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005DA50u, {0x8F830764u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005DDF0u, {0x3C02800Cu, 0x8C42B39Cu, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006372u}},
        [F_SCREEN] = {0x80062AC8u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x80062394u, {0x8F820764u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"SPA", 0x800BA4F0u, 0x8005AFACu, 0x80018A3Cu, 0x800BAAF4u, 0x778u, {
        [F_QUAL] = {0x8005ABCCu, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AAF4u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CE48u, {0x8F830778u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D1ECu, {0x3C02800Cu, 0x8C42A4F0u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C00628Fu}},
        [F_SCREEN] = {0x80061E10u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x800616ECu, {0x8F820778u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
#else
    {"ENG", 0x800BA404u, 0x8005ADD4u, 0x80018848u, 0x800BAA10u, 0x790u, {
        [F_QUAL] = {0x8005A9F4u, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AA10u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CC74u, {0x8F830790u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D018u, {0x3C02800Cu, 0x8C42A404u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006212u}},
        [F_SCREEN] = {0x80061C18u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x800614F4u, {0x8F820790u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"FRA", 0x800BA4C8u, 0x8005AE84u, 0x80018908u, 0x800BAADCu, 0x788u, {
        [F_QUAL] = {0x8005AAA4u, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AADCu, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CD24u, {0x8F830788u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D0C8u, {0x3C02800Cu, 0x8C42A4C8u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006242u}},
        [F_SCREEN] = {0x80061CB0u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x8006158Cu, {0x8F820788u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"GER", 0x800BA458u, 0x8005AE2Cu, 0x800188B4u, 0x800BAA60u, 0x780u, {
        [F_QUAL] = {0x8005AA4Cu, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AA60u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CCCCu, {0x8F830780u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D070u, {0x3C02800Cu, 0x8C42A458u, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C00622Du}},
        [F_SCREEN] = {0x80061C5Cu, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x80061538u, {0x8F820780u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"ITA", 0x800BA73Cu, 0x8005AFD8u, 0x80018A38u, 0x800BAD44u, 0x774u, {
        [F_QUAL] = {0x8005ABF8u, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AD44u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CE78u, {0x8F830774u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D21Cu, {0x3C02800Cu, 0x8C42A73Cu, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C00628Eu}},
        [F_SCREEN] = {0x80061EA8u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x80061784u, {0x8F820774u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
    {"SPA", 0x800BA64Cu, 0x8005AFC8u, 0x80018A40u, 0x800BAC50u, 0x778u, {
        [F_QUAL] = {0x8005ABE8u, {0x27BDFFD8u, 0xAFB1001Cu, 0x00808821u, 0x3C02800Cu, 0x8C42AC50u, 0x00002021u, 0xAFBF0020u, 0x1840000Du}},
        [F_TRANS] = {0x8005CE68u, {0x8F830778u, 0x27BDFFD0u, 0xAFBF0028u, 0xAFB10024u, 0xAFB00020u, 0x906223B9u, 0x00000000u, 0xA06223B8u}},
        [F_CONT] = {0x8005D20Cu, {0x3C02800Cu, 0x8C42A64Cu, 0x27BDFFE8u, 0xAFBF0014u, 0xAFB00010u, 0x90442958u, 0x90502959u, 0x0C006290u}},
        [F_SCREEN] = {0x80061E30u, {0x27BDFFD8u, 0xAFB00018u, 0x00808021u, 0xAFB1001Cu, 0x00A08821u, 0xAFB20020u, 0x00C09021u, 0x34020003u}},
        [F_ROW] = {0x8006170Cu, {0x8F820778u, 0x27BDFFC0u, 0xAFB40028u, 0x0080A021u, 0xAFB20020u, 0x00A09021u, 0xAFB5002Cu, 0x00C0A821u}},
    }},
#endif
};
#define N_SITES (int)(sizeof k_sites / sizeof k_sites[0])

#define RACE_END_LEN   0x484u   /* ProcessRaceEnd length (289 words) */
/* Return address of ResultsScreen's QualifyTest call, from its start, per language build (ENG FRA GER ITA SPA). */
#ifdef MMV3_AMERICAN_DISC
static const uint16_t k_flow_call_ra[] = {0x138u, 0x138u, 0x138u, 0x138u, 0x124u};
#else
static const uint16_t k_flow_call_ra[] = {0x124u, 0x124u, 0x124u, 0x124u, 0x124u};
#endif

#define G_MODE      0x70u
#define G_ROW       0x2958u
#define G_RACE      0x2959u
#define G_LIVES     0x295Au
#define G_RECORDS   0x2988u
#define REC_SZ      16u
#define REC_PLACE   8u
#define REC_KIND    9u
#define REC_ID      10u
#define REC_TIME    0u
#define PROFILE_0   0xB0u
#define PROFILE_SZ  0x510u
#define PROF_POINTS 0x370u      /* tournament points (u16), printed by RowDraw in mode 5 */
#define MAX_CARS    8u

#define TRANS_AGAIN    0x0Bu    /* "RACE THE CHALLENGE AGAIN?" prompt */
#define TRANS_NEXT     0x06u    /* group / next race screen */
#define TRANS_FAIL     0x08u    /* fail / lives screen */
#define STATE_RESULTS  3u
#define STATE_STANDING 5u

/* Portrait clip (the character movie left of the results): the clip manager (ENG 0x8005A718, every
 * frame) starts the clip of record 0's character once R+R_CLIP_WAIT counts down to 0, in the mood of
 * R+R_CLIP_MODE (2 = winner); a clip request (ENG 0x8005A990) sets both. RACE RESULTS asks for the race
 * winner's clip; the standings ask again once the records are in cup order, so the portrait shows the cup
 * leader there and, for a won cup, the player on the group-completed screen. Same offsets in all builds. */
#define R_CLIP_WAIT    0x18B8u
#define R_CLIP_MODE    0x18E4u
#define CLIP_WINNER    2u
#define CLIP_DELAY     2u

#define PAD_BUF        0x800139F8u   /* BIOS pad buffer, port 1: status, id, buttons (active low) */
#define HOLD_FRAMES    20u           /* the standings ignore the button for this many frames */

/* Points by finishing place (1st..8th). */
static const uint8_t k_points[MAX_CARS] = {10, 8, 6, 5, 4, 3, 2, 1};

/* Guest RAM state. */
#define CUP_BASE    0x8000D000u
#define C_TOTAL     0x00u       /* u8 x 9: index 8 = the player, 0..7 = computer character id */
#define C_SCORED    0x09u       /* races scored in this cup */
#define C_PHASE     0x0Au       /* 1 = the results screen shows the standings */
#define C_RESULT    0x0Bu       /* 0 cup running, 1 won, 2 lost */
#define C_SORTED    0x0Cu       /* 1 = records sorted for the standings (backup at C_BACKUP) */
#define C_HOLD      0x0Du       /* standings frames drawn (capped) */
#define C_RELEASED  0x0Eu       /* 1 = the pad was seen released since the standings appeared */
#define C_PRINT     0x10u       /* u32 fingerprint of the last scored race */
#define C_BACKUP    0x20u       /* 8 records x 16 bytes */
#define C_SIZE      (C_BACKUP + MAX_CARS * REC_SZ)

static uint64_t s_calls[N_SITES][N_FN];
static uint32_t s_last_g;
static char s_log[160];

static uint8_t cup_get(uint32_t off) { return psx_mod_read_byte(CUP_BASE + off); }
static void cup_set(uint32_t off, uint8_t v) { psx_mod_write_byte(CUP_BASE + off, v); }

static int g_ok(uint32_t g) { return (g & 0xFFE00000u) == 0x80000000u; }

static int cup_on(uint32_t g)
{
    return g_ok(g) && !psx_netplay_active() && psx_mod_read_byte(g + G_MODE) == 0u;
}

static void note(const char* fmt, uint32_t a, uint32_t b, uint32_t c)
{
    char line[48];
    snprintf(line, sizeof line, fmt, a, b, c);
    size_t n = strlen(s_log), k = strlen(line);
    if (n + k + 2 > sizeof s_log) { memmove(s_log, s_log + n / 2, n - n / 2 + 1); n = strlen(s_log); }
    memcpy(s_log + n, line, k);
    s_log[n + k] = ' ';
    s_log[n + k + 1] = 0;
}

static int resident(const Fn* f)
{
    for (int w = 0; w < 8; ++w)
        if (psx_mod_read_word(f->addr + 4u * (uint32_t)w) != f->guard[w]) return 0;
    return 1;
}

static uint32_t n_cars(int site)
{
    uint32_t n = psx_mod_read_word(k_sites[site].n_cars);
    return n > MAX_CARS ? MAX_CARS : n;
}

static uint32_t rec(uint32_t g, uint32_t i) { return g + G_RECORDS + REC_SZ * i; }

static uint32_t key_of(uint32_t r)
{
    return psx_mod_read_byte(r + REC_KIND) == 0u ? 8u : (psx_mod_read_byte(r + REC_ID) & 7u);
}

static uint32_t group_size(int site, struct CPUState* cpu, uint32_t row)
{
    uint32_t save[8];
    memcpy(save, &cpu->gpr[0], sizeof save);
    cpu->gpr[4] = row;
    func_override_guest_call(cpu, k_sites[site].group_size, cpu->gpr[31]);
    uint32_t n = cpu->gpr[2];
    memcpy(&cpu->gpr[0], save, sizeof save);
    return n;
}

/* Score the race that just ended (records sorted by place), once. Returns 1 if it is the cup's last
 * race, and sets C_RESULT then. */
static int score_race(int site, struct CPUState* cpu, uint32_t g)
{
    uint32_t row = psx_mod_read_byte(g + G_ROW), race = psx_mod_read_byte(g + G_RACE);
    uint32_t size = group_size(site, cpu, row);
    int last = size && race + 1u >= size;
    uint32_t print = (row << 24) | (race << 16) | (psx_mod_read_word(rec(g, 0) + REC_TIME) & 0xFFFFu);
    /* Same race seen again (several QualifyTest calls per race end): only when it is the race scored last. */
    if (psx_mod_read_word(CUP_BASE + C_PRINT) == print && cup_get(C_SCORED) == race + 1u) return last;
    if (race == 0u)
        for (uint32_t i = 0; i < C_SIZE; ++i) cup_set(i, 0);
    psx_mod_write_word(CUP_BASE + C_PRINT, print);
    cup_set(C_PHASE, 0);
    cup_set(C_SORTED, 0);
    uint32_t n = n_cars(site), mine = 0;
    uint8_t place_of[9] = {0};
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t r = rec(g, i), place = psx_mod_read_byte(r + REC_PLACE), k = key_of(r);
        if (place < 1u || place > MAX_CARS) place = MAX_CARS;
        place_of[k] = (uint8_t)place;
        cup_set(C_TOTAL + k, (uint8_t)(cup_get(C_TOTAL + k) + k_points[place - 1u]));
    }
    cup_set(C_SCORED, (uint8_t)(cup_get(C_SCORED) + 1u));
    mine = cup_get(C_TOTAL + 8u);
    note("r%u.%u:%u", row, race, mine);
    if (!last) return 0;
    int won = 1;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t k = key_of(rec(g, i));
        if (k == 8u) continue;
        uint32_t t = cup_get(C_TOTAL + k);
        if (t > mine || (t == mine && place_of[k] < place_of[8])) won = 0;
    }
    cup_set(C_RESULT, won ? 1u : 2u);
    note("cup:%u:%u", won ? 1u : 0u, mine, 0);
    return 1;
}

/* Sort the records by cup points for the standings (backup first). */
static void sort_for_standings(int site, uint32_t g)
{
    uint32_t n = n_cars(site);
    for (uint32_t i = 0; i < n * REC_SZ; ++i)
        cup_set(C_BACKUP + i, psx_mod_read_byte(g + G_RECORDS + i));
    uint8_t order[MAX_CARS];
    for (uint32_t i = 0; i < n; ++i) order[i] = (uint8_t)i;
    for (uint32_t i = 1; i < n; ++i)           /* stable insertion sort: points desc, then race place */
        for (uint32_t j = i; j > 0; --j) {
            uint32_t a = C_BACKUP + REC_SZ * order[j - 1], b = C_BACKUP + REC_SZ * order[j];
            uint32_t ta = cup_get(C_TOTAL + (cup_get(a + REC_KIND) ? (cup_get(a + REC_ID) & 7u) : 8u));
            uint32_t tb = cup_get(C_TOTAL + (cup_get(b + REC_KIND) ? (cup_get(b + REC_ID) & 7u) : 8u));
            if (tb <= ta) break;
            uint8_t t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
        }
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t b = 0; b < REC_SZ; ++b)
            psx_mod_write_byte(rec(g, i) + b, cup_get(C_BACKUP + REC_SZ * order[i] + b));
        psx_mod_write_byte(rec(g, i) + REC_PLACE, (uint8_t)(i + 1u));
    }
    cup_set(C_SORTED, 1);
}

static void restore_records(int site, uint32_t g)
{
    if (!cup_get(C_SORTED)) return;
    uint32_t n = n_cars(site);
    for (uint32_t i = 0; i < n * REC_SZ; ++i)
        psx_mod_write_byte(g + G_RECORDS + i, cup_get(C_BACKUP + i));
    cup_set(C_SORTED, 0);
}

static int body(int site, int fn, struct CPUState* cpu)
{
    uint32_t g = psx_mod_read_word(k_sites[site].gptr);
    if (!cup_on(g)) return 0;
    s_last_g = g;
    s_calls[site][fn]++;
    switch (fn) {
    case F_QUAL: {
        uint32_t ra = cpu->gpr[31], out = cpu->gpr[4];
        uint32_t race_end = k_sites[site].race_end;
        func_override_call_original(cpu);
        if (ra >= race_end && ra < race_end + RACE_END_LEN) {
            int last = score_race(site, cpu, g);
            if (last && cup_get(C_RESULT) == 2u) { cpu->gpr[2] = 0; break; }
            psx_mod_write_word(out, 0);          /* stored as "won" */
            cpu->gpr[2] = 1;
        } else if (ra == k_sites[site].fn[F_SCREEN].addr + k_flow_call_ra[site]) {
            cpu->gpr[2] = 1;                      /* RACE RESULTS -> continue (standings) */
        } else {
            uint32_t race = psx_mod_read_byte(g + G_RACE);  /* a lost cup counts only until a new race */
            cpu->gpr[2] = cup_get(C_RESULT) == 2u && cup_get(C_SCORED) == race + 1u ? 0u : 1u;
        }
        break;
    }
    case F_CONT:
        cup_set(C_PHASE, 1);
        cup_set(C_HOLD, 0);
        cup_set(C_RELEASED, 0);                      /* stay on the screen, now as standings */
        note("cont", 0, 0, 0);
        cpu->gpr[2] = 0;
        break;
    case F_SCREEN: {
        if (!cup_get(C_PHASE) || cpu->gpr[4] != STATE_RESULTS) return 0;
        if (!cup_get(C_SORTED)) {
            sort_for_standings(site, g);
            uint32_t r = psx_mod_read_word(cpu->gpr[28] + k_sites[site].r_gp);
            if (g_ok(r)) {                        /* new clip, for the cup leader */
                psx_mod_write_byte(r + R_CLIP_MODE, CLIP_WINNER);
                psx_mod_write_word(r + R_CLIP_WAIT, CLIP_DELAY);
            }
        }
        /* The button that left RACE RESULTS is still down: the standings take a press only once the
         * pad was seen released and after HOLD_FRAMES frames (see F_TRANS). */
        uint32_t pad = psx_mod_read_word(PAD_BUF);
        if ((pad & 0xFFu) != 0u || (pad >> 16) == 0xFFFFu) cup_set(C_RELEASED, 1);  /* no pad / no button */
        if (cup_get(C_HOLD) < HOLD_FRAMES) cup_set(C_HOLD, (uint8_t)(cup_get(C_HOLD) + 1u));
        cpu->gpr[4] = STATE_STANDING;
        func_override_call_original(cpu);
        break;
    }
    case F_ROW: {
        if (!cup_get(C_PHASE) || cpu->gpr[6] != STATE_STANDING) return 0;
        uint32_t r = rec(g, cpu->gpr[5] & 7u);
        uint32_t prof = g + PROFILE_0 + PROFILE_SZ * psx_mod_read_byte(r + REC_ID) + PROF_POINTS;
        uint16_t old = psx_mod_read_half(prof);
        psx_mod_write_half(prof, cup_get(C_TOTAL + key_of(r)));
        psx_mod_write_byte(g + G_MODE, 5u);
        func_override_call_original(cpu);
        psx_mod_write_byte(g + G_MODE, 0u);
        psx_mod_write_half(prof, old);
        break;
    }
    case F_TRANS: {
        uint32_t target = cpu->gpr[4];
        note("t%u", target, 0, 0);
        if (cup_get(C_PHASE) && target == TRANS_AGAIN) {
            if (!cup_get(C_RELEASED) || cup_get(C_HOLD) < HOLD_FRAMES) {
                cpu->gpr[2] = 0;                  /* too early: stay on the standings */
                break;
            }
            /* A won cup keeps the cup order (player first), as the original game has it on the
             * group-completed screen. */
            if (cup_get(C_RESULT) == 1u) cup_set(C_SORTED, 0); else restore_records(site, g);
            cup_set(C_PHASE, 0);
            if (cup_get(C_RESULT) == 2u) {
                psx_mod_write_byte(g + G_LIVES, 1u);   /* the fail screen takes it: no life left */
                cpu->gpr[4] = TRANS_FAIL;
            } else {
                cpu->gpr[4] = TRANS_NEXT;
            }
            cpu->gpr[5] = 1;
            cpu->gpr[6] = 1;
        }
        func_override_call_original(cpu);
        break;
    }
    default:
        return 0;
    }
    return 1;
}

/* One override per address, as in mmv3_stages.c: each tries the functions registered there. */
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
T10() T10(1) T10(2)
static const PSXModFunctionOverrideFn k_tramp[] = {R10(), R10(1), R10(2)};
_Static_assert(sizeof k_tramp / sizeof k_tramp[0] >= MAX_ADDR, "one trampoline per address");

static void cup_activate(void)
{
    for (uint32_t i = 0; i < C_SIZE; ++i) cup_set(i, 0);
    memset(s_calls, 0, sizeof s_calls);
    s_log[0] = 0;
}

static int cup_stats(const char* args, char* reply, int cap)
{
    (void)args;
    int len = snprintf(reply, (size_t)cap, "scored=%u phase=%u result=%u sorted=%u totals=",
                       cup_get(C_SCORED), cup_get(C_PHASE), cup_get(C_RESULT), cup_get(C_SORTED));
    for (uint32_t k = 0; k < 9u; ++k)
        len += snprintf(reply + len, (size_t)(cap - len), "%s%u", k ? "," : "", cup_get(C_TOTAL + k));
    if (g_ok(s_last_g))
        len += snprintf(reply + len, (size_t)(cap - len), " row=%u race=%u lives=%u",
                        psx_mod_read_byte(s_last_g + G_ROW), psx_mod_read_byte(s_last_g + G_RACE),
                        psx_mod_read_byte(s_last_g + G_LIVES));
    len += snprintf(reply + len, (size_t)(cap - len), "\nlog: %s", s_log);
    for (int s = 0; s < N_SITES && len < cap - 40; ++s) {
        len += snprintf(reply + len, (size_t)(cap - len), "\n%s", k_sites[s].lang);
        for (int f = 0; f < N_FN && len < cap - 24; ++f)
            len += snprintf(reply + len, (size_t)(cap - len), " %s=%llu", k_fn_names[f],
                            (unsigned long long)s_calls[s][f]);
    }
    return 0;
}

PSX_MOD_CONSTRUCTOR(mmv3_cup_register)
{
    char id[64];
    psx_mod_register_activation_plugin("mmv3.cup", cup_activate);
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
        snprintf(id, sizeof id, "mmv3.cup:%s.%s%s", k_fn_names[a->fn[0]], k_sites[a->site[0]].lang,
                 a->n > 1 ? "+" : "");
        psx_mod_register_function_override(id, a->addr, k_tramp[u], NULL, 0, FO_CREDIT_SELF);
    }
    psx_mod_register_command("mmv3_cup_stats", cup_stats);
}
