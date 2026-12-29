// The two 72 x 61 Player Share frames are drawn before the pad and its
// instructions. Follow the actual rectangles, including a clipped left edge.
static int hd_share_top(const HdScene *s) {
    int top = 256;
    for (int i = 0; i < s->n; ++i) {
        HdRect r = s->rect[i];
        if (r.cx == 832 && r.cy == 2 && r.h == 12 && r.y >= 128 && r.y < top)
            top = r.y;
    }
    return top;
}

static int hd_share_panels(const HdScene *a, const HdScene *b) {
    if (a->share_count > 2 || b->share_count > 2 ||
        (a->share_count && b->share_count && a->share_y != b->share_y)) return 0;
    int top = b->share_count ? b->share_y : a->share_y;
    int first = hd_share_top(a), last = hd_share_top(b);
    if (abs(first - last) > 24) return 0;
    int count = 1, changed = first != last;
    HdRect screen = {.w = 320, .h = 256};
    hd_add_draw(0, screen, screen, HD_MODE_SHARE_BASE, 1);
    // The rightmost frame arrives first. Pair from that edge so a second
    // frame entering from the left cannot take the first one's place.
    for (int i = 0; i < a->share_count || i < b->share_count; ++i) {
        int x = i < a->share_count ? a->share_x[i] : -72;
        int y = i < b->share_count ? b->share_x[i] : -72;
        if (abs(x - y) > 32) return 0;
        changed |= x != y;
        HdRect r = {.x = x, .y = top, .w = 72, .h = 61}, s = r;
        s.x = y;
        hd_add_draw(count++, r, s, HD_MODE_SHARE_CARD, y >= x);
    }
    // The two instruction columns and all twelve leaders use one vertical
    // displacement. Take the endpoint with the largest visible area.
    if (first < 256 || last < 256) {
        HdRect r = {.x = 28, .y = first - 1, .w = 264, .h = 60}, s = r;
        s.y = last - 1;
        hd_add_draw(count++, r, s, HD_MODE_SHARE_HINT, last <= first);
    }
    return changed ? count : 0;
}

static int hd_share_pair(const HdScene *a, const HdScene *b) {
    return a->model_type == HD_PAD_SHARING && b->model_type == HD_PAD_SHARING &&
           a->faces && b->faces && a->lx == b->lx && a->ly == b->ly &&
           a->lw == b->lw && a->lh == b->lh;
}

// While the pad is stationary there is no 3D pass. Reuse its 1920x1536
// scratch texture for the clean and preceding pre-model strips, side by
// side. The source page uses three samples per PAL pixel. Include padding
// around every legal card row [73, 141), including the filtering taps.
static int hd_share_strip(int slot, int previous) {
    GLuint page = hd_trophy_slots[slot].tex;
    if (!page || hd_trophy_slots[slot].w != 1920 || hd_trophy_slots[slot].h != 768)
        return 0;
    p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, page, 0);
    int ok = p_glCheckFramebufferStatus(PSXGL_READ_FRAMEBUFFER) == PSXGL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        glBindTexture(GL_TEXTURE_2D, hd.mesh_texture);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, previous ? 960 : 0, 216, 0, 216, 960, 216);
    }
    p_glFramebufferTexture2D(PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, s_pts_tex[slot], 0);
    return ok && glGetError() == GL_NO_ERROR;
}

static int hd_share_build(const HdScene *a, const HdScene *b, int slot, int stationary) {
    if (!stationary || !hd_share_pair(a, b)) {
        hd.share_ready = 0;
        return 0;
    }
    if (!b->share_count && hd_share_top(b) == 256 && !a->share_count &&
        hd_share_top(a) == 256) {
        if (!hd.share_ready && b->faces == a->faces && hd_osd_read_game(slot)) {
            glBindTexture(GL_TEXTURE_2D, hd.layer_textures[4]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, hd.width, hd.height);
            hd_osd_read_composite(slot);
            hd.share_ready = hd_share_strip(slot, 0);
        }
        return 0;
    }
    if (!hd.share_ready || (a->share_count && !hd.share_previous)) return 0;
    return hd_share_panels(a, b);
}

static void hd_share_upload(int slot, int count, GLuint a, GLuint b) {
    hd_upload_draws(slot, count, a, b);
    hd_bind_texture(hd.menu, 5, "background", hd.layer_textures[4]);
    hd_bind_texture(hd.menu, 6, "share_history", hd.mesh_texture);
    hd_bind_texture(hd.menu, 7, "share_end", hd_trophy_slots[slot].tex);
}
