/* Vertex sets travel through the presentation queue. This avoids per-triangle locks and GTE
 * access on the OpenGL thread. */
#include <stddef.h>

enum {
    HD_TIME_TRIAL = 27,
    HD_PAD_SHARING = 28,
    HD_BOXES = 26,
    HD_PRIZE = 25,
    HD_MAGNIFIER = 20,
    HD_POINTS = 4096,
    HD_FACES = 768,
    HD_POSE_HISTORY = 4
};

typedef struct {
    uint32_t xy, key;
} HdPoint;

typedef struct {
    uint32_t field;
    int camera, n;
    HdPoint points[HD_POINTS];
} HdPose;

typedef struct {
    uint32_t xy[3], color[3];
    int16_t uv[6], cx, cy, page;
    int index;
    float correction[3][2];
} HdFace;

typedef struct {
    HdFace faces[HD_FACES];
    HdPose pose;
} HdMesh;

// The GTE writes hd_current_pose on the emulation thread. In deferred mode the render thread
// reads only the serialized copy. It owns the presentation slots until publication under the
// engine lock.
static HdPose hd_current_pose;
static HdPose hd_poses[HD_POSE_HISTORY];
static unsigned hd_pose_sequence;
static HdMesh hd_meshes[PT_MAX_SLOTS], hd_previous_mesh;
static HdFace hd_page_faces[2][HD_FACES];

void hd_record_projection(uint32_t field, int x, int y, int h, uint32_t xy, const int16_t *v) {
    int camera = 0;
    if (x == 224 && y == 144 && h == 300) {
        camera = HD_TIME_TRIAL;
    }
    if (x == 160 && y == 128) {
        camera = h == 300 ? HD_PAD_SHARING : HD_BOXES;
    }
    if (!camera) {
        return;
    }
    HdPose *s = &hd_current_pose;
    if (field != s->field || camera != s->camera) {
        s->field = field;
        s->camera = camera;
        s->n = 0;
    }
    // Index the complete list, including culled faces. The key prevents matching faces across
    // a model change.
    uint32_t key = ((uint32_t)v[0] * 65537u + (uint16_t)v[1]) * 65537u + (uint16_t)v[2];
    if (s->n < HD_POINTS) {
        s->points[s->n++] = (HdPoint){xy, key};
    }
}

static unsigned hd_pose_bytes(int race) {
    if (race || !hd_current_pose.n || hd_current_pose.n == HD_POINTS) {
        return 0;
    }
    return (unsigned)(offsetof(HdPose, points) + hd_current_pose.n * sizeof(HdPoint));
}

static void hd_receive_pose(const void *source, unsigned bytes) {
    const size_t start = offsetof(HdPose, points);
    if (!source || bytes < start || bytes > sizeof(HdPose)) {
        return;
    }
    // The command may not meet the alignment requirement of HdPose.
    int n;
    memcpy(&n, (const uint8_t *)source + offsetof(HdPose, n), sizeof n);
    if (n <= 0 || n > HD_POINTS || bytes != start + (size_t)n * sizeof(HdPoint)) {
        return;
    }
    memcpy(&hd_poses[hd_pose_sequence], source, bytes);
    hd_pose_sequence = (hd_pose_sequence + 1) % HD_POSE_HISTORY;
}

static uint32_t hd_xy(int x, int y) { return (uint16_t)x | ((uint32_t)y << 16); }

// Boxes and the prize car share a camera. The prize projects the four shadow corners first.
// The game then sorts the triangles.
static int hd_find_face_index(const HdPose *s, const HdFace *f, int prize) {
    if (prize && f->cy == 137) {
        if (s->n < 4 || f->xy[1] != s->points[1].xy) {
            return -1;
        }
        if (f->xy[0] == s->points[0].xy && f->xy[2] == s->points[2].xy) {
            return -2;
        }
        if (f->xy[0] == s->points[2].xy && f->xy[2] == s->points[3].xy) {
            return -3;
        }
        return -1;
    }
    for (int i = prize ? 4 : 0; i + 2 < s->n; i += 3) {
        if (s->points[i].xy == f->xy[0] && s->points[i + 1].xy == f->xy[1] &&
            s->points[i + 2].xy == f->xy[2]) {
            return i;
        }
    }
    return -1;
}

static int hd_match_projections(int slot, int page, int model_type, int n, int star) {
    if ((unsigned)slot >= PT_MAX_SLOTS || (unsigned)page >= 2 || n <= 0 || n > HD_FACES ||
        star < 0 || star > n) {
        return 0;
    }
    HdMesh *m = &hd_meshes[slot];
    memcpy(m->faces, hd_page_faces[page], sizeof(HdFace) * n);
    m->pose.n = 0;
    int prize = model_type == HD_PRIZE;
    if (prize && star != 64) {
        return 0;
    }
    if (n == star) {
        return 1;
    }
    // The visible page may have been projected before this VBlank. Never match a projection by
    // field number alone.
    int best = 0, match = -1;
    for (int i = 0; i < HD_POSE_HISTORY; i++) {
        int j = (hd_pose_sequence + HD_POSE_HISTORY - 1 - i) % HD_POSE_HISTORY;
        const HdPose *s = &hd_poses[j];
        if (!s->n || s->camera != (prize ? HD_BOXES : model_type)) {
            continue;
        }
        int score = 0;
        for (int k = star; k < n; k++) {
            score += hd_find_face_index(s, &m->faces[k], prize) != -1;
        }
        if (score > best) {
            best = score;
            match = j;
        }
        if (score == n - star) {
            break;
        }
    }
    if (match < 0 || best != n - star) {
        return 0;
    }
    m->pose = hd_poses[match];
    for (int i = star; i < n; i++) {
        m->faces[i].index = hd_find_face_index(&m->pose, &m->faces[i], prize);
    }
    return 1;
}
