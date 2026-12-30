#version 330 core
// The renderer has resolved each sprite with the same texture shader as the
// original draw. Only composite layers need colors from the finished frames.
uniform sampler2D previous_frame, next_frame, masks, background, atlas, next_atlas;
uniform vec4 frame;
uniform vec2 dimensions;
uniform int pass_index, copy_mode, results, map_replay;
uniform sampler2D share_history, share_end;
uniform float phase;
in vec2 point;
flat in vec4 start, end, pattern, palette, modulation, canvas, clip_box;
flat in ivec2 sampling;
flat in vec2 stride;
flat in float draw_id;
out vec4 result;

const int ID_MASK = 8191;
const int SWEPT = 8192;
const int SPRITE = 16384;
const int MOVING = 32768;

int mask_at(vec2 p, int side) {
    if (any(lessThan(p,vec2(0))) || any(greaterThanEqual(p,dimensions))) return 0;
    ivec2 q = min(ivec2(p*frame.zw),textureSize(masks,0)-1);
    vec4 value = texelFetch(masks,q,0);
    ivec2 bytes = ivec2((side==0 ? value.rg : value.ba)*255.+.5);
    return bytes.x | (bytes.y<<8);
}
bool visible(vec2 p, int side) {
    return (mask_at(p,side)&ID_MASK)==int(draw_id);
}
vec3 original_pixel() {
    return texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0).rgb;
}
vec2 position(vec2 p) {
    return (frame.xy + vec2(p.x,dimensions.y-p.y)*frame.zw) / vec2(textureSize(previous_frame,0));
}
vec3 backdrop(vec2 p) {
    return textureLod(background,copy_mode!=0 ? position(p) : p/dimensions,0.).rgb;
}
vec3 support(vec2 p) {
    if (results==2) return textureLod(next_frame,position(p),0.).rgb;
    return textureLod(background,p/vec2(640.,256.),0.).rgb;
}

// Convert each tap before filtering. RGB is the source contribution, alpha
// is the fraction removed from the destination. A black average-mode shadow
// still darkens the destination. Additive light does not occlude it.
vec4 contribution(ivec2 offset, inout float coverage, float weight) {
    ivec2 q=ivec2(canvas.xy)+clamp(offset,ivec2(0),ivec2(canvas.zw)-1);
    vec4 c=(sampling.x&1)==0 ? texelFetch(atlas,q,0) : texelFetch(next_atlas,q,0);
    if (c.a==0.) return vec4(0.);
    coverage+=weight;
    if (pass_index==1) return vec4(0.);
    vec3 rgb=clamp(c.rgb*modulation.rgb,0.,1.);
    bool blended=c.a<.75;
    bool subtract=blended && sampling.y==3;
    if ((pass_index==2)!=subtract) return vec4(0.);
    if (!blended) return vec4(rgb,1.)*weight;
    if (sampling.y==1) return vec4(rgb,1.)*(.5*weight);
    if (sampling.y==4) rgb*=.25;
    return vec4(rgb*weight,0.);
}

vec4 sample_ink(vec2 q, inout float coverage) {
    ivec2 p=ivec2(floor(q));
    vec2 f=fract(q);
    vec4 sum=contribution(p,coverage,(1.-f.x)*(1.-f.y));
    sum+=contribution(p+ivec2(1,0),coverage,f.x*(1.-f.y));
    sum+=contribution(p+ivec2(0,1),coverage,(1.-f.x)*f.y);
    sum+=contribution(p+ivec2(1,1),coverage,f.x*f.y);
    return sum;
}

vec4 sprite(vec2 local, out float coverage) {
    vec2 q=local*canvas.zw-.5;
    coverage=0.;
    // Filter the premultiplied contributions over one display pixel. A
    // single point undersamples diagonal edges when the atlas is denser.
    if ((sampling.x&2)!=0) {
        // Integrate the mapped source over one output pixel. Fetch exactly
        // one resolved texel per stratum, clamped inside this occurrence.
        // The ID pass only needs a hit, never sixteen colour evaluations.
        const vec4 grid=vec4(-.375,-.125,.125,.375);
        ivec4 u=ivec4(floor((local.x+grid*stride.x)*canvas.z));
        ivec4 v=ivec4(floor((local.y+grid*stride.y)*canvas.w));
        if (u.x==u.w && v.x==v.w)
            return contribution(ivec2(u.x,v.x),coverage,1.);
        vec4 sum=vec4(0.);
        for (int y=0;y<4;y++) for (int x=0;x<4;x++) {
            ivec2 at=ivec2(u[x],v[y]);
            sum+=contribution(at,coverage,1./16.);
            if (pass_index==1 && coverage>0.) return vec4(0.);
        }
        return sum;
    }
    vec2 span=canvas.zw*stride;
    if (max(span.x,span.y)<=1.1) return sample_ink(q,coverage);
    vec2 d=min(span,vec2(2.))*.25;
    vec4 sum=sample_ink(q-d,coverage);
    sum+=sample_ink(q+vec2(d.x,-d.y),coverage);
    sum+=sample_ink(q+vec2(-d.x,d.y),coverage);
    sum+=sample_ink(q+d,coverage);
    coverage*=.25;
    return sum*.25;
}

