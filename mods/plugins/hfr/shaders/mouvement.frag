#version 330 core
// Vitesse en pixels par pas PAL, mesurée au milieu du trajet.
// On cherche le même motif de part et d'autre du milieu, du grossier au fin.
uniform sampler2D precedent, suivant, champ;
uniform int niveau;
uniform vec4 zone;
in vec2 uv;
out vec4 resultat;

float ecart(vec2 d, vec2 pixel, float lod) {
    float e = 0.;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 p = uv + vec2(x,y) * (pixel * exp2(lod));
            vec3 a = textureLod(precedent, p - .5 * d * pixel, lod).rgb;
            vec3 b = textureLod(suivant,   p + .5 * d * pixel, lod).rgb;
            e += min(.35, dot(abs(a-b), vec3(.3,.5,.2)));
        }
    }
    return e / 9.;
}

void main() {
    vec2 pixel = 1. / vec2(textureSize(precedent, 0));
    vec2 marge = pixel * (4. * exp2(float(niveau)));
    if (any(lessThan(uv,zone.xy-marge)) || any(greaterThan(uv,zone.zw+marge))) {
        resultat = vec4(0.);
        return;
    }
    vec2 centre = niveau == 4 ? vec2(0.) : texture(champ, uv).xy;
    float lod = float(niveau) + max(0., round(log2(1. / (960. * pixel.x))));
    float pas = exp2(lod);
    vec2 meilleur = vec2(0.);
    float cout = ecart(meilleur, pixel, lod);
    // Les zones fixes et les surfaces uniformes conservent leurs pixels.
    if (cout > .001) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                vec2 d = centre + vec2(x,y) * pas;
                float note = ecart(d, pixel, lod) + .0025 * float(x*x+y*y);
                if (note < cout) {
                    cout = note;
                    meilleur = d;
                }
            }
        }
    }
    resultat = vec4(meilleur, cout, 1.);
}
