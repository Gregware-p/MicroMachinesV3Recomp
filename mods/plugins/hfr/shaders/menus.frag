#version 330 core
// The first two passes mark the visible object at each pixel. Sample its filtered pixels from
// the native frame at presentation. If both views are masked, fill the gap with the indexed
// pattern.
uniform sampler2D previous_frame, next_frame, masks, background, atlas;
uniform usampler2D vram;
uniform vec4 frame;
uniform vec2 dimensions;
uniform int pass_index, copy_mode, results;
uniform float phase;
in vec2 point;
flat in vec4 start, end, pattern, palette, modulation, sprite_source;
flat in float draw_id;
out vec4 result;

int read_word(ivec2 p) {
    return int(texelFetch(vram,p & ivec2(1023,511),0).r);
}
int color(vec2 local) {
    ivec2 p = ivec2(floor(pattern.xy + local*pattern.zw)) & 255;
    int page = int(palette.z);
    int bit_depth = (page>>7)&3;
    ivec2 base = ivec2((page&15)*64,(page&16)*16);
    if (bit_depth>=2) return read_word(base+p);
    int bits = 4<<bit_depth;
    int word = read_word(base+ivec2(p.x>>(2-bit_depth),p.y));
    int index = (word >> ((p.x*bits)&15)) & ((1<<bits)-1);
    return read_word(ivec2(palette.xy)+ivec2(index,0));
}
bool visible(vec2 p, int side) {
    if (any(lessThan(p,vec2(0))) || any(greaterThanEqual(p,dimensions))) return false;
    float id = texelFetch(masks,ivec2(p)+ivec2(640*side,0),0).r;
    return abs(id*255.-draw_id)<.5;
}
vec4 start_mask(vec2 p) {
    ivec2 q=clamp(ivec2(p),ivec2(0),ivec2(dimensions)-1);
    return texelFetch(masks,q,0);
}
bool moving(vec2 p) {
    return start_mask(p).g>.5;
}
vec3 original_pixel() {
    return texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0).rgb;
}
bool identical() {
    return original_pixel()==texelFetch(next_frame,ivec2(gl_FragCoord.xy),0).rgb;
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
// The previous page already contains the filtered stationary letter. Its ink and fringe cover
// fractions of a PAL texel. Sample the actual canvas within its bounds.
bool foreground(vec2 local,vec2 stride) {
    for (int j=-1;j<=1;j++) for (int i=-1;i<=1;i++) {
        vec2 q=local+vec2(i,j)*stride;
        if (any(lessThan(q,vec2(0.))) || any(greaterThanEqual(q,vec2(1.)))) continue;
        if (sprite_source.z<2.) {
            if (color(q)!=0) return true;
            continue;
        }
        vec4 c=texelFetch(atlas,ivec2(sprite_source.xy+floor(q*start.zw*16.)),0);
        if (sprite_source.z==3. ? c.rgb!=vec3(0.) : c.a>=.5) return true;
    }
    return false;
}
// Sample the silhouette before compositing to avoid picking up the background or an adjacent
// glyph. Four subsamples on each axis cover one output pixel.
vec4 sprite(vec2 center) {
    vec3 sum=vec3(0.);
    float alpha=0.;
    vec2 stride=1./(frame.zw*start.zw);
    for (int j=0;j<4;j++) for (int i=0;i<4;i++) {
        vec2 q=clamp(center+((vec2(i,j)+.5)*.25-.5)*stride,1./16384.,1.-1./16384.);
        if (sprite_source.z>=2.) {
            vec4 texel=texelFetch(atlas,ivec2(sprite_source.xy+floor(q*start.zw*16.)),0);
            if (sprite_source.z==3.) {
                // In additive mode STP texels add light without hiding the background,
                // including at glyph edges.
                if (texel.rgb==vec3(0.)) continue;
                if (texel.a<=242./255.) { sum+=texel.rgb; continue; }
            } else if (texel.a<.5) continue;
            sum+=texel.rgb;
        } else {
            int c=color(q);
            if (c==0) continue;
            sum+=vec3(c&31,(c>>5)&31,(c>>10)&31)*(8./255.);
            if (int(palette.w)==HD_MODE_INK && (c&32768)!=0) continue;
        }
        alpha++;
    }
    return vec4(modulation.rgb*sum/(int(palette.w)==HD_MODE_INK ? 16. : max(1.,alpha)),alpha/16.);
}

vec3 page_without_text(vec2 p) {
    vec3 sum=vec3(0.);
    for (int j=0;j<3;j++) for (int i=0;i<3;i++) {
        vec2 q=clamp(p+(vec2(i,j)-1.)/(3.*frame.zw),vec2(.001),dimensions-.001);
        sum+=textureLod(background,q/dimensions,0.).rgb;
    }
    return sum/9.;
}
void main() {
    // At half a pixel the rasterizer may include the far edge. A coordinate of one would read
    // the adjacent atlas row and the wrong visibility IDs. Use the same interior point for all
    // three reads, even when mirrored.
    vec2 local = clamp(point, 1./16384., 1.-1./16384.);
    int type = int(palette.w);
    if (type==HD_MODE_LABEL) {
        if (!foreground(point,1./(frame.zw*start.zw))) discard;
        result=vec4(original_pixel(),1.);
        return;
    }
    bool moved=any(notEqual(start,end));
    bool film=type==HD_MODE_ELEMENT && palette.x==64. && palette.y==265. && start.z==128.;
    bool photo=film && local.x>.125 && local.x<.86;
    // Test filmstrip holes before either mask so the map remains stationary. At texel
    // boundaries, page and pattern offsets may round in opposite directions. Use the same cell
    // for all three discrete reads of a moving tile. Keep RGB sampling continuous.
    vec2 cell=local;
    if (type==HD_MODE_TILE && moved && start.zw==end.zw && abs(pattern.zw)==start.zw)
        cell=(min(floor(local*start.zw+.0001),start.zw-1.)+.5)/start.zw;
    int raw = type==HD_MODE_TILE || type==HD_MODE_SHADOW || (film && !photo) ? color(cell) : 1;
    if (pass_index!=0) {
        if (raw==0 || type==HD_MODE_PORTRAIT || type==HD_MODE_TEXT_PAGE) discard;
        // A bounding box must not hide visible draws through holes in a letter or between
        // cars.
        if (type==HD_MODE_CANVAS) {
            if (sprite_source.z==2. && palette.x==832.) {
                // The underlying layer samples filtered color. Exclude PAL texels touched by
                // the HD fringe as well.
                if (!foreground(point,(.5+1./frame.zw)/start.zw)) discard;
            } else if (sprite_source.z==2.) {
                ivec2 uv=ivec2(sprite_source.xy+floor(local*start.zw*16.));
                if (texelFetch(atlas,uv,0).a<.5) discard;
            } else if (color(local)==0) discard;
        }
        result=vec4(draw_id/255.,moved ? 1. : 0.,0.,1.);
        return;
    }
    if (type==HD_MODE_PANEL_BACKGROUND) {
        result=texelFetch(background,ivec2(gl_FragCoord.xy),0);
        return;
    }
    if (type==HD_MODE_INK) {
        result=sprite(local);
        return;
    }
    if (type==HD_MODE_SHADOW) {
        if (raw==0) discard;
        // For a stationary frame the filtered surface already includes the shadow.
        if (!moved && identical()) {
            result=vec4(original_pixel(),1.);
            return;
        }
        vec3 tint=vec3(raw&31,(raw>>5)&31,(raw>>10)&31)*modulation.rgb*(8./255.);
        result=vec4(tint,(raw&32768)!=0 ? .5 : 1.);
        return;
    }
    vec2 a = start.xy+local*start.zw;
    vec2 b = end.xy+local*end.zw;
    // During vertical scrolling the outer film rails stay fixed. Their filtered edges include
    // some map color.
    if (film && start.x==end.x && min(local.x,1.-local.x)*start.z<1. && identical()) {
        result=vec4(original_pixel(),1.);
        return;
    }
    if (raw==0) {
        // An HD edge can extend beyond its transparent PAL mask. Preserve the stationary
        // fringe while letting the background move through it.
        if (type==HD_MODE_TILE && !moved && modulation.a>0. && identical()) {
            if (visible(a+vec2(1.,0.),0) || visible(a-vec2(1.,0.),0) ||
                visible(a+vec2(0.,1.),0) || visible(a-vec2(0.,1.),0)) {
                result=vec4(original_pixel(),1.);
                return;
            }
        }
        discard;
    }
    if (type==HD_MODE_TEXT_PAGE || type==HD_MODE_GLYPH) {
        vec2 p=mix(a,b,phase);
        bool in_front=start_mask(p).r>0.;
        if (type==HD_MODE_TEXT_PAGE) result=vec4(in_front ? original_pixel() : page_without_text(p),1.);
        else {
            if (in_front) discard;
            result=sprite(local);
        }
        return;
    }
    if (type==HD_MODE_CANVAS) {
        result=sprite(local);
        if (result.a>0. && !moved && identical() && !moving(a))
            result=vec4(original_pixel(),1.);
        return;
    }
    // At a texel boundary the pattern and PAL mask can select different neighbors. Preserve
    // filtered stationary pixels when both frames agree. A moving draw can reveal its
    // background even when its endpoint colors match.
    if (type==HD_MODE_TILE && !moved && !moving(a) && identical()) {
        result=vec4(original_pixel(),1.);
        return;
    }
    bool va = visible(start.xy+cell*start.zw,0);
    bool vb = visible(end.xy+cell*end.zw,1) && modulation.a>0.;
    // Keep the first page's silhouette above the map. Avoid rebuilding an opaque atlas edge if
    // both masks show the layer beneath.
    if (type==HD_MODE_TILE && !moved && !va && !vb &&
        start_mask(a).r*255.<draw_id-.5) discard;
    if ((type==HD_MODE_BLOCK || type==HD_MODE_LINE) && va && !moved) {
        result=vec4(original_pixel(),1.);
        return;
    }
    if (type==HD_MODE_RESULTS) {
        if (!va && !vb) discard;
        if (va && !moved) {
            result=vec4(original_pixel(),1.);
            return;
        }
        vec2 source=va ? a : b;
        vec3 rgb=va ? textureLod(previous_frame,position(a),0.).rgb
                    : textureLod(next_frame,position(b),0.).rgb;
        float alpha=smoothstep(.025,.115,distance(rgb,support(source)));
        result=vec4(rgb,alpha);
        return;
    }
    if (results!=0 && type==HD_MODE_TILE && palette.x==960. && !va) {
        result=vec4(support(a),1.);
        return;
    }
    if (type==HD_MODE_BACKGROUND) {
        // Clear the moving draw and its FXAA fringe. Keep all other pixels intact, including
        // the edges of stationary letters.
        vec2 d=vec2(1.,0.);
        bool erase=moving(a) || (!identical() && (moving(a+d) || moving(a-d)
                               || moving(a+d.yx) || moving(a-d.yx)));
        vec3 rgb=erase ? backdrop(a) : original_pixel();
        result=vec4(rgb,1.);
        return;
    }
    if (type==HD_MODE_ELEMENT) {
        if (!va && !vb) discard;
        vec2 p=va ? a : b;
        vec3 rgb=va ? (moved ? textureLod(previous_frame,position(a),0.).rgb : original_pixel())
                    : textureLod(next_frame,position(b),0.).rgb;
        // The filmstrip contains an opaque photo at its center. Only the side perforations
        // reveal the map.
        if (!photo && distance(rgb,backdrop(p))<(copy_mode!=0 ? .012 : .09)) discard;
        result=vec4(rgb,1.);
        return;
    }
    if (type==HD_MODE_PORTRAIT) {
        vec2 p=mix(a,b,phase);
        if (any(lessThan(p,pattern.xy)) || any(greaterThanEqual(p,pattern.zw))) discard;
        result=vec4(textureLod(previous_frame,position(a),0.).rgb,1.);
        return;
    }
    vec3 native_color = vec3(raw&31,(raw>>5)&31,(raw>>10)&31)*modulation.rgb*(8./255.);
    vec3 rgb = native_color;
    if (va) {
        rgb = textureLod(previous_frame,position(a),0.).rgb;
        if (vb) {
            vec3 end_color = textureLod(next_frame,position(b),0.).rgb;
            // FXAA can extend one pixel beyond the adjacent draw's mask. Prefer the intact
            // side on a newly exposed edge.
            if (type==HD_MODE_TILE && distance(rgb,end_color)<.19) rgb=mix(rgb,end_color,phase);
            else if (type==HD_MODE_TILE && distance(end_color,native_color)+.08<distance(rgb,native_color)) rgb=end_color;
        }
    } else if (vb) rgb=textureLod(next_frame,position(b),0.).rgb;
    // White text is already antialiased. Let the stationary background show through the gaps
    // as the line moves.
    if (type==HD_MODE_LINE && any(notEqual(start.xy,end.xy)) && max(max(rgb.r,rgb.g),rgb.b)<.30)
        discard;
    result=vec4(rgb,1.);
}
