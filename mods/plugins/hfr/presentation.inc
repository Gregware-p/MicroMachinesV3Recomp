/* Included only in the title's OpenGL renderer. The presentation thread owns both images and
 * the motion field. It never accesses game RAM or controllers. */
#include "hfr_shaders.h"
#include "timing.inc"
#include "osd.inc"

typedef struct {
    int race;
    uint32_t number, pal, generation;
    int native_preview;
} HdSource;

static HdSource hd_replay, hd_slots[PT_MAX_SLOTS];

// Emulation thread only. A deferred command carries its own timestamp and a copy of the
// projections.
static HdSource hd_current_source(void) {
    HdSource source = {.race = PSX_GCS_ACTIVE(), .pal = (uint32_t)s_frame_count};
    return source;
}

// Use one slot for the image and its metadata. The engine transfers ownership through
// pt_submit_at and the return GPU fence.
static void hd_publish(int slot) {
    if ((unsigned)slot >= PT_MAX_SLOTS) {
        return;
    }
    int deferred = rth_replaying();
    HdSource source = deferred ? hd_replay : hd_current_source();
    source.native_preview = hd_native_preview;
    source.generation = hd_generation;
    if (!deferred) {
        hd_receive_pose(&hd_current_pose, hd_pose_bytes(source.race));
    }
    hd_submit_scene(slot, source.race);
    hd_slots[slot] = source;
}

static struct {
    GLuint program, interpolation, menu, layer_textures[5], vao, fbo;
    GLuint image[2], flow[5], mipmapped;
    GLuint volumes, faces, mesh_texture, atlas;
    int duplicate, results, credits_scroll, masks, mask_width, mask_height;
    int share_ready, share_previous;
    int width, height, flow_width, flow_height, multiple, previous_scene, error, native_preview,
        map_ready, reference;
    HdClock clock;
    uint32_t pal, generation;
} hd;

static void hd_bind_texture(GLuint program, int unit, const char *name, GLuint texture);
#include "menus.inc"
#include "volumes.inc"
#include "share.inc"

static void gl_window_swap(void);
#include "pacing.inc"

static void hd_close(void) {
    hd_pacing_close();
    if (hd.program) {
        p_glDeleteProgram(hd.program);
    }
    if (hd.interpolation) {
        p_glDeleteProgram(hd.interpolation);
    }
    if (hd.menu) {
        p_glDeleteProgram(hd.menu);
    }
    if (hd.volumes) {
        p_glDeleteProgram(hd.volumes);
    }
    glDeleteTextures(1, &hd.faces);
    glDeleteTextures(1, &hd.mesh_texture);
    glDeleteTextures(5, hd.layer_textures);
    if (hd.vao) {
        p_glDeleteVertexArrays(1, &hd.vao);
    }
    if (hd.fbo) {
        p_glDeleteFramebuffers(1, &hd.fbo);
    }
    glDeleteTextures(2, hd.image);
    glDeleteTextures(5, hd.flow);
    memset(&hd, 0, sizeof hd);
    memset(&hd_previous_scene, 0, sizeof hd_previous_scene);
    memset(&hd_previous_mesh, 0, sizeof hd_previous_mesh);
}

static void hd_init(void) {
    const int n = mmv3_hfr.multiple;
    if (n < 2 || !p_glGenerateMipmap || !p_glDeleteProgram) {
        return;
    }
    const char *vs = "#version 330 core\nout vec2 uv;\n"
                     "void main(){uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);"
                     "gl_Position=vec4(uv*2.-1.,0.,1.);}";
    hd.program = build_program(vs, motion);
    hd.interpolation = build_program(vs, interpolate);
    if (!hd.program || !hd.interpolation) {
        goto fail;
    }
    p_glGenVertexArrays(1, &hd.vao);
    p_glBindVertexArray(hd.vao);
    p_glGenFramebuffers(1, &hd.fbo);
    glGenTextures(2, hd.image);
    glGenTextures(5, hd.flow);
    hd_menu_init();
    hd.volumes = build_program(vertices, volumes);
    glGenTextures(1, &hd.faces);
    glGenTextures(1, &hd.mesh_texture);
    if (!hd.menu || !hd.volumes || !hd.vao || !hd.fbo || !hd.faces || !hd.mesh_texture) {
        goto fail;
    }
    hd_init_mesh_texture();
    hd_menu_texture(hd.faces, 0x8814, 7, 2 * HD_FACES, GL_RGBA, GL_FLOAT);
    glDisable(GL_DITHER);
    if (glGetError() != GL_NO_ERROR) {
        goto fail;
    }
    hd_pacing_init();
    hd.multiple = n;
    fprintf(stdout, "High Frame Rate: OpenGL x%d (%d fps)\n", n, HD_HZ * n);
    return;
fail:
    fprintf(stderr, "High Frame Rate: OpenGL setup failed, using 50 Hz\n");
    hd_close();
}

