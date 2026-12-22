#version 330 core
uniform sampler2D precedent, suivant, support, relief;
uniform usampler2D memoire;
uniform vec4 limites;
uniform int passe, plans2d;
in vec2 point,uv;
in vec3 couleur;
flat in ivec3 palette;
out vec4 resultat;

int lire(ivec2 x) {
    return int(texelFetch(memoire,x&ivec2(1023,511),0).r);
}

bool stable(ivec2 pixel) {
    ivec2 p=clamp(pixel,ivec2(0),textureSize(precedent,0)-1);
    return texelFetch(precedent,p,0).rgb==texelFetch(suivant,p,0).rgb;
}

void main() {
    if (passe==0) {
        if (any(lessThan(point,limites.xy)) || any(greaterThan(point,limites.zw))) {
            if (plans2d!=0) discard;
            resultat=texelFetch(precedent,ivec2(gl_FragCoord.xy),0);
        } else {
            vec2 q=point/vec2(320,256);
            vec2 d=.25/vec2(textureSize(relief,0));
            vec2 p=vec2(q.x,1.-q.y);
            vec4 objet=.25*(textureLod(relief,p+d,0.)+textureLod(relief,p-d,0.)+
                              textureLod(relief,p+vec2(d.x,-d.y),0.)+
                              textureLod(relief,p+vec2(-d.x,d.y),0.));
            // Le support brut précède le filtrage de la page. Ne pas
            // l'insérer entre deux pixels identiques du décor déjà filtré.
            // La couverture du modèle prime, même entre deux poses vides.
            ivec2 pixel=ivec2(gl_FragCoord.xy);
            vec3 a=texelFetch(precedent,pixel,0).rgb;
            vec3 fond=textureLod(support,point/vec2(640,256),0.).rgb;
            if (stable(pixel)) {
                if (objet.a==0.) {
                    if (plans2d!=0) discard;
                    resultat=vec4(a,1.);
                    return;
                }
                // Les boutons d'un modèle peuvent rester immobiles pendant
                // qu'un autre côté pivote. Exiger une surface déjà présente
                // et un voisinage identique avant de réutiliser ce détail.
                if (distance(a,fond)>.1 &&
                    stable(pixel+ivec2(1,0)) && stable(pixel-ivec2(1,0)) &&
                    stable(pixel+ivec2(0,1)) && stable(pixel-ivec2(0,1))) {
                    resultat=vec4(a,1.);
                    return;
                }
            }
            resultat=vec4(objet.rgb+(1.-objet.a)*fond,1.);
        }
        return;
    }
    if (palette.z<0) {
        resultat=vec4(couleur,1.);
        return;
    }
    int page=palette.z, formatTex=(page>>7)&3;
    ivec2 p=ivec2(floor(uv+.0001))&255;
    ivec2 base=ivec2((page&15)*64,(page&16)*16);
    int c;
    if (formatTex>=2) c=lire(base+p);
    else {
        int bits=4<<formatTex;
        int mot=lire(base+ivec2(p.x>>(2-formatTex),p.y));
        int index=(mot>>((p.x*bits)&15))&((1<<bits)-1);
        c=lire(palette.xy+ivec2(index,0));
    }
    if (c==0) discard;
    resultat=vec4(vec3(c&31,(c>>5)&31,(c>>10)&31)*(8./255.)*couleur,1.);
    if (palette.xy==ivec2(384,137) && (c&32768)!=0) resultat*=.5;
}
