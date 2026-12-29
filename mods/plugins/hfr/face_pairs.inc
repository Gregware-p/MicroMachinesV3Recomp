static int hd_pair_faces(const HdScene *a, const HdScene *b, const HdMesh *next_mesh,
                         HdVolume *bounds, int *stationary) {
    if (a->faces <= 0 || a->faces > HD_FACES || b->faces <= 0 || b->faces > HD_FACES ||
        (unsigned)next_mesh->pose.n > HD_POINTS || (unsigned)hd_previous_mesh.pose.n > HD_POINTS ||
        a->model_type != b->model_type || a->scene != b->scene || a->lw != b->lw ||
        a->lh != b->lh || a->lx != b->lx || a->ly != b->ly) {
        return 0;
    }
    // Do not project a new car backwards onto a star-only endpoint.
    int rays_only = b->model_type == HD_PRIZE && a->faces == 64 && a->star == 64 &&
                    b->star == 64 && b->faces >= 64;
    int n = 0, redraw = 0;
    *bounds = (HdVolume){.left = 320, .top = 256};
    int end_indices[HD_POINTS] = {0};
    for (int i = 0; i < b->faces; i++) {
        int j = next_mesh->faces[i].index;
        if (j < -3 || j > HD_POINTS - 3) {
            return 0;
        }
        if (j >= 0) {
            end_indices[j] = i + 1;
        }
    }
    // Draw shared faces in the starting frame's order, then append faces that become visible
    // in the ending frame.
    for (int side = 0; side < (rays_only ? 1 : 2); side++) {
        const HdMesh *source = side ? next_mesh : &hd_previous_mesh;
        const HdMesh *other = side ? &hd_previous_mesh : next_mesh;
        for (int i = 0; i < (side ? b : a)->faces; i++) {
            const HdFace *f = &source->faces[i];
            int j = f->index;
            // Index -1 denotes an ordered star face. Indices -2 and -3 identify the shadow.
            if (j < -3 || j > HD_POINTS - 3) {
                return 0;
            }
            if (side && (j < 0 || !end_indices[j])) {
                continue;
            }
            if (j == -1 && i >= b->faces) {
                return 0;
            }
            const HdFace *end_face = f;
            if (!side && j == -1) {
                end_face = &other->faces[i];
            }
            if (j >= 0 && end_indices[j]) {
                end_face = &next_mesh->faces[end_indices[j] - 1];
                end_indices[j] = 0;
            }
            float (*row)[4] = hd_face_data[n++];
            int changed = 0;
            for (int k = 0; k < 3; k++) {
                uint32_t xy = f->xy[k], target = xy;
                if (j == -1) {
                    target = other->faces[i].xy[k]; // star rays
                } else {
                    // Both shadow triangles share a diagonal.
                    static const int corners[2][3] = {{0, 1, 2}, {2, 1, 3}};
                    int r = j >= 0 ? j + k : corners[-j - 2][k];
                    if (r < other->pose.n && r < source->pose.n) {
                        if (other->pose.points[r].key != source->pose.points[r].key) {
                            return 0;
                        }
                        target = other->pose.points[r].xy;
                    }
                }
                // Stationary pages can differ in precision. Only game animation should trigger
                // a redraw.
                int recolored = ((f->color[k] ^ end_face->color[k]) & 0xffffff) != 0;
                if (xy != target || recolored) {
                    changed = 1;
                    // Player Share caches the pad itself behind the moving
                    // panels. A color-only change invalidates that image.
                    if (xy != target || b->model_type == HD_PAD_SHARING) redraw = 1;
                }
                for (int l = 0; l < 2; l++) {
                    uint32_t point = l == side ? xy : target;
                    // A face hidden at the other endpoint has only its GTE projection.
                    const HdFace *pose = l == side ? f : end_face == f ? NULL : end_face;
                    row[2 * k][l * 2] = (int16_t)point + (pose ? pose->correction[k][0] : 0);
                    row[2 * k][l * 2 + 1] =
                        (int16_t)(point >> 16) + (pose ? pose->correction[k][1] : 0);
                }
                row[2 * k + 1][0] = f->uv[k * 2];
                row[2 * k + 1][1] = f->uv[k * 2 + 1];
                row[2 * k + 1][2] = (float)(f->color[k] & 0xffffff);
                row[2 * k + 1][3] = (float)(end_face->color[k] & 0xffffff);
            }
            // Keep stationary faces for occlusion. Recompose only triangles that move or
            // change color.
            if (changed) {
                for (int k = 0; k < 3; k++) {
                    hd_add_vertex(bounds, row[2 * k][0], row[2 * k][1]);
                    hd_add_vertex(bounds, row[2 * k][2], row[2 * k][3]);
                }
            }
            row[6][0] = f->cx;
            row[6][1] = f->cy;
            row[6][2] = f->page;
        }
    }
    if (b->model_type == HD_TIME_TRIAL && bounds->top < 49) {
        bounds->top = 49;
    }
    // A failed match above is never evidence of a stationary controller.
    *stationary = n > 0 && !redraw;
    return redraw ? n : 0;
}