static void hd_texture(GLuint id, int w, int h, int image) {
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F); /* CLAMP_TO_EDGE */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glTexImage2D(GL_TEXTURE_2D, 0, image ? GL_RGBA8 : 0x881A /* RGBA16F */, w, h, 0, GL_RGBA,
                 image ? GL_UNSIGNED_BYTE : GL_FLOAT, NULL);
}

static void hd_bind_texture(GLuint program, int unit, const char *name, GLuint texture) {
    p_glActiveTexture(PSXGL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, texture);
    p_glUniform1i(p_glGetUniformLocation(program, name), unit);
}

static void hd_zone(GLuint program, const float zone[4]) {
    p_glUniform4f(p_glGetUniformLocation(program, "zone"), zone[0], zone[1], zone[2], zone[3]);
}

static void hd_projection(const char *name, const HdScene *p, HdVolume v) {
    float x = p->lw / (320.f * hd.width), y = p->lh / (256.f * hd.height);
    p_glUniform4f(p_glGetUniformLocation(hd.interpolation, name),
                  (float)p->lx / hd.width + v.left * x,
                  (float)p->ly / hd.height + (256 - v.bottom) * y, (v.right - v.left) * x,
                  (v.bottom - v.top) * y);
}

static void hd_set_contours(const HdScene *a, const HdScene *b) {
    GLint axis = p_glGetUniformLocation(hd.interpolation, "axis");
    if (!b) {
        p_glUniform2f(axis, 0, 0);
        return;
    }
    float bounds[64][4];
    for (int i = 0; i < 64; i++) {
        HdSpan x = a->spans[i], y = b->spans[i];
        float dx = b->lw / (320.f * hd.width), base = (float)b->lx / hd.width;
        bounds[i][0] = base + x.left * dx;
        bounds[i][1] = base + x.right * dx;
        bounds[i][2] = base + y.left * dx;
        bounds[i][3] = base + y.right * dx;
    }
    p_glUniform4fv(p_glGetUniformLocation(hd.interpolation, "bands[0]"), 64, &bounds[0][0]);
    p_glUniform2f(axis, (float)(b->ly + b->lh) / hd.height, 64.f * hd.height / b->lh);
}

// Only motion estimation reads levels above zero. Menu layers use level
// zero even when the preceding pair used optical flow.
static void hd_mipmap(GLuint image) {
    glBindTexture(GL_TEXTURE_2D, image);
    p_glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_NEAREST);
}

