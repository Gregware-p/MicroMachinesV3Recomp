#version 330 core
uniform sampler2D precedent, suivant, champ;
uniform float phase, chute;
uniform vec4 zone;
uniform bool superpose;
uniform int zoom;
uniform vec4 cadreA, cadreB;
uniform sampler2D reference;
uniform vec2 axe;
uniform vec4 bandes[64];
uniform sampler2D masques;
uniform vec4 ecran;
uniform vec4 collection;
in vec2 uv;
out vec4 resultat;

bool dedans(vec2 p) {
    float y = (axe.x-p.y)*axe.y;
    if (y<0. || y>=64.) return false;
    vec4 bord = bandes[int(y)];
    return (p.x>=bord.x && p.x<bord.y) || (p.x>=bord.z && p.x<bord.w);
}

bool couvert(vec2 p) {
    ivec2 q=ivec2(clamp((p-ecran.xy)*ecran.zw,vec2(0.),vec2(319.,255.)));
    return texelFetch(masques,q,0).r>0.;
}

// Le jeu recadre la carte par paires de lignes dans la page de la loupe.
// La monture monte mais la carte grossie défile dans l'autre sens.
float origineCarte(float y) {
    return y-2.*floor(2.*y/3.);
}

vec3 verre(vec2 p,vec2 relatif) {
    float unite=1./(ecran.w*float(textureSize(precedent,0).y));
    float bord=(collection.w-collection.z)*unite;
    float carte=(origineCarte(collection.w)-origineCarte(collection.z))*unite;
    vec2 a=uv-vec2(0.,phase*bord);
    vec2 b=uv+vec2(0.,(1.-phase)*bord);
    vec3 cadreA=textureLod(precedent,a,0.).rgb;
    vec3 cadreB=textureLod(suivant,b,0.).rgb;
    // La monture est opaque. Le bord intérieur est crénelé en PAL.
    float rayon=length(relatif/vec2(72.,68.));
    if (rayon>=1. || (rayon>.95 && distance(cadreA,cadreB)<.05))
        return cadreB;
    vec3 haut=textureLod(suivant,uv+vec2(0.,(1.-phase)*carte),0.).rgb;
    vec3 bas=textureLod(precedent,uv-vec2(0.,phase*carte),0.).rgb;
    return relatif.y<0. ? haut : bas;
}

// Le reflet blanc de la loupe est composé à demi-intensité. Mesurer
// sa couverture sur la loupe vide pour ne pas le déplacer avec l'auto.
float reflet(vec2 p,vec3 vide) {
    if (p.x<116. || p.x>=168. || p.y<96. || p.y>=137.) return 0.;
    return smoothstep(91./255.,123./255.,min(vide.r,min(vide.g,vide.b)));
}

// Une entrée rapide excède la portée du champ optique. Replacer la
// silhouette sur la vue vide, sans déplacer le motif de la carte avec elle.
vec3 defilement(vec2 p, float dx, bool grande) {
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    vec3 fond=texelFetch(reference,pixel,0).rgb;
    bool sortante=!grande && p.x<188.+abs(dx)+22.;
    float trajet=dx*(sortante ? -phase : 1.-phase);
    vec2 q=uv+vec2(trajet/ecran.z/float(textureSize(precedent,0).x),0.);
    if (p.x+trajet>=320.) return fond;
    if (grande) {
        // Le cerclage et le reflet restent devant la voiture.
        vec2 centre=vec2(109.5,152.);
        if (length((p-centre)/vec2(72.,69.))>1. ||
            length((p+vec2(trajet,0.)-centre)/vec2(72.,69.))>1.) return fond;
    } else if (p.x+trajet<186.) return fond;
    vec3 objet=sortante ? textureLod(precedent,q,0.).rgb : textureLod(suivant,q,0.).rgb;
    vec3 vide=textureLod(reference,q,0.).rgb;
    if (distance(objet,vide)<=.005) return fond;
    if (grande) {
        float source=.5*reflet(p+vec2(trajet,0.),vide);
        vec3 blanc=vec3(248./255.);
        objet=clamp((objet-source*blanc)/(1.-source),0.,1.);
        objet=mix(objet,blanc,.5*reflet(p,fond));
    }
    return objet;
}

