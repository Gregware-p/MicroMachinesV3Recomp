/* Disc-free checks for the presentation slot ownership and GL call order. */
#include <assert.h>
#include <string.h>
#include <stdint.h>

typedef struct { int point; } HdPose;
typedef unsigned GLuint;
typedef int GLint;
enum {
    PT_MAX_SLOTS = 2, OVERLAY_COUNT = TEST_OVERLAY_COUNT,
    PSXGL_READ_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, PSXGL_FRAMEBUFFER_COMPLETE,
    GL_TEXTURE_2D, GL_RGBA, GL_UNSIGNED_BYTE, GL_COLOR_BUFFER_BIT, GL_NEAREST
};

static int current, copies, blits, released, incomplete;
static GLuint texture, attachment, read_fbo = 8;
static const GLuint s_osd_tex = 3, s_pt_format = 4;
static const GLuint s_pts_fbo[] = {5, 6}, s_pts_tex[] = {7, 8};
static int s_pts_w[] = {64, 64}, s_pts_h[] = {48, 48};
static unsigned s_pts_gen[] = {1, 1};

static int pt_current(void) { return current; }
static void glDeleteTextures(int n, GLuint *t) {
    assert(n == 1 && *t);
    ++released;
}

#define make_tex(format, w, h, fmt, type) (texture = s_pt_format + 10 + current)
#define glBindTexture(target, id) (texture = (id))
#define glGetIntegerv(key, p) (*(p) = (GLint)read_fbo)
#define p_glBindFramebuffer_raw(target, id) (read_fbo = (id))
#define p_glFramebufferTexture2D(target, attachment_point, type, id, level) (attachment = (id))
#define p_glCheckFramebufferStatus(target) (incomplete ? 0 : PSXGL_FRAMEBUFFER_COMPLETE)
#define glCopyTexSubImage2D(target, level, dx, dy, x, y, w, h) \
    do { assert(read_fbo == s_pts_fbo[current] && texture != s_osd_tex); ++copies; } while (0)
#define p_glBlitFramebuffer(x, y, u, v, a, b, c, d, mask, filter) \
    do { assert((x) >= 0 && (y) >= 0 && (u) <= 64 && (v) <= 48); \
         assert((x) == (a) && (y) == (b) && (u) == (c) && (v) == (d)); ++blits; } while (0)

#include "osd.inc"

int main(void) {
    int32_t w[OVERLAY_COUNT] = {0}, h[OVERLAY_COUNT] = {0};
    const int last = OVERLAY_COUNT - 1, mask = 1 << last;
    w[last] = 12;
    h[last] = 3;
    assert(hd_command_size(32, sizeof(HdPose), mask, w, h) == 32 + sizeof(HdPose) + 144);
    assert(!hd_command_size(32, 0, mask << 1, w, h));
    assert(!hd_command_size(UINT32_MAX, 1, 0, w, h));
    assert(!hd_command_size(32, sizeof(HdPose) + 1, 0, w, h));
    w[last] = INT32_MAX;
    assert(!hd_command_size(32, 0, mask, w, h));
    h[last] = 0;
    assert(!hd_command_size(32, 0, mask, w, h));

    current = -1;
    hd_osd_begin(current);
    hd_osd_record_rect(0, 0, 1, 1, 64, 48);
    current = 0;
    hd_osd_begin(current);
    hd_osd_record_rect(-8, 0, 4, 4, 64, 48);
    assert(!copies && hd_osd_read_game(0));
    hd_osd_record_rect(-2, 1, 8, 8, 64, 48);
    hd_osd_record_rect(4, 4, 70, 60, 64, 48);
    assert(copies == 1 && read_fbo == 8 && texture == s_osd_tex);
    current = 1;
    hd_osd_begin(current);
    assert(hd_osd_read_game(0) && attachment == hd_osd[0].game_texture);
    hd_osd_read_composite(0);
    assert(attachment == s_pts_tex[0]);
    hd_osd_blit(0);
    hd_osd_blit(1);
    assert(blits == 2);
    incomplete = 1;
    assert(!hd_osd_read_game(0) && attachment == s_pts_tex[0]);
    incomplete = 0;
    ++s_pts_gen[0];
    assert(!hd_osd_read_game(0));
    current = 0;
    hd_osd_begin(current);
    hd_osd_blit(0);
    assert(blits == 2);
    hd_osd_record_rect(0, 0, 4, 4, 64, 48);
    assert(copies == 2 && released == 1);
    hd_osd_record_rect(0, 0, 4, 4, 63, 48);
    assert(!hd_osd_read_game(0));
    hd_osd_close();
    hd_osd_close();
    assert(released == 2 && !hd_osd[0].game_texture && hd_osd_read_game(0));
    return 0;
}