vec3 page_without_text(vec2 p) {
    vec3 sum=vec3(0.);
    for (int j=0;j<3;j++) for (int i=0;i<3;i++) {
        vec2 q=clamp(p+(vec2(i,j)-1.)/(3.*frame.zw),vec2(.001),dimensions-.001);
        sum+=textureLod(background,q/dimensions,0.).rgb;
    }
    return sum/9.;
}

// The card strips use the left and right halves of the idle mesh texture.
vec3 share_strip(vec2 p, float offset) {
    vec2 q=clamp(p,vec2(.17,72.17),vec2(319.83,143.83));
    return textureLod(share_history,(q+vec2(offset,0.))/vec2(640.,512.),0.).rgb;
}

vec4 share_pixel(int mode, vec2 a, vec2 b) {
    vec2 pos=(gl_FragCoord.xy-frame.xy)/frame.zw;
    pos.y=dimensions.y-pos.y;
    if (mode==HD_MODE_SHARE_BASE) {
        if (pos.y<75.) return vec4(original_pixel(),1.);
        return texelFetch(background,ivec2(gl_FragCoord.xy),0);
    }
    bool incoming=modulation.a>.5;
    vec2 src=incoming ? b : a;
    vec3 base=texelFetch(background,ivec2(gl_FragCoord.xy),0).rgb;
    if (mode==HD_MODE_SHARE_CARD) {
        vec2 uv=clamp(src,vec2(.17),dimensions-.17)/vec2(640.,256.);
        vec3 card=incoming ? textureLod(share_end,uv,0.).rgb : share_strip(src,320.);
        // The reference includes the stationary shoulders. The pre-model
        // surface does not, so the card can slide behind them.
        float cover=smoothstep(.08,.31,distance(base,share_strip(pos,0.)));
        return vec4(mix(card,base,cover),1.);
    }
    if (src.y>=256.) discard;
    vec2 uv=position(src);
    vec3 clean=textureLod(background,uv,0.).rgb;
    vec3 text=incoming ? textureLod(next_frame,uv,0.).rgb
                       : textureLod(previous_frame,uv,0.).rgb;
    // Recover the white ink of both the glyphs and the leaders over the
    // stationary pad. Preserve their shared coverage at the display scale.
    vec3 range=max(vec3(.01),vec3(1.)-clean);
    float alpha=clamp(dot(text-clean,range)/dot(range,range),0.,1.);
    return vec4(vec3(alpha),alpha);
}

