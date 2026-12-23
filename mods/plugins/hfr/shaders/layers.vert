#version 330 core
uniform sampler2D draws;
uniform vec2 dimensions;
uniform vec4 frame;
uniform float phase;
uniform int pass_index;
out vec2 point;
flat out vec4 start, end, pattern, palette, modulation, sprite_source;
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
    sprite_source = row(5);
    draw_id = float(gl_VertexID/6 + 1);
    vec4 rectangle = mix(start, end, phase);
    // Filtering may extend one output pixel beyond the canvas. Expand only the test area,
    // keeping the silhouette's position and size.
    if (int(palette.w)==HD_MODE_LABEL) point+=(2.*point-1.)/(frame.zw*rectangle.zw);
    if (pass_index!=0 && int(palette.w)==HD_MODE_CANVAS && palette.x==832. && sprite_source.z==2.)
        point+=(2.*point-1.)*(.5+1./frame.zw)/rectangle.zw;
    vec2 p = (rectangle.xy + point * rectangle.zw) / dimensions;
    if (pass_index==0) p.y = 1.-p.y;
    gl_Position = vec4(p*2.-1.,0.,1.);
}
