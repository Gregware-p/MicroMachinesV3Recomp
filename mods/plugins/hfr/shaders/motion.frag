#version 330 core
// Measure velocity in pixels per PAL field at the midpoint. Match the pattern on each side
// from coarse to fine.
uniform sampler2D previous_frame, next_frame, flow;
uniform int level;
uniform vec4 zone;
in vec2 uv;
out vec4 result;

float difference(vec2 d, vec2 pixel, float lod) {
    float e = 0.;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 p = uv + vec2(x,y) * (pixel * exp2(lod));
            vec3 a = textureLod(previous_frame, p - .5 * d * pixel, lod).rgb;
            vec3 b = textureLod(next_frame,   p + .5 * d * pixel, lod).rgb;
            e += min(.35, dot(abs(a-b), vec3(.3,.5,.2)));
        }
    }
    return e / 9.;
}

void main() {
    vec2 pixel = 1. / vec2(textureSize(previous_frame, 0));
    vec2 margin = pixel * (4. * exp2(float(level)));
    if (any(lessThan(uv,zone.xy-margin)) || any(greaterThan(uv,zone.zw+margin))) {
        result = vec4(0.);
        return;
    }
    vec2 center = level == 4 ? vec2(0.) : texture(flow, uv).xy;
    float lod = float(level) + max(0., round(log2(1. / (960. * pixel.x))));
    float search_step = exp2(lod);
    vec2 best = vec2(0.);
    float cost = difference(best, pixel, lod);
    // Preserve pixels in stationary regions and uniform surfaces.
    if (cost > .001) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                vec2 d = center + vec2(x,y) * search_step;
                float score = difference(d, pixel, lod) + .0025 * float(x*x+y*y);
                if (score < cost) {
                    cost = score;
                    best = d;
                }
            }
        }
    }
    result = vec4(best, cost, 1.);
}