void main() {
    if (pass_index==3) {
        result=vec4(0.,0.,0.,float(SWEPT>>8)/255.);
        return;
    }
    if (pass_index==4 || pass_index==5) {
        if ((mask_at(point*dimensions,1)&SWEPT)!=0) {
            if (pass_index==4) discard;
            // A swept rectangle describes motion, not ink. Premultiplied
            // replay over transparent black accumulates coverage in alpha.
            // Keep real black tiles and shadows over an opaque background.
            vec4 layer=texelFetch(background,ivec2(gl_FragCoord.xy),0);
            if (layer.a>=.999) {
                result=vec4(layer.rgb,1.);
                return;
            }
        }
        result=vec4(original_pixel(),1.);
        return;
    }
    if (map_replay!=0 && pass_index!=1) {
        // The resolve preserves every stationary pixel. Skip the expensive
        // atlas taps outside the sweep, even for a full-screen tile grid.
        vec2 q=(gl_FragCoord.xy-frame.xy)/frame.zw;
        q.y=dimensions.y-q.y;
        if ((mask_at(q,1)&SWEPT)==0) discard;
    }
    int type=int(palette.w);
    if (pass_index==1 && (type==HD_MODE_PORTRAIT || type==HD_MODE_TEXT_PAGE)) discard;
    bool moved=any(notEqual(start,end));
    bool captured=canvas.z>0.;
    vec2 local=clamp(point,0.,1.);
    vec2 a=start.xy+local*start.zw;
    vec2 b=end.xy+local*end.zw;
    vec2 p=pass_index==1 ? gl_FragCoord.xy/frame.zw : mix(a,b,phase);
    if (type>=HD_MODE_SHARE_BASE && type<=HD_MODE_SHARE_HINT) {
        result=share_pixel(type,a,b);
        return;
    }
    if (pass_index==2 && !captured) discard;
    vec4 ink=vec4(0.);
    if (captured) {
        if (any(lessThan(p,clip_box.xy)) || any(greaterThanEqual(p,clip_box.zw))) discard;
        float coverage;
        ink=sprite(local,coverage);
        if (coverage<=0.) discard;
    }
    if (pass_index==1) {
        int value=int(draw_id) | (moved ? MOVING : 0) | (captured ? SPRITE : 0);
        vec2 bytes=vec2(value&255,value>>8)/255.;
        result=vec4(bytes,bytes);
        return;
    }
    if (type==HD_MODE_TEXT_PAGE) {
        result=vec4(mask_at(p,0)!=0 ? original_pixel() : page_without_text(p),1.);
        return;
    }
    if (captured) {
        if (type==HD_MODE_GLYPH && mask_at(p,0)!=0) discard;
        // A stationary foreground sprite can cover a scrolling background.
        // Keep its filtered pixels in draw order, never over a later layer.
        // A blended texel must still combine with the current destination.
        if (!moved && pass_index==0 && ink.a>=.9999 && visible(a,0) && visible(b,1)) {
            vec3 rgb=original_pixel();
            if (rgb==texelFetch(next_frame,ivec2(gl_FragCoord.xy),0).rgb) {
                result=vec4(rgb,1.);
                return;
            }
        }
        // Replay even a sample hidden at both endpoints. The painter's order
        // and the current phase decide what is visible, including STP.
        result=ink;
        return;
    }
    if (type==HD_MODE_PANEL_BACKGROUND) {
        result=texelFetch(background,ivec2(gl_FragCoord.xy),0);
        return;
    }
    if (type==HD_MODE_BACKGROUND) {
        // Do not blend a stationary shadow twice. Restore the clean layer
        // even when the foreground has the same color at both endpoints.
        int flags=mask_at(a,0);
        vec2 d=vec2(1./frame.z,0.);
        vec2 e=vec2(0.,1./frame.w);
        int adjacent=mask_at(a+d,0)|mask_at(a-d,0)|mask_at(a+e,0)|mask_at(a-e,0);
        bool erase=(flags&(MOVING|SPRITE))!=0 || (adjacent&MOVING)!=0;
        result=vec4(erase ? backdrop(a) : original_pixel(),1.);
        return;
    }
    if (type==HD_MODE_PORTRAIT) {
        if (any(lessThan(p,pattern.xy)) || any(greaterThanEqual(p,pattern.zw))) discard;
        result=vec4(textureLod(previous_frame,position(a),0.).rgb,1.);
        return;
    }
    bool va=visible(a,0);
    bool vb=visible(b,1) && modulation.a>0.;
    if (type==HD_MODE_TILE) {
        // Already composed background tiles have no standalone texture.
        vec3 rgb=va ? original_pixel() : (results!=0 ? support(a) : backdrop(a));
        result=vec4(rgb,1.);
        return;
    }
    if (!va && !vb) discard;
    if (va && !moved) {
        result=vec4(original_pixel(),1.);
        return;
    }
    vec3 rgb=va ? textureLod(previous_frame,position(a),0.).rgb
                : textureLod(next_frame,position(b),0.).rgb;
    if (type==HD_MODE_RESULTS) {
        float alpha=smoothstep(.025,.115,distance(rgb,support(va ? a : b)));
        result=vec4(rgb*alpha,alpha);
        return;
    }
    if (type==HD_MODE_ELEMENT &&
        distance(rgb,backdrop(va ? a : b))<(copy_mode!=0 ? .012 : .09)) discard;
    if (type==HD_MODE_LINE && max(max(rgb.r,rgb.g),rgb.b)<.30) discard;
    result=vec4(rgb,1.);
}
