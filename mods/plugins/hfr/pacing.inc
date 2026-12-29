// Presentation context only. Timer queries are optional. There is no wait
// for a result, no per-frame allocation and no query reuse while outstanding.
enum { HD_PREPARE, HD_DRAW, HD_NATIVE, HD_QUERY_COUNT = 8 };
typedef struct {
    GLuint id[2];
    int kind;
    unsigned epoch;
} HdTimer;

static struct {
    HdTimeline timeline;
    HdInterval interval;
    HdTimer timers[HD_QUERY_COUNT];
    unsigned read, write, epoch;
    uint64_t cpu[3], gpu[3], swap, started;
    int timing, open;
} pace;

static void hd_pacing_init(void) {
    if (!p_glGenQueries || !p_glDeleteQueries || !p_glQueryCounter ||
        !p_glGetQueryObjectiv || !p_glGetQueryObjectui64v) return;
    for (int i = 0; i < HD_QUERY_COUNT; ++i) {
        GLuint *id = pace.timers[i].id;
        p_glGenQueries(2, id);
        if (!id[0] || !id[1]) return;
    }
    pace.timing = 1;
}

static void hd_pacing_close(void) {
    for (int i = 0; i < HD_QUERY_COUNT; ++i) {
        GLuint *id = pace.timers[i].id;
        if (id[0] || id[1]) p_glDeleteQueries(2, id);
    }
    memset(&pace, 0, sizeof pace);
}

static void hd_pacing_reset(void) {
    // Outstanding GPU work still occupies the queue, but its timings
    // belong to the previous window or savestate.
    ++pace.epoch;
    pace.timeline = (HdTimeline){0};
    pace.swap = HD_FIELD_NS / 128;
    for (int i = 0; i < 3; ++i) {
        pace.cpu[i] = HD_FIELD_NS / 64;
        pace.gpu[i] = 0;
    }
}

static void hd_measure(uint64_t *estimate, uint64_t sample) {
    // A driver hiccup must age out even when all optional work is skipped.
    if (sample > HD_FIELD_NS) sample = HD_FIELD_NS;
    *estimate = hd_later(sample, *estimate - *estimate / 16);
}

static void hd_timer_begin(int kind) {
    pace.started = rt_now_ns();
    if (!pace.timing || pace.write - pace.read >= HD_QUERY_COUNT) return;
    HdTimer *q = &pace.timers[pace.write % HD_QUERY_COUNT];
    q->kind = kind;
    q->epoch = pace.epoch;
    p_glQueryCounter(q->id[0], GL_TIMESTAMP);
    pace.open = 1;
}

static void hd_timer_end(int kind) {
    if (pace.open) {
        HdTimer *q = &pace.timers[pace.write % HD_QUERY_COUNT];
        p_glQueryCounter(q->id[1], GL_TIMESTAMP);
        ++pace.write;
        pace.open = 0;
    }
    hd_measure(&pace.cpu[kind], rt_now_ns() - pace.started);
}

static void hd_poll_timers(void) {
    while (pace.read != pace.write) {
        HdTimer *q = &pace.timers[pace.read % HD_QUERY_COUNT];
        GLint ready = 0;
        p_glGetQueryObjectiv(q->id[1], GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) break;
        ++pace.read;
        if (q->epoch != pace.epoch) continue;
        GLuint64 a = 0, b = 0;
        p_glGetQueryObjectui64v(q->id[0], GL_QUERY_RESULT, &a);
        p_glGetQueryObjectui64v(q->id[1], GL_QUERY_RESULT, &b);
        if (b >= a) hd_measure(&pace.gpu[q->kind], b - a);
    }
}

static int hd_pressure(uint64_t now) {
    uint64_t waiting = mmv3_hfr_wait_since();
    if (now >= mmv3_hfr_audio_until() &&
        (!waiting || now <= waiting + HD_FIELD_NS * 3 / 4)) return 0;
    pace.timeline.recovery = 7;
    pace.interval.native_at = 0;
    hd.clock.next_ns = 0;
    return 1;
}

static void hd_wait_until(uint64_t target) {
    for (;;) {
        uint64_t now = rt_now_ns();
        if (now >= target || hd_pressure(now)) return;
        uint64_t delay = target - now;
        // Avoid sleeping through a new low-water signal.
        if (delay > HD_FIELD_NS / 16) delay = HD_FIELD_NS / 16;
        SDL_DelayPrecise(delay);
    }
}

static void hd_swap(void) {
    pace.timeline.last_swap = rt_now_ns();
    gl_window_swap();
    hd_measure(&pace.swap, rt_now_ns() - pace.timeline.last_swap);
}

static uint64_t hd_reserve(void) {
    return hd_later(pace.cpu[HD_NATIVE], pace.gpu[HD_NATIVE]) +
           pace.swap + HD_FIELD_NS / 128;
}

static int hd_begin_interval(int duration, int reserve) {
    uint64_t now = rt_now_ns();
    if (hd_pressure(now)) return 0;
    if (pace.timeline.recovery && --pace.timeline.recovery > 3) {
        hd.clock.next_ns = 0;
        return 0;
    }
    for (int i = HD_PREPARE; i <= HD_DRAW; ++i) {
        pace.cpu[i] -= pace.cpu[i] / 32;
        pace.gpu[i] -= pace.gpu[i] / 32;
    }
    uint64_t start = hd_schedule(&hd.clock, now, duration, reserve);
    pace.interval = hd_interval(&pace.timeline, &hd.clock, now, start,
                                hd.pal, hd.multiple, duration, pace.swap);
    // The native deadline starts before optional setup, even if computing
    // flow or generating masks takes an entire field.
    uint64_t setup = hd_later(pace.cpu[HD_PREPARE], pace.gpu[HD_PREPARE]);
    return pace.interval.phases && pace.write - pace.read < HD_QUERY_COUNT - 2 &&
           now + setup + hd_reserve() < pace.interval.end;
}

static int hd_admit(uint64_t due, int submitted) {
    hd_poll_timers();
    // Keep room for the native blit and the next pair. Count pending
    // work even when an epoch change invalidated the old measurements.
    if (pace.write - pace.read >= HD_QUERY_COUNT - 2) return 0;
    uint64_t debt = 0;
    for (unsigned i = pace.read; i != pace.write; ++i) {
        int kind = pace.timers[i % HD_QUERY_COUNT].kind;
        debt += hd_later(pace.gpu[kind], HD_FIELD_NS / 128);
    }
    uint64_t draw = submitted ? 0 : hd_later(pace.cpu[HD_DRAW], pace.gpu[HD_DRAW]);
    return hd_slot_fits(rt_now_ns(), due, &pace.timeline, &pace.interval,
                        hd_later(debt, draw), hd_reserve());
}
