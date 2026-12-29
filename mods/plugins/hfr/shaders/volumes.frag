#version 330 core
uniform sampler2D previous_frame, next_frame, support, mesh_texture;
uniform usampler2D vram;
uniform float support_x;
uniform vec4 bounds;
uniform int pass_index, layers_2d;
in vec2 point,uv;
in vec3 color;
flat in ivec3 palette;
out vec4 result;

int read_word(ivec2 x) {
    return int(texelFetch(vram,x&ivec2(1023,511),0).r);
}

bool stable(ivec2 pixel) {
    ivec2 p=clamp(pixel,ivec2(0),textureSize(previous_frame,0)-1);
    return texelFetch(previous_frame,p,0).rgb==texelFetch(next_frame,p,0).rgb;
}

void main() {
    if (pass_index==0) {
        if (any(lessThan(point,bounds.xy)) || any(greaterThan(point,bounds.zw))) {
            if (layers_2d!=0) discard;
            result=texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0);
        } else {
            vec2 q=point/vec2(320,256);
            vec2 d=.25/vec2(textureSize(mesh_texture,0));
            vec2 p=vec2(q.x,1.-q.y);
            vec4 object_color=.25*(textureLod(mesh_texture,p+d,0.)+textureLod(mesh_texture,p-d,0.)+
                              textureLod(mesh_texture,p+vec2(d.x,-d.y),0.)+
                              textureLod(mesh_texture,p+vec2(-d.x,d.y),0.));
            // The raw surface precedes page filtering. Avoid inserting it between identical
            // filtered background pixels. Model coverage takes priority even when both
            // endpoint pixels are empty.
            ivec2 pixel=ivec2(gl_FragCoord.xy);
            vec3 a=texelFetch(previous_frame,pixel,0).rgb;
            vec3 background=textureLod(support,point/vec2(640,256)+vec2(support_x,0.),0.).rgb;
            if (stable(pixel)) {
                if (object_color.a==0.) {
                    if (layers_2d!=0) discard;
                    result=vec4(a,1.);
                    return;
                }
                // A model's buttons may stay still while another side rotates. Reuse a detail
                // only on an existing surface with an identical neighborhood.
                if (distance(a,background)>.1 &&
                    stable(pixel+ivec2(1,0)) && stable(pixel-ivec2(1,0)) &&
                    stable(pixel+ivec2(0,1)) && stable(pixel-ivec2(0,1))) {
                    result=vec4(a,1.);
                    return;
                }
            }
            result=vec4(object_color.rgb+(1.-object_color.a)*background,1.);
        }
        return;
    }
    if (palette.z<0) {
        result=vec4(color,1.);
        return;
    }
    int page=palette.z, texture_format=(page>>7)&3;
    ivec2 p=ivec2(floor(uv+.0001))&255;
    ivec2 base=ivec2((page&15)*64,(page&16)*16);
    int c;
    if (texture_format>=2) c=read_word(base+p);
    else {
        int bits=4<<texture_format;
        int word=read_word(base+ivec2(p.x>>(2-texture_format),p.y));
        int index=(word>>((p.x*bits)&15))&((1<<bits)-1);
        c=read_word(palette.xy+ivec2(index,0));
    }
    if (c==0) discard;
    result=vec4(vec3(c&31,(c>>5)&31,(c>>10)&31)*(8./255.)*color,1.);
    if (palette.xy==ivec2(384,137) && (c&32768)!=0) result*=.5;
}
