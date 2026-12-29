/* Use one list per interval in the game's draw order. For newly visible faces, also use the
 * GTE projection from the frame where the face was back-facing. */
static float hd_face_data[HD_FACES * 2][7][4];

// Use the same edge filtering in every phase. One working surface suffices at any multiplier.
enum { HD_MESH_WIDTH = 1920, HD_MESH_HEIGHT = 1536 };

static void hd_init_mesh_texture(void) {
    hd_menu_texture(hd.mesh_texture, GL_RGBA8, HD_MESH_WIDTH, HD_MESH_HEIGHT, GL_RGBA,
                    GL_UNSIGNED_BYTE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
}

#include "face_pairs.inc"

static void hd_prepare_faces(int slot, GLuint a, GLuint b, int n, HdVolume v, int layers_2d) {
    GLuint g = hd.volumes;
    p_glUseProgram(g);
    hd_bind_texture(g, 0, "previous_frame", a);
    hd_bind_texture(g, 1, "next_frame", b);
    hd_bind_texture(g, 2, "vram", hd.layer_textures[0]);
    // Only this pass samples VRAM. Menu-only pairs need no upload.
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VRAM_W, VRAM_H, PSXGL_RED_INTEGER,
                    GL_UNSIGNED_SHORT, hd_scene_slots[slot].pixels);
    hd_bind_texture(g, 6, "faces", hd.faces);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 7, n, GL_RGBA, GL_FLOAT, hd_face_data);
    hd_bind_texture(g, 7, "support", hd_trophy_slots[slot].tex);
    hd_bind_texture(g, 8, "mesh_texture", 0);
    p_glUniform1i(p_glGetUniformLocation(g, "layers_2d"), layers_2d);
    p_glUniform1f(p_glGetUniformLocation(g, "support_x"),
                  hd_scene_slots[slot].scene_data.box_support ? .5f : 0.f);
    p_glUniform4f(p_glGetUniformLocation(g, "bounds"), v.left - 2, v.top - 2, v.right + 2,
                  v.bottom + 2);
}

static int hd_draw_faces(const HdScene *p, int n, float phase, int layers_2d) {
    GLuint g = hd.volumes;
    p_glUseProgram(g);
    hd_bind_texture(g, 8, "mesh_texture", 0);
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                             hd.mesh_texture, 0);
    if (p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) != PSXGL_FRAMEBUFFER_COMPLETE) {
        p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
        return 0;
    }
    glViewport(0, 0, HD_MESH_WIDTH, HD_MESH_HEIGHT);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    p_glUniform1f(p_glGetUniformLocation(g, "phase"), phase);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_CULL_FACE);
    glFrontFace(GL_CW);
    glDrawArrays(GL_TRIANGLES, 0, n * 3);
    glFrontFace(GL_CCW);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glClearColor(0, 0, 0, 1);
    glViewport(p->lx, p->ly, p->lw, p->lh);
    if (!layers_2d) {
        glClear(GL_COLOR_BUFFER_BIT);
    }
    hd_bind_texture(g, 8, "mesh_texture", hd.mesh_texture);
    p_glUniform1i(p_glGetUniformLocation(g, "pass_index"), 0);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    return 1;
}
