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
#include "timing.inc"

static void check_pal_clock(void) {
    HdClock clock = {0};
    uint64_t start = hd_schedule(&clock, 0, 1, 0);
    for (uint64_t i = 1; i <= 10000; ++i) {
        uint64_t expected = start + i * UINT64_C(20101775);
        assert(hd_schedule(&clock, expected, 1, 0) == expected);
    }
    const uint64_t resume = clock.next_ns + 100000000;
    assert(hd_schedule(&clock, resume, 1, 0) == resume + 2000000);
}

#include "upload.inc"

static void check_partial_upload(void) {
    uint16_t src[2 * 1024], dst[2 * 1024] = {0};
    for (int i = 0; i < 2048; ++i) src[i] = (uint16_t)(i + 1);
    // A wrapped row, followed by only two of the three pixels in row 2.
    hd_copy_prefix(dst, src, 1, 1023, 1, 3, 2, 2, 1);
    for (int i = 0; i < 2048; ++i) {
        int copied = i == 2047 || i == 1024 || i == 1025 || i == 1023 || i == 0;
        assert(dst[i] == (copied ? src[i] : 0));
    }
    memset(dst, 0, sizeof dst);
    hd_copy_prefix(dst, src, 1, 512, 0, 1024, 2, 0, 2);
    assert(!memcmp(dst, src, sizeof dst));

    // Empty prefix, counter wrap, horizontal wrap and an odd final pixel.
    memset(dst, 0, sizeof dst);
    HdUpload u = {UINT64_MAX - 1, 1023, 1, 5, 1};
    hd_merge_upload(&u, u.start, dst, src, 1);
    assert(!dst[2047]);
    assert(!hd_upload_complete(&u, 0));
    hd_merge_upload(&u, 0, dst, src, 1);
    assert(dst[2047] == src[2047] && dst[1024] == src[1024]);
    assert(dst[1025] == src[1025] && dst[1026] == src[1026] && !dst[1027]);
    assert(hd_upload_complete(&u, 1));
    hd_merge_upload(&u, 1, dst, src, 1);
    assert(dst[1027] == src[1027] && !dst[1028]);

    // Two words cross both the last column and the last scan line.
    memset(dst, 0, sizeof dst);
    HdUpload rows = {20, 1023, 1, 3, 2};
    hd_merge_upload(&rows, 22, dst, src, 1);
    for (int i = 0; i < 2048; ++i) {
        int copied = i == 2047 || i == 1024 || i == 1025 || i == 1023;
        assert(dst[i] == (copied ? src[i] : 0));
    }
    assert(!hd_upload_complete(&rows, 22) && hd_upload_complete(&rows, 23));
}

static void check_native_priority(void) {
    const uint64_t field = HD_FIELD_NS;
    for (int n = 2; n <= MMV3_HFR_MAX_MULTIPLE; ++n) {
        HdTimeline t = {0};
        HdClock clock = {0};
        uint64_t now = 10 * field;
        uint64_t start = hd_schedule(&clock, now, 1, 0);
        HdInterval p = hd_interval(&t, &clock, now, start, UINT32_MAX, n, 1, field);
        assert(t.lead <= p.step / 2 && p.phases == n);
        assert(p.first + (n - 1) * p.step == p.native_at + t.lead);
        assert(p.native_at <= p.end);
        assert(hd_slot_fits(now, p.first, &t, &p, 0, 0));
        assert(hd_slot_fits(now, p.first, &t, &p, p.step / 4, p.step / 4));
        assert(!hd_slot_fits(now, p.first, &t, &p, 2 * field, p.step / 4));
        assert(!hd_slot_fits(now, p.first, &t, &p, 0, 2 * field));
        assert(!hd_slot_fits(p.first + p.step, p.first, &t, &p, 0, 0));

        // Field counter wrap, then a two-field animation and an old queue.
        now += field;
        p = hd_interval(&t, &clock, now, now, 0, n, 1, 0);
        assert(t.anchor == now);
        now += 2 * field;
        p = hd_interval(&t, &clock, now, now, 2, n, 2, 0);
        assert(p.phases == 2 * n && p.native_at <= p.end);
        // A phase count alone does not prove that the first poses are
        // still usable. Walk an on-time pair with nonzero rendering costs.
        assert(p.first == now && p.end == t.anchor + 2 * field + field / 4);
        for (int i = 0; i < p.phases - 1; ++i) {
            uint64_t due = p.first + i * p.step;
            assert(hd_slot_fits(due, due, &t, &p, p.step / 4, p.step / 4));
            t.last_swap = due;
        }
        // A two-field pair following a one-field pair can arrive after
        // a gap. Its deadline must also respect the previous native swap.
        HdTimeline mixed = {.anchor = now - 2 * field, .field = 0,
                            .last_swap = now - field, .paced_target = now - field};
        HdClock next = {0};
        p = hd_interval(&mixed, &next, now, now, 2, n, 2, 0);
        assert(p.phases == 2 * n && p.native_at > now);
        assert(p.end == mixed.last_swap + 2 * field + field / 16 && p.native_at <= p.end);
        now += 3 * field;
        p = hd_interval(&t, &clock, now, now, 3, n, 1, 0);
        assert(!p.phases && !p.native_at && !clock.next_ns);
        // A shift shorter than the eight-field reset threshold can
        // persist indefinitely. Never reschedule the expired pair itself.
        now += field;
        p = hd_interval(&t, &clock, now, now, 4, n, 1, field / 8);
        assert(p.phases == n && t.anchor == now && p.end == now + field + field / 4);
        t.last_swap = now;
        assert(!hd_slot_fits(now, now, &t, &p, 0, 0));
    }
}

int main(void) {
    check_pal_clock();
    check_native_priority();
    check_partial_upload();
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
