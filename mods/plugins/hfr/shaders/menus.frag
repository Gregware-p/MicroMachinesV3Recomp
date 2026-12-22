#version 330 core
// Les deux premières passes marquent l'objet visible en chaque point.
// À la présentation on prélève ses pixels déjà filtrés dans l'image native.
// Si les deux vues sont masquées, le motif indexé comble le trou.
uniform sampler2D precedent, suivant, masques, fond, atlas;
uniform usampler2D memoire;
uniform vec4 cadre;
uniform vec2 taille;
uniform int passe, copie, bilan;
uniform float phase;
in vec2 point;
flat in vec4 debut, fin, motif, palette, modulation, sourceSprite;
flat in float identifiant;
out vec4 resultat;

int lire(ivec2 p) {
    return int(texelFetch(memoire,p & ivec2(1023,511),0).r);
}
int couleur(vec2 local) {
    ivec2 p = ivec2(floor(motif.xy + local*motif.zw)) & 255;
    int page = int(palette.z);
    int profondeur = (page>>7)&3;
    ivec2 base = ivec2((page&15)*64,(page&16)*16);
    if (profondeur>=2) return lire(base+p);
    int bits = 4<<profondeur;
    int mot = lire(base+ivec2(p.x>>(2-profondeur),p.y));
    int indice = (mot >> ((p.x*bits)&15)) & ((1<<bits)-1);
    return lire(ivec2(palette.xy)+ivec2(indice,0));
}
bool visible(vec2 p, int cote) {
    if (any(lessThan(p,vec2(0))) || any(greaterThanEqual(p,taille))) return false;
    float id = texelFetch(masques,ivec2(p)+ivec2(640*cote,0),0).r;
    return abs(id*255.-identifiant)<.5;
}
vec4 masqueDepart(vec2 p) {
    ivec2 q=clamp(ivec2(p),ivec2(0),ivec2(taille)-1);
    return texelFetch(masques,q,0);
}
bool mobile(vec2 p) {
    return masqueDepart(p).g>.5;
}
vec3 pixelOriginal() {
    return texelFetch(precedent,ivec2(gl_FragCoord.xy),0).rgb;
}
bool identique() {
    return pixelOriginal()==texelFetch(suivant,ivec2(gl_FragCoord.xy),0).rgb;
}
vec2 position(vec2 p) {
    return (cadre.xy + vec2(p.x,taille.y-p.y)*cadre.zw) / vec2(textureSize(precedent,0));
}
vec3 decor(vec2 p) {
    return textureLod(fond,copie!=0 ? position(p) : p/taille,0.).rgb;
}
vec3 support(vec2 p) {
    if (bilan==2) return textureLod(suivant,position(p),0.).rgb;
    return textureLod(fond,p/vec2(640.,256.),0.).rgb;
}
// Une lettre fixe est déjà composée et lissée dans la page précédente.
// Son encre et sa frange occupent des fractions de texel PAL. Sonder le
// canevas effectivement utilisé, sans lire au-delà de ses limites.
bool premierPlan(vec2 local,vec2 pas) {
    for (int j=-1;j<=1;j++) for (int i=-1;i<=1;i++) {
        vec2 q=local+vec2(i,j)*pas;
        if (any(lessThan(q,vec2(0.))) || any(greaterThanEqual(q,vec2(1.)))) continue;
        if (sourceSprite.z<2.) {
            if (couleur(q)!=0) return true;
            continue;
        }
        vec4 c=texelFetch(atlas,ivec2(sourceSprite.xy+floor(q*debut.zw*16.)),0);
        if (sourceSprite.z==3. ? c.rgb!=vec3(0.) : c.a>=.5) return true;
    }
    return false;
}
// Échantillonner la silhouette AVANT composition. Une couleur prise dans
// une image déjà composée emporterait le décor ou la lettre voisine.
// Les quatre sous-pixels de chaque axe couvrent un pixel de sortie.
vec4 sprite(vec2 centre) {
    vec3 somme=vec3(0.);
    float alpha=0.;
    vec2 pas=1./(cadre.zw*debut.zw);
    for (int j=0;j<4;j++) for (int i=0;i<4;i++) {
        vec2 q=clamp(centre+((vec2(i,j)+.5)*.25-.5)*pas,1./16384.,1.-1./16384.);
        if (sourceSprite.z>=2.) {
            vec4 texel=texelFetch(atlas,ivec2(sourceSprite.xy+floor(q*debut.zw*16.)),0);
            if (sourceSprite.z==3.) {
                // En mode additif, les texels STP ajoutent de la lumière
                // sans occulter le décor, y compris sur le bord du glyphe.
                if (texel.rgb==vec3(0.)) continue;
                if (texel.a<=242./255.) { somme+=texel.rgb; continue; }
            } else if (texel.a<.5) continue;
            somme+=texel.rgb;
        } else {
            int c=couleur(q);
            if (c==0) continue;
            somme+=vec3(c&31,(c>>5)&31,(c>>10)&31)*(8./255.);
            if (int(palette.w)==HD_MODE_ENCRE && (c&32768)!=0) continue;
        }
        alpha++;
    }
    return vec4(modulation.rgb*somme/(int(palette.w)==HD_MODE_ENCRE ? 16. : max(1.,alpha)),alpha/16.);
}

