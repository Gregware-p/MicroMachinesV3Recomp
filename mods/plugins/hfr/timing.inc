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

// All timestamps are monotonic nanoseconds. The epoch follows real PAL
// fields, including holds. An overdue optional pose never moves the epoch.
typedef struct {
    uint64_t anchor, last_swap, lead;
    // Target time of the previous native picture, only after a real extra swap.
    uint64_t paced_target;
    uint32_t field;
    unsigned recovery;
} HdTimeline;

typedef struct {
    uint64_t first, step, end, native_at;
    int phases;
} HdInterval;

static uint64_t hd_later(uint64_t a, uint64_t b) { return a > b ? a : b; }

static HdInterval hd_interval(HdTimeline *t, HdClock *clock, uint64_t now, uint64_t start,
                              uint32_t field, int multiple, int duration, uint64_t swap) {
    const uint64_t period = HD_FIELD_NS;
    const uint64_t step = period / multiple;
    const int phases = duration * multiple;
    const uint32_t elapsed = field - t->field;
    if (!t->anchor || elapsed > 2 || now > t->anchor + 8 * period ||
        t->anchor > now + 2 * period) {
        t->anchor = now;
        t->paced_target = 0;
        t->lead = 0;
    } else {
        t->anchor += elapsed * period;
    }
    t->field = field;
    // Smooth, then cap compensation. Keep time for the real frame even
    // on the first interval after a stall or a change in driver latency.
    const uint64_t cap = step / 2;
    const uint64_t goal = swap < cap ? swap : cap;
    t->lead = (7 * t->lead + goal) / 8;
    if (t->lead > cap) t->lead = cap;
    // A two-field menu pair needs both fields. Keep the same fixed grace
    // and the original PAL anchor so late work cannot extend the deadline.
    uint64_t end = t->anchor + duration * period + period / 4;
    // Drop this expired pair. A persistent phase shift must not also
    // invalidate every subsequent pair arriving at the PAL rate.
    if (now >= end) t->anchor = 0;
    // An immediate native fallback is not a pacing reference. Reusing it
    // could leave less than the swap cost on every subsequent field.
    // Bound a paced pair in target time: last_swap is an entry timestamp
    // and using it here would subtract the swap lead a second time.
    if (t->paced_target && elapsed == (uint32_t)duration) {
        uint64_t limit = t->paced_target + duration * period + period / 16;
        if (end > limit) end = limit;
    }
    uint64_t last = start + (phases - 1) * step;
    if (last > end) {
        last = end;
        clock->next_ns = end + step;
    }
    // A short monotonic clock uptime or a late two-field interval can
    // put the first optional slot before zero. Fall back to the original.
    uint64_t span = (phases - 1) * step;
    if (last < span + t->lead || now >= end) {
        clock->next_ns = 0;
        return (HdInterval){0};
    }
    return (HdInterval){last - span, step, end, last - t->lead, phases};
}

static int hd_slot_fits(uint64_t now, uint64_t due, const HdTimeline *t,
                        const HdInterval *p, uint64_t work, uint64_t reserve) {
    if (now >= due + p->step * 3 / 4 || due < t->last_swap + p->step / 4) return 0;
    return hd_later(now + work, due - t->lead) + reserve < p->end;
}
