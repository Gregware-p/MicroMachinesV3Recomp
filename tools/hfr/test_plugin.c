/* Synthetic host. No game or disc input. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "mmv3_hfr.h"
#include "mod_plugins.h"
#include "psx_cycles.h"

static const char *mode, *scope, *fps;
static void (*activate)(void);
static uint32_t scale = 1;
static int gates, writes, fail_gate;
int g_psx_gcs_batch;

void mmv3_hfr_register(void);
int psx_mod_register_activation_plugin(const char *id, void (*cb)(void)) {
    assert(!strcmp(id, MMV3_HFR_PACKAGE));
    activate = cb;
    return 1;
}
int psx_mod_current_option_value(const char *key, char *out, uint32_t n) {
    const char *v = !strcmp(key, "mode") ? mode : !strcmp(key, "scope") ? scope : fps;
    return v && (uint32_t)snprintf(out, n, "%s", v) < n;
}
uint32_t psx_guest_cycle_scale_config(void) { return scale; }
void psx_guest_cycle_scale_set(uint32_t n) { scale = n; ++writes; }
void psx_guest_cycle_scale_ram_gate_clear(void) { gates = 0; ++writes; }
int psx_guest_cycle_scale_ram_gate_add(uint32_t a, uint32_t size, uint32_t mask, uint32_t v) {
    assert(a && size == 4 && mask == UINT32_MAX && v);
    ++writes;
    if (gates + 1 == fail_gate) return 0;
    ++gates;
    return 1;
}
#include "horloge.inc"

static void check_pal_clock(void) {
    HdHorloge clock = {0};
    uint64_t start = hd_planifier(&clock, 0, 1, 0);
    for (uint64_t i = 1; i <= 10000; ++i) {
        uint64_t expected = start + i * UINT64_C(20101775);
        assert(hd_planifier(&clock, expected, 1, 0) == expected);
    }
    const uint64_t resume = clock.prochain + 100000000;
    assert(hd_planifier(&clock, resume, 1, 0) == resume + 2000000);
}

int main(void) {
    check_pal_clock();
    mmv3_hfr_register();
    mmv3_hfr_begin_session();
    assert(mmv3_hfr_apply(0, 0) && mmv3_hfr_apply(1, 0));
    assert(!writes && !mmv3_hfr_interpolating());
    mode = "restaurant";
    activate();
    assert(mmv3_hfr_apply(0, 0) && !writes && !mmv3_hfr_interpolating());
    assert(!mmv3_hfr_apply(1, 0));
    mmv3_hfr_begin_session();
    mode = "all";
    activate();
    assert(!mmv3_hfr_apply(1, 0) && !writes);
    gates = 1;
    assert(!mmv3_hfr_apply(0, 1) && !writes && gates == 1);
    gates = 0;
    scale = 4;
    assert(!mmv3_hfr_apply(0, 0) && !writes && scale == 4);
    scale = 1;
    for (fail_gate = 1; fail_gate <= 3; ++fail_gate) {
        assert(!mmv3_hfr_apply(0, 0));
        assert(!gates && scale == 1 && !g_psx_gcs_batch);
    }
    fail_gate = 0;
    assert(mmv3_hfr_apply(0, 0) && scale == 2 && gates == 3 && g_psx_gcs_batch);
    mmv3_hfr_begin_session();
    assert(scale == 1 && !gates && !g_psx_gcs_batch && mmv3_hfr_apply(1, 0));
    mode = "smooth";
    scope = "both";
    fps = "100";
    activate();
    assert(!mmv3_hfr_apply(1, 0) && !gates);
    for (int i = 2; i <= 20; ++i) {
        char buf[8];
        snprintf(buf, sizeof buf, "%d", i * 50);
        fps = buf;
        scope = i == 2 ? "menus" : i == 3 ? "races" : "both";
        mmv3_hfr_begin_session();
        activate();
        assert(mmv3_hfr_apply(0, 0) && mmv3_hfr_interpolating() && scale == 2);
        assert(mmv3_hfr.multiple == i && mmv3_hfr.races == (i != 2) && mmv3_hfr.menus == (i != 3));
    }
    const char *bad[] = {"50", "120", "1050", "-100", "1000x", ""};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        mmv3_hfr_begin_session();
        fps = bad[i];
        activate();
        assert(!mmv3_hfr_apply(0, 0) && !gates && scale == 1);
    }
    mmv3_hfr_begin_session();
    scope = "other";
    fps = "150";
    activate();
    assert(!mmv3_hfr_apply(0, 0) && !gates);
    mmv3_hfr_begin_session();
    assert(!mmv3_hfr.races && !mmv3_hfr.menus && !mmv3_hfr.multiple && mmv3_hfr_apply(1, 0));
}