static void hd_compute_flow(GLuint a, GLuint b, int w, int h, int cw, int ch, const float zone[4]) {
    p_glActiveTexture(PSXGL_TEXTURE0);
    if (hd.mipmapped != a) hd_mipmap(a);
    hd_mipmap(b);
    hd.mipmapped = b;
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
    p_glUseProgram(hd.program);
    hd_zone(hd.program, zone);
    hd_bind_texture(hd.program, 0, "previous_frame", a);
    hd_bind_texture(hd.program, 1, "next_frame", b);
    for (int level = 4; level >= 0; --level) {
        glViewport(0, 0, cw >> level, ch >> level);
        hd_bind_texture(hd.program, 2, "flow", level == 4 ? 0 : hd.flow[level + 1]);
        p_glFramebufferTexture2D(PSXGL_DRAW_FRAMEBUFFER, PSXGL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                 hd.flow[level], 0);
        if (p_glCheckFramebufferStatus(PSXGL_DRAW_FRAMEBUFFER) != PSXGL_FRAMEBUFFER_COMPLETE) {
            hd.error = 1;
            hd.clock.next_ns = 0;
            fprintf(stderr, "High Frame Rate: OpenGL target unavailable, using 50 Hz\n");
            break;
        }
        p_glUniform1i(p_glGetUniformLocation(hd.program, "level"), level);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
}

static void hd_apply_flow(GLuint a, GLuint b, const float zone[4], int overlaid, int zoom) {
    p_glUseProgram(hd.interpolation);
    hd_zone(hd.interpolation, zone);
    p_glUniform1i(p_glGetUniformLocation(hd.interpolation, "overlaid"), overlaid);
    hd_bind_texture(hd.interpolation, 0, "previous_frame", a);
    hd_bind_texture(hd.interpolation, 1, "next_frame", b);
    // Leave texture units 2 through 5 available for simultaneous 2D layers.
    hd_bind_texture(hd.interpolation, 6, "flow", hd.flow[0]);
    p_glUniform1i(p_glGetUniformLocation(hd.interpolation, "zoom"), zoom);
    hd_bind_texture(hd.interpolation, 7, "reference", hd.layer_textures[4]);
}

static int hd_resize(int w, int h) {
    // Bound fullscreen work by computing one flow field per pyramid level.
    int cw = w / 2, ch = h / 2;
    if (cw > 640) {
        ch = (int)((int64_t)ch * 640 / cw);
        cw = 640;
    }
    if (ch < 16) {
        ch = 16;
    }
    p_glActiveTexture(PSXGL_TEXTURE0);
    if (w != hd.width || h != hd.height) {
        hd.mipmapped = 0;
        hd.flow_width = cw;
        hd.flow_height = ch;
        hd.width = w;
        hd.height = h;
        hd.previous_scene = 0;
        hd_texture(hd.layer_textures[3], w, h, 2);
        hd_texture(hd.layer_textures[4], w, h, 2);
        for (int i = 0; i < 2; ++i) {
            hd_texture(hd.image[i], w, h, 1);
        }
        for (int i = 0; i < 5; ++i) {
            hd_texture(hd.flow[i], cw >> i, ch >> i, 0);
        }
        if (glGetError() != GL_NO_ERROR) {
            return 0;
        }
    }
    return 1;
}

// The presenter owns each pair for one PAL interval. Build the draw and face lists once for
// all phases.
typedef struct {
    int menu_layers, volume, faces, label_count, share_layers;
    HdVolume bounds;
    float zone[4];
} HdFramePair;

static int hd_draw_phase(const HdScene *p, const HdFramePair *pair, float phase, int scene,
                         int panel) {
    int menu_layers = pair->menu_layers;
    int faces = pair->faces;
    int label_count = pair->label_count;
    if (menu_layers) {
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        glClear(GL_COLOR_BUFFER_BIT);
        if (faces) {
            // The mesh pass uses the same unit. The sampler is already set.
            p_glActiveTexture(PSXGL_TEXTURE0 + 8);
            glBindTexture(GL_TEXTURE_2D, hd.atlas);
        }
        if (pair->share_layers) {
            p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), phase);
            hd_draw_layers(0, menu_layers);
        } else if (hd.credits_scroll) {
            float difference = .5f * ((hd.credits_scroll > 0) - phase);
            p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), difference);
            hd_draw_layers(hd.masks, 1 + p->glyph_count);
        } else {
            p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), phase);
            int map = scene == HD_WORLD_MAP;
            if (map) {
                // Unbind the previous resolve before reusing its attachment.
                p_glActiveTexture(PSXGL_TEXTURE0 + 5);
                glBindTexture(GL_TEXTURE_2D, hd.image[1]);
                p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, hd.fbo);
                glClearColor(0, 0, 0, 0);
                glClear(GL_COLOR_BUFFER_BIT);
                glClearColor(0, 0, 0, 1);
            }
            hd_draw_layers(0, menu_layers);
            if (map) {
                p_glBindFramebuffer_raw(PSXGL_DRAW_FRAMEBUFFER, 0);
                glBindTexture(GL_TEXTURE_2D, hd.layer_textures[3]);
            }
            // Keep native postprocessing outside the sweep. The map also
            // needs an opaque foundation before replacing a native pixel.
            p_glUniform1i(p_glGetUniformLocation(hd.menu, "pass_index"), map ? 5 : 4);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            p_glUniform1i(p_glGetUniformLocation(hd.menu, "pass_index"), 0);
        }
    }
    if (scene == HD_RACE || pair->volume) {
        p_glUseProgram(hd.interpolation);
        glViewport(0, 0, hd.width, hd.height);
        p_glUniform1f(p_glGetUniformLocation(hd.interpolation, "phase"), phase);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    if (panel) {
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), phase);
        hd_draw_layers(0, panel);
    }
    if (faces && !hd_draw_faces(p, faces, phase, menu_layers)) {
        hd.clock.next_ns = 0;
        hd.error = 1;
        return 0;
    }
    if (label_count) {
        // Restore the foreground on the display pixel grid. Face rendering just used texture
        // unit 8 for the mesh.
        p_glUseProgram(hd.menu);
        hd_bind_texture(hd.menu, 8, "atlas", hd.atlas);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), 0.f);
        hd_draw_layers(0, label_count);
    }
    return 1;
}

