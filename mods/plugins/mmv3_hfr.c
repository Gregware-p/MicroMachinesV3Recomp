/* Micro Machines V3 PAL. The package owns the guarded disc overlays.
 * This activation only selects race timing and host presentation. */
#include "mmv3_hfr.h"
#include "mod_plugins.h"
#include "psx_cycles.h"

#include <stdio.h>
#include <string.h>

Mmv3HfrOptions mmv3_hfr;
static int invalid_options;
static int timing_owned;
static int prior_batch;

static int parse_fps(const char *text) {
    int value = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9') return 0;
        value = value * 10 + (*text - '0');
        if (value > 50 * MMV3_HFR_MAX_MULTIPLE) return 0;
    }
    return value >= 100 && value % 50 == 0 ? value / 50 : 0;
}

static void hfr_activate(void) {
    char mode[24], scope[16], fps[8];
    invalid_options = 1;
    if (!psx_mod_current_option_value("mode", mode, sizeof mode)) return;
    if (strcmp(mode, "restaurant") == 0) {
        mmv3_hfr.mode = MMV3_HFR_RESTAURANT;
    } else if (strcmp(mode, "all") == 0) {
        mmv3_hfr.mode = MMV3_HFR_ALL;
    } else if (strcmp(mode, "smooth") == 0) {
        if (!psx_mod_current_option_value("scope", scope, sizeof scope) ||
            !psx_mod_current_option_value("fps", fps, sizeof fps)) return;
        const int multiple = parse_fps(fps);
        const int races = !strcmp(scope, "both") || !strcmp(scope, "races");
        const int menus = !strcmp(scope, "both") || !strcmp(scope, "menus");
        if (!multiple || (!menus && !races)) return;
        mmv3_hfr = (Mmv3HfrOptions){MMV3_HFR_SMOOTH, multiple, races, menus};
    } else {
        return;
    }
    invalid_options = 0;
}

void mmv3_hfr_begin_session(void) {
    if (timing_owned) {
        psx_guest_cycle_scale_set(1);
        psx_guest_cycle_scale_ram_gate_clear();
        g_psx_gcs_batch = prior_batch;
        timing_owned = 0;
    }
    mmv3_hfr = (Mmv3HfrOptions){0};
    invalid_options = 0;
}

int mmv3_hfr_apply(int netplay, int has_title_gates) {
    if (invalid_options || (netplay && mmv3_hfr.mode != MMV3_HFR_OFF)) {
        fprintf(stderr, "High Frame Rate: invalid options or offline mod in netplay.\n");
        return 0;
    }
    if (mmv3_hfr.mode == MMV3_HFR_OFF) return 1;
    if (mmv3_hfr.mode >= MMV3_HFR_ALL) {
        /* Keep the PAL device clock unchanged. Two overlay signatures and
         * the race loop's entry/exit marker gate the extra CPU budget. */
        if (has_title_gates || psx_guest_cycle_scale_config() != 1) {
            fprintf(stderr, "High Frame Rate: incompatible guest timing settings.\n");
            return 0;
        }
        if (!psx_guest_cycle_scale_ram_gate_add(0x8002cbf0, 4, UINT32_MAX, 0x00131400) ||
            !psx_guest_cycle_scale_ram_gate_add(0x8004587c, 4, UINT32_MAX, 0x3c01800d) ||
            !psx_guest_cycle_scale_ram_gate_add(0x80013a50, 4, UINT32_MAX, 0x80010000)) {
            /* No prior gate was active. Undo even a partially installed set. */
            psx_guest_cycle_scale_ram_gate_clear();
            fprintf(stderr, "High Frame Rate: could not configure race timing.\n");
            return 0;
        }
        prior_batch = g_psx_gcs_batch;
        timing_owned = 1;
        g_psx_gcs_batch = 1;
        psx_guest_cycle_scale_set(2);
    }
    fprintf(stdout, "High Frame Rate: mode=%d races=%d menus=%d target=%d\n",
            mmv3_hfr.mode, mmv3_hfr.races, mmv3_hfr.menus, 50 * mmv3_hfr.multiple);
    return 1;
}

PSX_MOD_CONSTRUCTOR(mmv3_hfr_register) {
    psx_mod_register_activation_plugin(MMV3_HFR_PACKAGE, hfr_activate);
}