void main() {
    if (any(lessThan(uv,zone.xy)) || any(greaterThan(uv,zone.zw)) ||
        (chute==0. && axe.y>0. && !dedans(uv))) {
        if (superpose) discard;
        resultat = vec4(texelFetch(precedent,ivec2(gl_FragCoord.xy),0).rgb,1.);
        return;
    }
    if (chute>0.) {
        // Projeter la pose entrante, plus complète que la pose de départ
        // encore coupée par le bord supérieur. Le décor reste sur place.
        vec3 a = texelFetch(precedent,ivec2(gl_FragCoord.xy),0).rgb;
        vec2 p = (gl_FragCoord.xy-ecran.xy)*ecran.zw / vec2(640.,256.);
        vec2 q = p+vec2(0.,chute*(1.-phase));
        vec3 fond = textureLod(reference,p,0.).rgb;
        vec3 objet = textureLod(reference,q+vec2(.5,0.),0.).rgb;
        float delta = distance(objet,textureLod(reference,q,0.).rgb);
        if (distance(fond,a)<.05) fond=a;
        resultat = vec4(couvert(gl_FragCoord.xy) ? a : mix(fond,objet,smoothstep(.002,.022,delta)),1.);
        return;
    }
    if (collection.w>0.) {
        vec2 p=(gl_FragCoord.xy-ecran.xy)*ecran.zw;
        float hauteur=mix(collection.z,collection.w,phase);
        vec2 relatif=p-vec2(109.5,hauteur+80.5);
        float rayon=length(relatif/vec2(77.,81.));
        if (p.y<min(collection.z,collection.w)-1. || (p.x>=188. && p.y<144.) ||
            (p.x<188. && relatif.y<0. && rayon>1.02)) {
            resultat=texelFetch(precedent,ivec2(gl_FragCoord.xy),0);
            return;
        }
        if (collection.z!=collection.w) {
            if (rayon<=1.) {
                resultat=vec4(verre(p,relatif),1.);
                return;
            }
        } else if (collection.x!=0. && (p.y<200. || p.x<186.)) {
            bool grande=p.x<186.;
            float dx=grande ? collection.y : collection.x;
            resultat=dx==0. ? texelFetch(precedent,ivec2(gl_FragCoord.xy),0)
                            : vec4(defilement(p,dx,grande),1.);
            return;
        }
    }
    if (zoom!=0) {
        // Utiliser la vue la plus détaillée. Le cadre interpolé peut
        // partir d'un simple point. Les pixels du décor ne suivent pas
        // le changement d'échelle, même entre les bras de la manette.
        vec4 cadre = mix(cadreA,cadreB,phase);
        vec4 source = zoom>0 ? cadreB : cadreA;
        vec2 p = source.xy + (uv-cadre.xy) * source.zw / cadre.zw;
        if (!dedans(p)) {
            ivec2 q = ivec2(gl_FragCoord.xy);
            resultat = vec4(zoom>0 ? texelFetch(precedent,q,0).rgb : texelFetch(suivant,q,0).rgb,1.);
            return;
        }
        vec3 gauche = textureLod(precedent,p,0.).rgb;
        vec3 droite = textureLod(suivant,p,0.).rgb;
        vec3 objet = zoom>0 ? droite : gauche;
        vec3 fond = texelFetch(reference,ivec2(gl_FragCoord.xy),0).rgb;
        float ecart = distance(objet,textureLod(reference,p,0.).rgb);
        // Depuis la prise de référence un bouton peut avoir changé de
        // couleur. Si les deux vues s'accordent ici et au point projeté,
        // conserver le pixel actuel sans entraîner le bouton dans le zoom.
        vec3 a = texelFetch(precedent,ivec2(gl_FragCoord.xy),0).rgb;
        vec3 b = texelFetch(suivant,ivec2(gl_FragCoord.xy),0).rgb;
        if (a==b && (ecart<.005 || gauche==droite)) {
            resultat = vec4(a,1.);
            return;
        }
        resultat = vec4(mix(fond,objet,smoothstep(.005,.045,ecart)),1.);
        return;
    }
    vec2 pixel = 1. / vec2(textureSize(precedent, 0));
    vec2 d = texture(champ, uv).xy * pixel;
    // Pour un multiple > 2, remonter de la phase voulue au champ du milieu.
    vec3 vitesse = texture(champ, uv + (.5 - phase) * d).xyz;
    d = vitesse.xy * pixel;
    vec3 a = texelFetch(precedent, ivec2(gl_FragCoord.xy), 0).rgb;
    vec3 b = texelFetch(suivant, ivec2(gl_FragCoord.xy), 0).rgb;
    if (ecran.z>0. && collection.w==0. && (couvert(gl_FragCoord.xy) ||
                       couvert(gl_FragCoord.xy-phase*vitesse.xy) ||
                       couvert(gl_FragCoord.xy+(1.-phase)*vitesse.xy))) {
        resultat=vec4(a,1.);
        return;
    }
    vec3 gauche = textureLod(precedent, uv - phase * d, 0.).rgb;
    vec3 droite = textureLod(suivant, uv + (1. - phase) * d, 0.).rgb;
    // Pas de déplacement artificiel de l'interface. Si les deux motifs
    // ne se correspondent pas (découverte, coupure), retenir le plus proche.
    // Rejeter localement le vecteur si le motif immobile correspond mieux
    // (compteurs translucides, par exemple). Aucune zone d'écran prédéfinie.
    float fixe = length(a-b);
    float mobile = length(gauche-droite);
    int voisinsFixes = 0;
    for (int i=0; i<4; ++i) {
        vec2 p = uv + pixel * vec2(i==0 ? -1 : i==1 ? 1 : 0, i==2 ? -1 : i==3 ? 1 : 0);
        float ecart = length(textureLod(precedent, p, 0.).rgb - textureLod(suivant, p, 0.).rgb);
        fixe += ecart;
        // Un bord fixe peut longer une surface en mouvement. Exiger
        // aussi deux voisins stables, sans figer un point isolé.
        if (ecart < .0001) voisinsFixes++;
        mobile += length(textureLod(precedent, p - .5*d, 0.).rgb -
                         textureLod(suivant, p + .5*d, 0.).rgb);
    }
    if ((a==b && voisinsFixes>=2) || fixe < .025 || fixe < .85 * mobile) {
        resultat = vec4(mix(a,b,phase), 1.);
        return;
    }
    float conflit = max(smoothstep(.15, .45, length(gauche - droite)),
                        smoothstep(.10, .22, vitesse.z));
    vec3 couleur = mix(gauche, droite, phase);
    vec3 proche = phase <= .5 ? a : b;
    // Limiter les bavures sur les contours fixes traversés par le décor.
    float stable = (1. - smoothstep(.05,.28,length(a-b))) *
                   smoothstep(.06,.25,length(couleur - mix(a,b,phase)));
    vec3 repli = mix(mix(a,b,phase), proche, smoothstep(.24,.55,length(a-b)));
    resultat = vec4(mix(couleur, repli, max(stable, conflit)), 1.);
}
