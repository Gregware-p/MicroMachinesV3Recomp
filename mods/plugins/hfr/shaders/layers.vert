#version 330 core
uniform sampler2D draws;
uniform vec2 dimensions;
uniform vec4 frame;
uniform float phase;
uniform int pass_index;
out vec2 point;
flat out vec4 start, end, pattern, palette, modulation, canvas, clip_box;
flat out ivec2 sampling;
flat out vec2 stride;
flat out float draw_id;
vec4 row(int row) {
    return texelFetch(draws, ivec2(row,gl_VertexID/6), 0);
}
void main() {
    const vec2 corners[6] = vec2[6](vec2(0,0),vec2(0,1),vec2(1,0),
                                   vec2(1,0),vec2(0,1),vec2(1,1));
    point = corners[gl_VertexID%6];
    start = row(0);
    end = row(1);
    pattern = row(2);
    palette = row(3);
    modulation = row(4);
    bool last = pass_index == 1 && phase > .5;
    canvas = row(last ? 6 : 5);
    clip_box = row(last ? 9 : 8);
    vec4 flags = row(7);
    sampling = ivec2(last ? flags.y : flags.x, flags.z);
    draw_id = float(gl_VertexID/6 + 1);
    vec4 rectangle = last ? row(10) : mix(start, end, phase);
    // Extrapolated positions exist only for the intermediate draws.
    if (pass_index==1 && int(flags.w)==(last ? 2 : 1)) rectangle=vec4(-1.);
    if (pass_index==3) {
        // Include every intermediate position, even if the endpoints do not
        // overlap. Allow one display pixel for the original edge filter.
        vec2 lo=min(start.xy,end.xy)-1./frame.zw;
        vec2 hi=max(start.xy+start.zw,end.xy+end.zw)+1./frame.zw;
        rectangle=start==end ? vec4(-1.) : vec4(lo,hi-lo);
    }
    if (pass_index==4 || pass_index==5) rectangle=vec4(0.,0.,dimensions);
    // The visibility pass uses the true endpoint, which may differ in size
    // from the pose moved between frames. Measure one display pixel here.
    stride = 1. / (max(vec2(1.), rectangle.zw) * frame.zw);
    vec2 p = (rectangle.xy + point * rectangle.zw) / dimensions;
    if (pass_index!=1 && pass_index!=3) p.y = 1.-p.y;
    gl_Position = vec4(p*2.-1.,0.,1.);
}