vec3 pageSansTexte(vec2 p) {
    vec3 somme=vec3(0.);
    for (int j=0;j<3;j++) for (int i=0;i<3;i++) {
        vec2 q=clamp(p+(vec2(i,j)-1.)/(3.*cadre.zw),vec2(.001),taille-.001);
        somme+=textureLod(fond,q/taille,0.).rgb;
    }
    return somme/9.;
}
void main() {
    // À mi-pixel le raster peut inclure le bord final du rectangle.
    // Une coordonnée de 1 lirait la rangée de la tuile voisine dans
    // l'atlas et le mauvais identifiant dans les masques de visibilité.
    // Garder le même point intérieur pour les trois lectures, même en miroir.
    vec2 local = clamp(point, 1./16384., 1.-1./16384.);
    int type = int(palette.w);
    if (type==HD_MODE_LIBELLE) {
        if (!premierPlan(point,1./(cadre.zw*debut.zw))) discard;
        resultat=vec4(pixelOriginal(),1.);
        return;
    }
    bool deplace=any(notEqual(debut,fin));
    bool film=type==HD_MODE_ELEMENT && palette.x==64. && palette.y==265. && debut.z==128.;
    bool photo=film && local.x>.125 && local.x<.86;
    // La couleur de la carte derrière les perforations ne doit pas
    // suivre le film. Lire leur transparence avant les deux masques.
    // Sur la frontière de deux texels, ajouter l'origine de la page ou
    // celle du motif peut arrondir dans deux sens différents. Choisir
    // une seule cellule pour les trois lectures discrètes d'une tuile
    // en translation. Garder la position continue pour les pixels RVB.
    vec2 cellule=local;
    if (type==HD_MODE_TUILE && deplace && debut.zw==fin.zw && abs(motif.zw)==debut.zw)
        cellule=(min(floor(local*debut.zw+.0001),debut.zw-1.)+.5)/debut.zw;
    int brut = type==HD_MODE_TUILE || type==HD_MODE_OMBRE || (film && !photo) ? couleur(cellule) : 1;
    if (passe!=0) {
        if (brut==0 || type==HD_MODE_PORTRAIT || type==HD_MODE_PAGE_TEXTE) discard;
        // Une boîte englobante n'occulte pas les dessins visibles à
        // travers les vides d'une lettre ou entre deux voitures.
        if (type==HD_MODE_CANEVAS) {
            if (sourceSprite.z==2. && palette.x==832.) {
                // Le plan situé dessous prélève une couleur déjà filtrée.
                // Écarter aussi les texels PAL touchés par la frange HD.
                if (!premierPlan(point,(.5+1./cadre.zw)/debut.zw)) discard;
            } else if (sourceSprite.z==2.) {
                ivec2 uv=ivec2(sourceSprite.xy+floor(local*debut.zw*16.));
                if (texelFetch(atlas,uv,0).a<.5) discard;
            } else if (couleur(local)==0) discard;
        }
        resultat=vec4(identifiant/255.,deplace ? 1. : 0.,0.,1.);
        return;
    }
    if (type==HD_MODE_FOND_PANNEAU) {
        resultat=texelFetch(fond,ivec2(gl_FragCoord.xy),0);
        return;
    }
    if (type==HD_MODE_ENCRE) {
        resultat=sprite(local);
        return;
    }
    if (type==HD_MODE_OMBRE) {
        if (brut==0) discard;
        // Sur une pose fixe, le support filtré contient déjà l'ombre.
        if (!deplace && identique()) {
            resultat=vec4(pixelOriginal(),1.);
            return;
        }
        vec3 teinte=vec3(brut&31,(brut>>5)&31,(brut>>10)&31)*modulation.rgb*(8./255.);
        resultat=vec4(teinte,(brut&32768)!=0 ? .5 : 1.);
        return;
    }
    vec2 a = debut.xy+local*debut.zw;
    vec2 b = fin.xy+local*fin.zw;
    // Sur un déplacement vertical les rails externes du film restent
    // fixes. Leur lissage contient aussi un peu du fond de la carte.
    if (film && debut.x==fin.x && min(local.x,1.-local.x)*debut.z<1. && identique()) {
        resultat=vec4(pixelOriginal(),1.);
        return;
    }
    if (brut==0) {
        // Un bord HD peut déborder de son masque PAL transparent. Garder
        // la frange du dessin fixe sans figer le décor visible au travers.
        if (type==HD_MODE_TUILE && !deplace && modulation.a>0. && identique()) {
            if (visible(a+vec2(1.,0.),0) || visible(a-vec2(1.,0.),0) ||
                visible(a+vec2(0.,1.),0) || visible(a-vec2(0.,1.),0)) {
                resultat=vec4(pixelOriginal(),1.);
                return;
            }
        }
        discard;
    }
    if (type==HD_MODE_PAGE_TEXTE || type==HD_MODE_GLYPHE) {
        vec2 p=mix(a,b,phase);
        bool devant=masqueDepart(p).r>0.;
        if (type==HD_MODE_PAGE_TEXTE) resultat=vec4(devant ? pixelOriginal() : pageSansTexte(p),1.);
        else {
            if (devant) discard;
            resultat=sprite(local);
        }
        return;
    }
    if (type==HD_MODE_CANEVAS) {
        resultat=sprite(local);
        if (resultat.a>0. && !deplace && identique() && !mobile(a))
            resultat=vec4(pixelOriginal(),1.);
        return;
    }
    // Sur une frontière de texels, le motif et le masque PAL peuvent
    // désigner deux voisins. Garder le pixel déjà filtré des plans fixes
    // quand les deux images concordent. Un dessin mobile peut découvrir
    // son arrière-plan même si ses deux poses ont la même couleur.
    if (type==HD_MODE_TUILE && !deplace && !mobile(a) && identique()) {
        resultat=vec4(pixelOriginal(),1.);
        return;
    }
    bool va = visible(debut.xy+cellule*debut.zw,0);
    bool vb = visible(fin.xy+cellule*fin.zw,1) && modulation.a>0.;
    // La silhouette de la première page doit rester au-dessus de la
    // carte. Ne pas recréer un bord opaque avec une couleur de l'atlas
    // si les deux masques montrent le plan situé derrière.
    if (type==HD_MODE_TUILE && !deplace && !va && !vb &&
        masqueDepart(a).r*255.<identifiant-.5) discard;
    if ((type==HD_MODE_BLOC || type==HD_MODE_LIGNE) && va && !deplace) {
        resultat=vec4(pixelOriginal(),1.);
        return;
    }
    if (type==HD_MODE_RESULTAT) {
        if (!va && !vb) discard;
        if (va && !deplace) {
            resultat=vec4(pixelOriginal(),1.);
            return;
        }
        vec2 source=va ? a : b;
        vec3 rgb=va ? textureLod(precedent,position(a),0.).rgb
                    : textureLod(suivant,position(b),0.).rgb;
        float alpha=smoothstep(.025,.115,distance(rgb,support(source)));
        resultat=vec4(rgb,alpha);
        return;
    }
    if (bilan!=0 && type==HD_MODE_TUILE && palette.x==960. && !va) {
        resultat=vec4(support(a),1.);
        return;
    }
    if (type==HD_MODE_DECOR) {
        // Effacer le dessin mobile et sa frange FXAA. Les autres pixels
        // gardent leur valeur exacte, y compris au bord des lettres fixes.
        vec2 d=vec2(1.,0.);
        bool effacer=mobile(a) || (!identique() && (mobile(a+d) || mobile(a-d)
                               || mobile(a+d.yx) || mobile(a-d.yx)));
        vec3 rgb=effacer ? decor(a) : pixelOriginal();
        resultat=vec4(rgb,1.);
        return;
    }
    if (type==HD_MODE_ELEMENT) {
        if (!va && !vb) discard;
        vec2 p=va ? a : b;
        vec3 rgb=va ? (deplace ? textureLod(precedent,position(a),0.).rgb : pixelOriginal())
                    : textureLod(suivant,position(b),0.).rgb;
        // Le centre du film contient une photo opaque. Les perforations
        // latérales seules laissent apparaître le fond de la carte.
        if (!photo && distance(rgb,decor(p))<(copie!=0 ? .012 : .09)) discard;
        resultat=vec4(rgb,1.);
        return;
    }
    if (type==HD_MODE_PORTRAIT) {
        vec2 p=mix(a,b,phase);
        if (any(lessThan(p,motif.xy)) || any(greaterThanEqual(p,motif.zw))) discard;
        resultat=vec4(textureLod(precedent,position(a),0.).rgb,1.);
        return;
    }
    vec3 natif = vec3(brut&31,(brut>>5)&31,(brut>>10)&31)*modulation.rgb*(8./255.);
    vec3 rgb = natif;
    if (va) {
        rgb = textureLod(precedent,position(a),0.).rgb;
        if (vb) {
            vec3 finRGB = textureLod(suivant,position(b),0.).rgb;
            // Le FXAA peut dépasser d'un pixel le masque du dessin voisin.
            // Sur un bord découvert préférer le côté encore intact.
            if (type==HD_MODE_TUILE && distance(rgb,finRGB)<.19) rgb=mix(rgb,finRGB,phase);
            else if (type==HD_MODE_TUILE && distance(finRGB,natif)+.08<distance(rgb,natif)) rgb=finRGB;
        }
    } else if (vb) rgb=textureLod(suivant,position(b),0.).rgb;
    // Les textes blancs sont déjà lissés. Laisser le décor immobile
    // transparaître dans les espaces plutôt que le déplacer avec la ligne.
    if (type==HD_MODE_LIGNE && any(notEqual(debut.xy,fin.xy)) && max(max(rgb.r,rgb.g),rgb.b)<.30)
        discard;
    resultat=vec4(rgb,1.);
}
