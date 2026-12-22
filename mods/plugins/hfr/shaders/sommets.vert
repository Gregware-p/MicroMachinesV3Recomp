#version 330 core
uniform sampler2D faces;
uniform float phase;
uniform int passe;
out vec2 point,uv;
out vec3 couleur;
flat out ivec3 palette;

vec3 teinte(int c) {
    if (palette.z<0) return vec3(c&31,(c>>5)&31,(c>>10)&31)*(8./255.);
    return vec3(c&255,(c>>8)&255,(c>>16)&255)/128.;
}

void main() {
    int i=gl_VertexID;
    if (passe==0) {
        vec2 p=vec2((i<<1)&2,i&2);
        gl_Position=vec4(2.*p-1.,0.,1.);
        point=vec2(p.x,1.-p.y)*vec2(320,256);
        uv=vec2(0);
        couleur=vec3(1);
        palette=ivec3(0);
        return;
    }
    ivec2 t=ivec2((i%3)*2,i/3);
    vec4 xy=texelFetch(faces,t,0);
    vec4 v=texelFetch(faces,t+ivec2(1,0),0);
    palette=ivec3(texelFetch(faces,ivec2(6,t.y),0).xyz);
    point=mix(xy.xy,xy.zw,phase);
    uv=v.xy;
    couleur=mix(teinte(int(v.z)),teinte(int(v.w)),phase);
    gl_Position=vec4(point/vec2(160.,-128.)+vec2(-1.,1.),0.,1.);
}
