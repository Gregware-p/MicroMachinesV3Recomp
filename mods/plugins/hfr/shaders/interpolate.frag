#version 330 core
uniform sampler2D previous_frame, next_frame, flow;
uniform float phase, drop;
uniform vec4 zone;
uniform bool overlaid;
uniform int zoom;
uniform vec4 start_rect, end_rect;
uniform sampler2D reference;
uniform vec2 axis;
uniform vec4 bands[64];
uniform sampler2D masks;
uniform vec4 screen;
uniform vec4 collection;
in vec2 uv;
out vec4 result;

bool inside(vec2 p) {
    float y = (axis.x-p.y)*axis.y;
    if (y<0. || y>=64.) return false;
    vec4 edge = bands[int(y)];
    return (p.x>=edge.x && p.x<edge.y) || (p.x>=edge.z && p.x<edge.w);
}

bool covered(vec2 p) {
    ivec2 size=textureSize(masks,0);
    vec2 local=(p-screen.xy)*screen.zw/vec2(320.,256.);
    ivec2 q=clamp(ivec2(local*vec2(size)),ivec2(0),size-1);
    return any(notEqual(texelFetch(masks,q,0).rg,vec2(0.)));
}

// The game crops the map in row pairs on the magnifier page. The rim rises while the magnified
// map scrolls the other way.
float map_origin(float y) {
    return y-2.*floor(2.*y/3.);
}

vec3 lens_color(vec2 p,vec2 relative_pos) {
    float unit=1./(screen.w*float(textureSize(previous_frame,0).y));
    float edge=(collection.w-collection.z)*unit;
    float map_offset=(map_origin(collection.w)-map_origin(collection.z))*unit;
    vec2 a=uv-vec2(0.,phase*edge);
    vec2 b=uv+vec2(0.,(1.-phase)*edge);
    vec3 start_rim=textureLod(previous_frame,a,0.).rgb;
    vec3 end_rim=textureLod(next_frame,b,0.).rgb;
    // The rim is opaque with a stepped inner edge at PAL resolution.
    float radius=length(relative_pos/vec2(72.,68.));
    if (radius>=1. || (radius>.95 && distance(start_rim,end_rim)<.05))
        return end_rim;
    vec3 top=textureLod(next_frame,uv+vec2(0.,(1.-phase)*map_offset),0.).rgb;
    vec3 bottom=textureLod(previous_frame,uv-vec2(0.,phase*map_offset),0.).rgb;
    return relative_pos.y<0. ? top : bottom;
}

// The white lens reflection blends at half intensity. Measure its coverage on the empty lens
// so it stays fixed as the car moves.
float reflection(vec2 p,vec3 empty_color) {
    if (p.x<116. || p.x>=168. || p.y<96. || p.y>=137.) return 0.;
    return smoothstep(91./255.,123./255.,min(empty_color.r,min(empty_color.g,empty_color.b)));
}

// A fast entrance exceeds the flow field's range. Move the silhouette over the empty view
// while keeping the map pattern in place.
vec3 scroll(vec2 p, float dx, bool large_car) {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    vec3 background=texelFetch(reference,pixel,0).rgb;
    bool outgoing=!large_car && p.x<188.+abs(dx)+22.;
    float travel=dx*(outgoing ? -phase : 1.-phase);
    vec2 q=uv+vec2(travel/screen.z/float(textureSize(previous_frame,0).x),0.);
    if (p.x+travel>=320.) return background;
    if (large_car) {
        // Keep the rim and reflection in front of the car.
        vec2 center=vec2(109.5,152.);
        if (length((p-center)/vec2(72.,69.))>1. ||
            length((p+vec2(travel,0.)-center)/vec2(72.,69.))>1.) return background;
    } else if (p.x+travel<186.) return background;
    vec3 object_color=outgoing ? textureLod(previous_frame,q,0.).rgb : textureLod(next_frame,q,0.).rgb;
    vec3 empty_color=textureLod(reference,q,0.).rgb;
    if (distance(object_color,empty_color)<=.005) return background;
    if (large_car) {
        float source=.5*reflection(p+vec2(travel,0.),empty_color);
        vec3 white=vec3(248./255.);
        object_color=clamp((object_color-source*white)/(1.-source),0.,1.);
        object_color=mix(object_color,white,.5*reflection(p,background));
    }
    return object_color;
}

