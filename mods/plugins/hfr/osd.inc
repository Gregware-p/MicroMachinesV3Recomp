/* Record and replay must count the same panels, including the optional
 * speedrun badge. Check the 32-bit command length before reserving space. */
static uint32_t hd_command_size(size_t header_size, unsigned pose, int mask,
                                const int32_t width[OVERLAY_COUNT],
                                const int32_t height[OVERLAY_COUNT]) {
    if (pose > sizeof(HdPose) || header_size > UINT32_MAX - pose ||
        ((uint32_t)mask >> OVERLAY_COUNT)) {
        return 0;
    }
    uint32_t total = (uint32_t)header_size + pose;
    for (int i = 0; i < OVERLAY_COUNT; i++) {
        if (!(mask & (1 << i))) {
            continue;
        }
        if (width[i] <= 0 || height[i] <= 0) {
            return 0;
        }
        uint64_t pixels = (uint64_t)width[i] * height[i];
        if (pixels > (UINT32_MAX - total) / 4) {
            return 0;
        }
        total += (uint32_t)pixels * 4;
    }
    return total;
}

/* The compositor owns the slot until pt_submit. The presenter then owns it until the GPU fence
 * signals. The same fences protect the textures. Temporary host bitmap pointers stay on their
 * original thread. */
typedef struct {
    int x0, y0, x1, y1;
} HdOsdRect;

typedef struct {
    GLuint game_texture;
    unsigned generation;
    int count; // -1 if this slot cannot be interpolated
    HdOsdRect zones[OVERLAY_COUNT];
} HdOsd;

static HdOsd hd_osd[PT_MAX_SLOTS];

static void hd_osd_begin(int slot) {
    if ((unsigned)slot < PT_MAX_SLOTS) hd_osd[slot].count = 0;
}

static void hd_osd_close(void) {
    for (int i = 0; i < PT_MAX_SLOTS; ++i) {
        if (hd_osd[i].game_texture) glDeleteTextures(1, &hd_osd[i].game_texture);
    }
    memset(hd_osd, 0, sizeof(hd_osd));
}

// Save the game image before drawing the first opaque panel. Keep the normal composite for
// captures and the original frame.
static void hd_osd_record_rect(int x, int y, int w, int h, int ww, int wh) {
    int slot = pt_current();
    if ((unsigned)slot >= PT_MAX_SLOTS) return;
    HdOsd *o = &hd_osd[slot];
    if (o->count < 0) return;
    if (o->count >= OVERLAY_COUNT || ww != s_pts_w[slot] || wh != s_pts_h[slot]) {
        o->count = -1;
        return;
    }
    HdOsdRect r = {x < 0 ? 0 : x, y < 0 ? 0 : y, x + w, y + h};
    if (r.x1 > ww) r.x1 = ww;
    if (r.y1 > wh) r.y1 = wh;
    if (r.x1 <= r.x0 || r.y1 <= r.y0) return;
    if (!o->count) {
        if (!o->game_texture || o->generation != s_pts_gen[slot]) {
            if (o->game_texture) glDeleteTextures(1, &o->game_texture);
            o->game_texture = make_tex(s_pt_format, ww, wh, GL_RGBA, GL_UNSIGNED_BYTE);
            o->generation = s_pts_gen[slot];
        } else {
            glBindTexture(GL_TEXTURE_2D, o->game_texture);
        }
        if (!o->game_texture) {
            glBindTexture(GL_TEXTURE_2D, s_osd_tex);
            o->count = -1;
            return;
        }
        GLint read_binding;
        glGetIntegerv(0x8CAA /* READ_FRAMEBUFFER_BINDING */, &read_binding);
        p_glBindFramebuffer_raw(PSXGL_READ_FRAMEBUFFER, s_pts_fbo[slot]);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, ww, wh);
        p_glBindFramebuffer_raw(PSXGL_READ_FRAMEBUFFER, (GLuint)read_binding);
        glBindTexture(GL_TEXTURE_2D, s_osd_tex);
    }
    o->zones[o->count++] = r;
}

// Only motion estimation and background copies use the game image without panels. The
// presenter owns the read FBO.
static void hd_osd_read_composite(int slot) {
    if (hd_osd[slot].count > 0)
        p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                 s_pts_tex[slot], 0);
}

static int hd_osd_read_game(int slot) {
    const HdOsd *o = &hd_osd[slot];
    if (o->count <= 0) return o->count == 0;
    // A resize between panels can replace the target.
    if (o->generation != s_pts_gen[slot]) return 0;
    p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             o->game_texture, 0);
    if (p_glCheckFramebufferStatus(PSXGL_READ_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE) return 1;
    hd_osd_read_composite(slot);
    return 0;
}

// Copy the final pixels exactly, even where panels overlap.
static void hd_osd_blit(int slot) {
    const HdOsd *o = &hd_osd[slot];
    for (int i = 0; i < o->count; ++i) {
        const HdOsdRect r = o->zones[i];
        p_glBlitFramebuffer(r.x0, r.y0, r.x1, r.y1, r.x0, r.y0, r.x1, r.y1, GL_COLOR_BUFFER_BIT,
                            GL_NEAREST);
    }
}
