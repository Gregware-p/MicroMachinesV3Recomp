/* Disc-free check of the real admission policy with a controlled GL timeline. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "timing.inc"

typedef unsigned GLuint, GLenum, GLbitfield;
typedef int GLint;
typedef uint64_t GLuint64;
#define APIENTRY
#define GL_TIMESTAMP 0x8E28
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#define GL_QUERY_RESULT 0x8866
#define PT_SYNC_GPU_COMMANDS_COMPLETE 0x9117

static struct { HdClock clock; uint32_t pal; int multiple; } hd;
static uint64_t now = 1000000000, audio, waiting;
static uint64_t rt_now_ns(void) { return now; }
static void SDL_DelayPrecise(uint64_t ns) { now += ns; }
static uint64_t mmv3_hfr_audio_until(void) { return audio; }
static uint64_t mmv3_hfr_wait_since(void) { return waiting; }
static uint64_t swap_cost = 100;
static void gl_window_swap(void) { now += swap_cost; }

static unsigned ids, issued, ready, probes, deleted, results;
static int bits = 64;
static unsigned polls;
static GLenum signal = 0x911B; /* GL_TIMEOUT_EXPIRED */
static void gen(int n, GLuint *id) { while (n--) *id++ = ++ids; }
static void release(int n, const GLuint *id) { assert(n == 2 && id[0] && id[1]); }
static void counter(GLuint id, GLenum target) { assert(id && target == GL_TIMESTAMP); ++issued; }
static void available(GLuint id, GLenum key, GLint *value) {
    assert(id && key == GL_QUERY_RESULT_AVAILABLE);
    *value = ready != 0;
}
static void result(GLuint id, GLenum key, GLuint64 *value) {
    assert(ready && key == GL_QUERY_RESULT);
    *value = id;
    if (!(++results % 2)) --ready;
}
static void *fence(GLenum condition, GLbitfield flags) {
    assert(condition == PT_SYNC_GPU_COMMANDS_COMPLETE && !flags && probes == deleted);
    ++probes;
    return &probes;
}
static void discard(void *handle) {
    assert(handle == &probes && probes == deleted + 1);
    ++deleted;
}
static GLenum poll(void *handle, GLbitfield flags, uint64_t timeout) {
    assert(handle == &probes && !flags && !timeout);
    ++polls;
    return signal;
}
static void width(GLenum target, GLenum key, GLint *value) {
    assert(target == GL_TIMESTAMP && key == 0x8864);
    *value = bits;
}
static void (*SDL_GL_GetProcAddress(const char *name))(void) {
    if (!strcmp(name, "glGetQueryiv")) return (void (*)(void))width;
    assert(!strcmp(name, "glClientWaitSync"));
    return (void (*)(void))poll;
}
static void (*p_glGenQueries)(int, GLuint *) = gen;
static void (*p_glDeleteQueries)(int, const GLuint *) = release;
static void (*p_glQueryCounter)(GLuint, GLenum) = counter;
static void (*p_glGetQueryObjectiv)(GLuint, GLenum, GLint *) = available;
static void (*p_glGetQueryObjectui64v)(GLuint, GLenum, GLuint64 *) = result;
static void *(*p_glFenceSync)(GLenum, GLbitfield) = fence;
static void (*p_glDeleteSync)(void *) = discard;
#include "pacing.inc"

static void frame(void) {
    hd_timer_begin(HD_NATIVE);
    hd_timer_end(HD_NATIVE);
    hd_swap(HD_SWAP_NATIVE);
    now += HD_FIELD_NS;
    ++hd.pal;
}

static void congest(void) {
    hd_pacing_init();
    hd_pacing_reset();
    assert(pace.timing);
    pace.read = pace.write = UINT32_MAX - 3;
    for (int i = 0; i < 2 * HD_QUERY_COUNT; ++i) frame();
    assert(pace.probe && pace.write - pace.read == HD_QUERY_COUNT);
    assert(!hd_begin_interval(1, 0));
}

