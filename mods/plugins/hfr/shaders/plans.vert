#version 330 core
uniform sampler2D dessins;
uniform vec2 taille;
uniform vec4 cadre;
uniform float phase;
uniform int passe;
out vec2 point;
flat out vec4 debut, fin, motif, palette, modulation, sourceSprite;
flat out float identifiant;
vec4 ligne(int ligne) {
    return texelFetch(dessins, ivec2(ligne,gl_VertexID/6), 0);
}
void main() {
    const vec2 coins[6] = vec2[6](vec2(0,0),vec2(0,1),vec2(1,0),
                                   vec2(1,0),vec2(0,1),vec2(1,1));
    point = coins[gl_VertexID%6];
    debut = ligne(0);
    fin = ligne(1);
    motif = ligne(2);
    palette = ligne(3);
    modulation = ligne(4);
    sourceSprite = ligne(5);
    identifiant = float(gl_VertexID/6 + 1);
    vec4 rectangle = mix(debut, fin, phase);
    // Le lissage peut déborder du canevas d'un pixel de sortie. Étendre
    // uniquement la zone testée, sans déplacer ni étirer la silhouette.
    if (int(palette.w)==HD_MODE_LIBELLE) point+=(2.*point-1.)/(cadre.zw*rectangle.zw);
    if (passe!=0 && int(palette.w)==HD_MODE_CANEVAS && palette.x==832. && sourceSprite.z==2.)
        point+=(2.*point-1.)*(.5+1./cadre.zw)/rectangle.zw;
    vec2 p = (rectangle.xy + point * rectangle.zw) / taille;
    if (passe==0) p.y = 1.-p.y;
    gl_Position = vec4(p*2.-1.,0.,1.);
}