void main() {
    if (any(lessThan(uv,zone.xy)) || any(greaterThan(uv,zone.zw)) ||
        (drop==0. && axis.y>0. && !inside(uv))) {
        if (overlaid) discard;
        result = vec4(texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0).rgb,1.);
        return;
    }
    if (drop>0.) {
        // Project the incoming frame because the top edge still clips the starting frame.
        // Leave the background stationary.
        vec3 a = texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0).rgb;
        vec2 p = (gl_FragCoord.xy-screen.xy)*screen.zw / vec2(640.,256.);
        vec2 q = p+vec2(0.,drop*(1.-phase));
        vec3 background = textureLod(reference,p,0.).rgb;
        vec3 object_color = textureLod(reference,q+vec2(.5,0.),0.).rgb;
        float delta = distance(object_color,textureLod(reference,q,0.).rgb);
        if (distance(background,a)<.05) background=a;
        result = vec4(covered(gl_FragCoord.xy) ? a : mix(background,object_color,smoothstep(.002,.022,delta)),1.);
        return;
    }
    if (collection.w>0.) {
        vec2 p=(gl_FragCoord.xy-screen.xy)*screen.zw;
        float height=mix(collection.z,collection.w,phase);
        vec2 relative_pos=p-vec2(109.5,height+80.5);
        float radius=length(relative_pos/vec2(77.,81.));
        if (p.y<min(collection.z,collection.w)-1. || (p.x>=188. && p.y<144.) ||
            (p.x<188. && relative_pos.y<0. && radius>1.02)) {
            result=texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0);
            return;
        }
        if (collection.z!=collection.w) {
            if (radius<=1.) {
                result=vec4(lens_color(p,relative_pos),1.);
                return;
            }
        } else if (collection.x!=0. && (p.y<200. || p.x<186.)) {
            bool large_car=p.x<186.;
            float dx=large_car ? collection.y : collection.x;
            result=dx==0. ? texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0)
                            : vec4(scroll(p,dx,large_car),1.);
            return;
        }
    }
    if (zoom!=0) {
        // Sample the more detailed view. The interpolated frame may start at a single point.
        // Background pixels keep their scale even between the controller grips.
        vec4 frame = mix(start_rect,end_rect,phase);
        vec4 source = zoom>0 ? end_rect : start_rect;
        vec2 p = source.xy + (uv-frame.xy) * source.zw / frame.zw;
        if (!inside(p)) {
            ivec2 q = ivec2(gl_FragCoord.xy);
            result = vec4(zoom>0 ? texelFetch(previous_frame,q,0).rgb : texelFetch(next_frame,q,0).rgb,1.);
            return;
        }
        vec3 left = textureLod(previous_frame,p,0.).rgb;
        vec3 right = textureLod(next_frame,p,0.).rgb;
        vec3 object_color = zoom>0 ? right : left;
        vec3 background = texelFetch(reference,ivec2(gl_FragCoord.xy),0).rgb;
        float difference = distance(object_color,textureLod(reference,p,0.).rgb);
        // A button may have changed color since the reference capture. If both views agree
        // here and at the projected point, keep this pixel so the button stays out of the
        // zoom.
        vec3 a = texelFetch(previous_frame,ivec2(gl_FragCoord.xy),0).rgb;
        vec3 b = texelFetch(next_frame,ivec2(gl_FragCoord.xy),0).rgb;
        if (a==b && (difference<.005 || left==right)) {
            result = vec4(a,1.);
            return;
        }
        result = vec4(mix(background,object_color,smoothstep(.005,.045,difference)),1.);
        return;
    }
    vec2 pixel = 1. / vec2(textureSize(previous_frame, 0));
    vec2 d = texture(flow, uv).xy * pixel;
    // For multipliers above two, trace the requested phase back to the midpoint flow field.
    vec3 velocity = texture(flow, uv + (.5 - phase) * d).xyz;
    d = velocity.xy * pixel;
    vec3 a = texelFetch(previous_frame, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 b = texelFetch(next_frame, ivec2(gl_FragCoord.xy), 0).rgb;
    if (screen.z>0. && collection.w==0. && (covered(gl_FragCoord.xy) ||
                       covered(gl_FragCoord.xy-phase*velocity.xy) ||
                       covered(gl_FragCoord.xy+(1.-phase)*velocity.xy))) {
        result=vec4(a,1.);
        return;
    }
    vec3 left = textureLod(previous_frame, uv - phase * d, 0.).rgb;
    vec3 right = textureLod(next_frame, uv + (1. - phase) * d, 0.).rgb;
    // Preserve static UI without fixed screen regions. At a reveal or cut, prefer the nearer
    // frame when patterns disagree. Reject motion locally if the stationary pattern matches
    // better, as on translucent counters.
    float static_error = length(a-b);
    float motion_error = length(left-right);
    int stable_neighbors = 0;
    for (int i=0; i<4; ++i) {
        vec2 p = uv + pixel * vec2(i==0 ? -1 : i==1 ? 1 : 0, i==2 ? -1 : i==3 ? 1 : 0);
        float difference = length(textureLod(previous_frame, p, 0.).rgb - textureLod(next_frame, p, 0.).rgb);
        static_error += difference;
        // A stationary edge can border a moving surface. Require two stable neighbors to avoid
        // freezing an isolated pixel.
        if (difference < .0001) stable_neighbors++;
        motion_error += length(textureLod(previous_frame, p - .5*d, 0.).rgb -
                         textureLod(next_frame, p + .5*d, 0.).rgb);
    }
    if ((a==b && stable_neighbors>=2) || static_error < .025 || static_error < .85 * motion_error) {
        result = vec4(mix(a,b,phase), 1.);
        return;
    }
    float conflict = max(smoothstep(.15, .45, length(left - right)),
                        smoothstep(.10, .22, velocity.z));
    vec3 color = mix(left, right, phase);
    vec3 nearest = phase <= .5 ? a : b;
    // Limit smearing where the background moves past stationary edges.
    float stable = (1. - smoothstep(.05,.28,length(a-b))) *
                   smoothstep(.06,.25,length(color - mix(a,b,phase)));
    vec3 fallback = mix(mix(a,b,phase), nearest, smoothstep(.24,.55,length(a-b)));
    result = vec4(mix(color, fallback, max(stable, conflict)), 1.);
}