static int hd_save_background(const HdScene *p, int scene, int continuous, int w, int h) {
    // Save the final rendering of the first blank page with the same filtering and pixel
    // alignment.
    if (!continuous) {
        hd.map_ready = 0;
    }
    int collection = scene == HD_INTERFACE && p->model_type == HD_MAGNIFIER;
    if (!continuous || scene != HD_INTERFACE || (!collection && !hd_model_type(p->volume))) {
        hd.reference = 0;
    }
    if (collection) {
        // Capture the empty magnifier once it settles, before scrolling begins.
        if (hd.reference != HD_MAGNIFIER || p->lens != 72) {
            hd.reference = 0;
        }
        if (!hd.reference && p->lens == 72 && !p->small_cars[0].palette && !p->large_car.palette) {
            glBindTexture(GL_TEXTURE_2D, hd.layer_textures[4]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
            hd.reference = HD_MAGNIFIER;
        }
    } else if (scene == HD_INTERFACE && hd_model_type(p->volume)) {
        HdVolume v = p->volume;
        if (hd.reference != hd_model_type(v)) {
            hd.reference = 0;
        }
        // When the model shrinks to a point, save the page with its buttons. This separates
        // the object from the background during zoom.
        if (v.right - v.left <= 1 && v.bottom - v.top <= 1) {
            glBindTexture(GL_TEXTURE_2D, hd.layer_textures[4]);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
            hd.reference = hd_model_type(v);
        }
    }
    if (scene == HD_INTERFACE && !p->n && !hd_model_type(p->volume) && !hd.map_ready) {
        glBindTexture(GL_TEXTURE_2D, hd.layer_textures[3]);
        glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
        hd.map_ready = 1;
    }
    return collection;
}

static void hd_build_pair(HdFramePair *pair, const HdScene *p, int slot) {
    int scene = p->scene;
    pair->volume = hd_volume_region(&hd_previous_scene, p, hd.width, hd.height, pair->zone);
    int stationary = 0;
    if (hd.volumes) {
        pair->faces = hd_pair_faces(&hd_previous_scene, p, &hd_meshes[slot],
                                   &pair->bounds, &stationary);
    }
    if (p->model_type == HD_PAD_SHARING) {
        pair->share_layers = hd_share_build(&hd_previous_scene, p, slot,
                                           stationary && !pair->volume);
        if (pair->share_layers) {
            pair->menu_layers = pair->share_layers;
            return;
        }
        // The team title moves while the controller is still turning.
        // The pre-model image is the clean background under the title.
        if (p->faces && hd_previous_scene.model_type == HD_PAD_SHARING) {
            if (pair->faces && !p->share_count && hd_share_top(p) == 256) {
                hd.results = 1;
                pair->menu_layers = hd_match_draws(&hd_previous_scene, p);
            }
            return;
        }
    }
    if (pair->faces && p->model_type == HD_PRIZE) {
        pair->label_count = hd_previous_scene.foreground_count;
        for (int i = 0; i < pair->label_count; i++) {
            HdRect r = hd_previous_scene.labels[i];
            hd_add_draw(i, r, r, HD_MODE_LABEL, 1);
        }
    } else if (scene != HD_TROPHY &&
               (!p->faces || p->model_type == HD_TIME_TRIAL ||
                (p->model_type == HD_BOXES && hd_previous_scene.model_type == HD_BOXES &&
                 hd_has_blocks(&hd_previous_scene, p))) &&
               p->model_type != HD_MAGNIFIER) {
        hd.credits_scroll = hd_credits_scroll(&hd_previous_scene, p);
        if (hd.credits_scroll) {
            hd.results = 1;
            pair->menu_layers = hd_foreground(p);
            hd.masks = pair->menu_layers - 1 - p->glyph_count;
        } else {
            if (hd_has_blocks(&hd_previous_scene, p)) {
                hd.results = p->results_background ? 1 : 2;
            }
            pair->menu_layers = hd_match_draws(&hd_previous_scene, p);
        }
    }
}

static int hd_prepare_motion(int slot, const HdScene *p, int scene, GLuint a, GLuint b,
                             const HdFramePair *pair, int zoom, int collection) {
    int w = hd.width, h = hd.height;
    int panel = 0;
    int drop = pair->volume && scene == HD_TROPHY && p->isolated
                   ? p->volume.bottom - hd_previous_scene.volume.bottom
                   : 0;
    if (drop < 20) {
        drop = 0;
    }
    if (pair->volume && scene == HD_TROPHY &&
        !hd_prepare_menu(slot, hd_occlusions(&hd_previous_scene, drop ? NULL : p), a, b, 0)) {
        return -1;
    }
    if (scene == HD_RACE || pair->volume) {
        if (!zoom && !drop) {
            hd_compute_flow(a, b, w, h, hd.flow_width, hd.flow_height, pair->zone);
        }
        if (hd.error) {
            return 0;
        }
        hd_apply_flow(a, b, pair->zone, pair->menu_layers != 0, zoom);
        p_glUniform1f(p_glGetUniformLocation(hd.interpolation, "drop"), drop / 256.f);
        if (drop) {
            hd_bind_texture(hd.interpolation, 7, "reference", hd_trophy_slots[slot].tex);
        }
        hd_set_contours(&hd_previous_scene, pair->volume ? p : NULL);
        hd_bind_texture(hd.interpolation, 4, "masks", hd.layer_textures[2]);
        float dx = 0, large_offset = 0;
        if (collection && hd.reference == HD_MAGNIFIER) {
            panel = hd_build_panel(&hd_previous_scene, p);
            dx = hd_car_slide(&hd_previous_scene, p);
            HdCar x = hd_previous_scene.large_car, y = p->large_car;
            // The auxiliary page is scaled to two thirds of its size.
            if (dx && y.palette) {
                large_offset =
                    x.palette == y.palette ? (y.left + y.right - x.left - x.right) / 3.f : 3.f * dx;
            }
        }
        p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "collection"), dx, large_offset,
                      collection ? hd_previous_scene.lens : 0, collection ? p->lens : 0);
        if (scene == HD_TROPHY || collection) {
            p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "screen"), p->lx, p->ly + p->lh,
                          320.f / p->lw, -256.f / p->lh);
        } else {
            p_glUniform4f(p_glGetUniformLocation(hd.interpolation, "screen"), 0, 0, 0, 0);
        }
        if (zoom) {
            hd_projection("start_rect", p, hd_previous_scene.volume);
            hd_projection("end_rect", p, p->volume);
        }
    }
    return panel;
}