// PAL arrivals are independent of the previous swap's return time.
static void check_cpu_pacing(void) {
    const uint64_t field = HD_FIELD_NS;
    hd_pacing_reset();
    hd.pal = 1;
    pace.swap = swap_cost = 3110000;
    pace.timeline.anchor = now - field;
    pace.timeline.last_swap = pace.timeline.paced_target = now - 19960000;
    // The old cap really is too short. Keep it for this pair.
    assert(!hd_begin_interval(1, 0));
    assert(pace.interval.end - now < hd_reserve());
    hd_swap(HD_SWAP_NATIVE);
    assert(!pace.timeline.paced_target);
    now = pace.timeline.last_swap + field;

    // No query bits, no change in producer speed, no timer reset. Recover
    // immediately and keep the same lead even once it exceeds field / 16.
    for (int i = 0; i < 120; ++i) {
        uint64_t arrival = now;
        ++hd.pal;
        assert(hd_begin_interval(1, 0));
        uint64_t due = pace.interval.first;
        assert(hd_admit(due, 0) && hd_admit(due, 1));
        hd_wait_until(due - pace.timeline.lead);
        hd_swap(HD_SWAP_EXTRA);
        hd_wait_until(pace.interval.native_at);
        hd_swap(HD_SWAP_NATIVE);
        assert(pace.timeline.paced_target == due + pace.interval.step);
        assert(now <= arrival + field);
        now = arrival + field;
    }
    // A flushed pose that missed its deadline does not arm the cap.
    ++hd.pal;
    assert(hd_begin_interval(1, 0));
    now = pace.interval.end;
    assert(!hd_admit(pace.interval.first, 1));
    hd_swap(HD_SWAP_NATIVE);
    assert(!pace.timeline.paced_target);
    assert(pace.timeline.last_swap + swap_cost == now);

    now += 505000000;
    ++hd.pal;
    assert(hd_begin_interval(1, 0) && pace.timeline.anchor == now);
    hd_swap(HD_SWAP_EXTRA);
    audio = now + 1;
    assert(hd_pressure(now));
    hd_swap(HD_SWAP_NATIVE);
    assert(!pace.timeline.paced_target && !hd.clock.next_ns);
    audio = 0;
    swap_cost = 100;
    hd.clock = (HdClock){0};
}

int main(void) {
    hd.multiple = 2;
    bits = 0;
    hd_pacing_init();
    assert(!pace.timing && !ids);
    check_cpu_pacing();
    hd_pacing_close();
    bits = 64;

    congest();
    unsigned count = issued;
    for (int i = 0; i < 20; ++i) {
        hd_poll_timers();
        frame();
        assert(pace.timing && pace.probe && issued == count && results == 0);
    }
    unsigned before = polls;
    for (int i = 0; i < 10; ++i) assert(!hd_admit(now, 0));
    assert(polls == before);
    signal = 0x911A; /* GL_ALREADY_SIGNALED */
    hd_poll_timers();
    assert(!pace.timing && pace.read == pace.write && probes == deleted);
    assert(hd_begin_interval(1, 0) && hd_admit(pace.interval.first, 0));
    hd_wait_until(pace.interval.first);
    assert(hd_admit(pace.interval.first, 1));
    frame();
    assert(issued == count);
    audio = now + 1;
    assert(!hd_begin_interval(1, 0));
    audio = 0;
    waiting = now - HD_FIELD_NS;
    assert(!hd_begin_interval(1, 0));
    waiting = 0;
    hd_pacing_close();

    // Healthy results catch up before the fence. Keep timing enabled.
    congest();
    ready = HD_QUERY_COUNT;
    hd_poll_timers();
    assert(pace.timing && !pace.probe && pace.read == pace.write);
    hd_pacing_close();

    // Retire only evidence older than the fence, including across wrap.
    hd_pacing_init();
    pace.write = pace.read = UINT32_MAX - 3;
    for (int i = 0; i < HD_QUERY_LIMIT; ++i) frame();
    for (int i = 0; i < HD_PROBE_FRAMES; ++i) {
        if (i) { ready = 1; hd_poll_timers(); }
        frame();
    }
    assert(pace.probe && pace.write - pace.probed == 1);
    ready = pace.probed - pace.read;
    hd_poll_timers();
    assert(pace.timing && pace.write - pace.read == 1 && probes == deleted);
    hd_pacing_close();

    congest();
    // Partial progress does not clear a signalled fence with older debt.
    ready = 2;
    signal = 0x911C; /* GL_CONDITION_SATISFIED */
    hd_poll_timers();
    assert(!pace.timing && !pace.probe && !pace.gpu[HD_NATIVE]);
    hd_pacing_close();

    congest();
    hd_pacing_reset();
    assert(!pace.probe && pace.timing && pace.write - pace.read == HD_QUERY_COUNT);
    hd_poll_timers();
    assert(pace.timing && probes == deleted);
    hd_pacing_close();

    congest();
    signal = 0x911D; /* GL_WAIT_FAILED */
    hd_poll_timers();
    assert(pace.timing && !pace.probe && pace.read != pace.write);
    hd_pacing_close();
    congest();
    hd_pacing_close();
    assert(probes == deleted);
    return 0;
}
