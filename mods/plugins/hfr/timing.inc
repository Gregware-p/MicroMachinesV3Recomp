// The presenter schedules video swaps in nanoseconds. It never reads the game clock.
#include "psx_video_timing.h"

/* Match the engine's PAL field period. The menu labels use nominal 50 Hz.
 * Only the presentation thread uses this constant. No guest clock writes. */
enum {
    HD_HZ = 50,
    HD_FIELD_NS =
        (UINT64_C(1000000000) * PSX_VBLANK_CYCLES_PAL + PSX_BOARD_CPU_HZ / 2) / PSX_BOARD_CPU_HZ
};

typedef struct {
    uint64_t next_ns, lag_ns;
} HdClock;

static uint64_t hd_schedule(HdClock *h, uint64_t now, int duration, int reserve) {
    // Reset the presentation timeline on a stall or a scene change.
    const uint64_t field_ns = HD_FIELD_NS;
    if (!h->next_ns || now > h->next_ns + field_ns || h->next_ns > now + field_ns) {
        h->next_ns = now + 2000000;
        h->lag_ns = 0;
    } else if (now > h->next_ns) {
        // A late source frame must not cause simultaneous swaps. Recover the delay as the
        // queue fills.
        h->lag_ns += now - h->next_ns;
        // Accumulate small delays across draws, with a cap to discard stale lag after a pause.
        if (h->lag_ns > 6 * field_ns) {
            h->lag_ns = 6 * field_ns;
        }
        h->next_ns = now;
    } else if (h->lag_ns && h->next_ns > now + 3000000) {
        // Recover up to 4% per field when frames arrive early again. Never add a simulation
        // step.
        uint64_t limit = h->lag_ns > field_ns ? 800000 : 400000;
        uint64_t catch_up = h->lag_ns < limit ? h->lag_ns : limit;
        h->next_ns -= catch_up;
        h->lag_ns -= catch_up;
    }
    uint64_t start_ns = h->next_ns;
    if (reserve) {
        // Buffer one frame on entry to avoid a 30 ms wait mid-lap when the game delivers two
        // steps together.
        start_ns += field_ns;
        h->lag_ns = 0;
    }
    h->next_ns = start_ns + duration * field_ns;
    return start_ns;
}