static void hd_draw_slots(int slot, const HdScene *p, const HdFramePair *pair,
                          int scene, int panel) {
    const HdInterval *interval = &pace.interval;
    const HdTimeline *t = &pace.timeline;
    for (int j = 1; j < interval->phases; ++j) {
        if (hd_pressure(rt_now_ns())) break;
        if (t->recovery) {
            int fraction = 4 - (int)t->recovery;
            if (j * fraction / 4 == (j - 1) * fraction / 4) continue;
        }
        uint64_t due = interval->first + (j - 1) * interval->step;
        if (!hd_admit(due, 0)) continue;
        hd_timer_begin(HD_DRAW);
        float phase = (float)j / interval->phases;
        int ok = hd_draw_phase(p, pair, phase, scene, panel);
        if (ok) hd_osd_blit(slot);
        hd_timer_end(HD_DRAW);
        if (!ok) break;
        glFlush();
        // A rejected backbuffer is overwritten by the next pose or
        // the unconditional native blit. Never advance the guest here.
        if (!hd_admit(due, 1)) continue;
        hd_wait_until(hd_later(due - t->lead, t->last_swap + interval->step / 4));
        uint64_t now = rt_now_ns();
        if (hd_pressure(now) || !interval->native_at) break;
        if (now < due + interval->step * 3 / 4 && now + pace.swap < interval->end)
            hd_swap(HD_SWAP_EXTRA);
    }
}

static void hd_interpolate_frames(int slot, int w, int h) {
    pace.interval = (HdInterval){0};
    hd_poll_timers();
    hd.results = hd.credits_scroll = hd.duplicate = 0;
    if (!hd.multiple || hd.error) {
        return;
    }
    if (hd.generation != hd_slots[slot].generation || w != hd.width || h != hd.height) {
        hd_pacing_reset();
        hd.generation = hd_slots[slot].generation;
        hd.previous_scene = HD_NONE;
        hd.clock = (HdClock){0};
        hd_previous_scene = (HdScene){0};
    }
    HdScene *p = &hd_scene_slots[slot].scene_data;
    hd.atlas = hd_previous_scene.atlas;
    int scene = hd_slots[slot].race ? HD_RACE : hd.menu ? p->scene : HD_NONE;
    if ((hd_slots[slot].race && !mmv3_hfr.races) || (!hd_slots[slot].race && !mmv3_hfr.menus)) {
        hd.previous_scene = HD_NONE;
        hd.clock = (HdClock){0};
        return;
    }
    hd.duplicate =
        !scene && !p->incomplete && hd.previous_scene == HD_INTERFACE &&
        hd_previous_scene.model_type == HD_MAGNIFIER && hd_slots[slot].pal - hd.pal == 1 &&
        hd.native_preview == hd_slots[slot].native_preview && w == hd.width && h == hd.height;
    if (hd.duplicate) {
        return;
    }
    if (!scene || w != s_pts_w[slot] || h != s_pts_h[slot] || w < 32 || h < 32) {
        hd.previous_scene = 0;
        hd.clock.next_ns = 0;
        return;
    }
    if (!hd_resize(w, h)) {
        hd.error = 1;
        hd.clock.next_ns = 0;
        return;
    }
    if (!hd_osd_read_game(slot)) {
        hd.previous_scene = HD_NONE;
        hd.clock.next_ns = 0;
        return;
    }
    // The engine can reuse this slot on return. Keep a private copy.
    GLuint a = hd.image[0], b = hd.image[1];
    glBindTexture(GL_TEXTURE_2D, b);
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    if (hd.mipmapped == b) hd.mipmapped = 0;
    hd.image[0] = b;
    hd.image[1] = a;
    int zoom = 0, duration = 1;
    HdFramePair pair = {.zone = {0, 0, 1, 1}};
    if (hd.native_preview != hd_slots[slot].native_preview) {
        hd.previous_scene = 0;
        hd.native_preview = hd_slots[slot].native_preview;
    }
    int continuous = hd.previous_scene == scene;
    // Results drive rotation outside the race loop. A draw can span two VBlanks. Use the field
    // number from the presentation command even in deferred rendering.
    if (continuous && (scene == HD_TROPHY || scene == HD_LANGUAGE_FLAGS || p->faces ||
                       p->model_type == HD_MAGNIFIER)) {
        uint32_t difference = hd_slots[slot].pal - hd.pal;
        if (difference == 2) {
            duration = 2;
        } else if (difference != 1) {
            continuous = 0;
        }
    }
    hd.pal = hd_slots[slot].pal;
    if (!continuous || scene != HD_TRACK_MENU || p->model_type != HD_PAD_SHARING ||
        hd_previous_scene.model_type != HD_PAD_SHARING)
        hd.share_ready = hd.share_previous = 0;
    int collection = hd_save_background(p, scene, continuous, w, h);
    hd_osd_read_composite(slot);
    if (scene != HD_RACE) {
        if (hd.previous_scene == HD_BACKGROUND && scene == HD_CARDS) {
            continuous = 1;
        }
        if (hd.previous_scene == HD_CARDS && scene == HD_BACKGROUND) {
            continuous = 1;
        }
        if ((p->model_type == HD_MAGNIFIER) != (hd_previous_scene.model_type == HD_MAGNIFIER)) {
            continuous = 0;
        }
        // hd_add_draw encodes only two atlas choices. Do not silently
        // reinterpret a stale history name as the incoming texture.
        if (continuous && (!hd.atlas || hd.atlas == hd_canvas_history.tex) &&
            (!p->atlas || (p->atlas == hd_canvas_slots[slot].tex && p->atlas != hd.atlas))) {
            hd_build_pair(&pair, p, slot);
        }
        if (p->faces) {
            hd_previous_mesh = hd_meshes[slot];
        }
        if (pair.volume && hd.reference && !collection) {
            zoom = hd_zoom(hd_previous_scene.volume, p->volume);
        }
        continuous = pair.menu_layers > 0 || pair.volume || pair.faces;
    }
    hd.previous_scene = scene;
    if (!continuous && scene == HD_RACE) {
        hd.clock.next_ns = 0;
        return;
    }
    // Keep endpoint history even if the entire interval is dropped. Only
    // credits also need the menu pass to compose the original frame.
    int reserve = !continuous && (scene == HD_TROPHY || p->model_type == HD_MAGNIFIER);
    int allow = hd_begin_interval(duration, reserve);
    int prepare = (continuous && allow) || hd.credits_scroll;
    if (prepare) hd_timer_begin(HD_PREPARE);
    int panel = prepare ? hd_prepare_motion(slot, p, scene, a, b, &pair, zoom, collection) : 0;
    if (hd.error || panel < 0) {
        hd.previous_scene = HD_NONE;
        hd.clock.next_ns = 0;
        goto done;
    }
    if (scene != HD_RACE) {
        hd_previous_scene = *p;
        if (p->atlas) {
            // The rendering context may reuse this slot after our return
            // fence. Keep the new endpoint and return the older one.
            hd_exchange_canvas(&hd_canvas_history, &hd_canvas_slots[slot]);
        }
    }
    if (!prepare) goto restore;
    if (pair.share_layers) {
        hd_share_upload(slot, pair.share_layers, a, b);
    } else if (pair.label_count) {
        hd_upload_draws(slot, pair.label_count, a, b);
    } else if (pair.menu_layers || panel) {
        int sprites = !panel && !pair.volume && !pair.faces && !hd.credits_scroll;
        if (!hd_prepare_menu(slot, pair.menu_layers + panel, hd.credits_scroll ? b : a, b, sprites)) {
            hd.credits_scroll = 0;
            hd.previous_scene = HD_NONE;
            hd.clock.next_ns = 0;
            goto done;
        }
        if (panel) {
            hd_bind_texture(hd.menu, 5, "background", hd.layer_textures[4]);
        }
    }
    if (pair.faces) {
        hd_prepare_faces(slot, a, b, pair.faces, pair.bounds, pair.menu_layers);
    }
    hd_timer_end(HD_PREPARE);
    if (allow && continuous) hd_draw_slots(slot, p, &pair, scene, panel);
restore:
    // Copy only after the last use of the previous card strip. The
    // per-slot page can be recycled as soon as the return fence signals.
    hd.share_previous = hd.share_ready && p->share_count && hd_share_strip(slot, 1);
    p_glUseProgram(0);
    p_glActiveTexture(PSXGL_TEXTURE0);
    return;
done:
    if (prepare) hd_timer_end(HD_PREPARE);
    pace.interval = (HdInterval){0};
    hd.share_ready = hd.share_previous = 0;
    goto restore;
}

static void hd_finish_credits(int slot) {
    // The second occurrence of the same line advances by half a pixel. Keep this field's
    // portrait and foreground.
    if (hd.credits_scroll && !hd.error) {
        HdScene *p = &hd_scene_slots[slot].scene_data;
        p_glUseProgram(hd.menu);
        glViewport(p->lx, p->ly, p->lw, p->lh);
        p_glUniform1f(p_glGetUniformLocation(hd.menu, "phase"), hd.credits_scroll < 0 ? -.5f : 0.f);
        hd_draw_layers(hd.masks, 1 + p->glyph_count);
        p_glUseProgram(0);
        hd_osd_blit(slot);
    }
}

static void hd_original(void) {
    if (hd.duplicate) {
        pace.timeline.paced_target = 0;
        return;
    }
    if (!hd.error && !hd_pressure(rt_now_ns())) hd_wait_until(pace.interval.native_at);
    hd_swap(HD_SWAP_NATIVE);
}
