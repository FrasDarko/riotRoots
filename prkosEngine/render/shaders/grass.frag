#version 450
#extension GL_GOOGLE_include_directive : require
#include "shadow.glsl"
layout(set=2,binding=2) uniform sampler2D sunMap;
layout(set=2,binding=3) uniform sampler2D groundDepth;
layout(location=2) in vec4 receiver;
layout(set=2,binding=0) uniform sampler2DArray mask;
layout(set=2,binding=1) uniform sampler2D groundTiles;
layout(set=3,binding=0,std140) uniform Profile {
    vec4 moss;
    vec4 root;
    vec4 middle;
    vec4 tip;
    vec4 debugView;
    vec4 light; // daylight, humus, contact shadow, detail contrast
    vec4 soil; // linear tint, mix of flattened litter and dense turf
    vec4 cover; // low growth, soil exposure, edge fade, breakup
    vec4 tile; // size in metres, two offsets from the style seed, full bed length
    vec4 meadow;
    vec4 shadeTint;
    vec4 sunlight;
    vec4 lattice,size,depth,shadowTint,softness; // x selects a shared local palette for grass and flowers
    // Another colouring of the blades (prkos::grass::Palette), linear: its strength, the variation between
    // clumps and where the tips begin. A strength of 0 leaves the style's colour as it is.
    vec4 paletteRoot,paletteMiddle,paletteTip;
    vec4 atlasLight; // one over the mean light of the atlas's blades (prkos::grass::meanLight)
};
layout(location=0) in vec4 uv;
layout(location=1) in vec4 info;
layout(location=0) out vec4 result;
vec3 encode(vec3 linearRGB){
    return mix(12.92*linearRGB,1.055*pow(max(linearRGB,vec3(0.)),vec3(1./2.4))-.055,greaterThan(linearRGB,vec3(.0031308)));
}
// Coarse fields only shape the transitions between painted materials.
float grain(vec2 p){
    vec3 n=fract(vec3(p.xyx)*vec3(.1031,.103,.0973));
    n+=dot(n,n.yzx+33.33);
    return fract((n.x+n.y)*n.z);
}
float field(vec2 p){
    vec2 i=floor(p);
    vec2 f=smoothstep(vec2(0.),vec2(1.),fract(p));
    return mix(mix(grain(i),grain(i+vec2(1,0)),f.x),
               mix(grain(i+vec2(0,1)),grain(i+1.),f.x),f.y);
}
// Mirror each quadrant separately. Choose the mip before wrapping so a
// reflection or tile boundary cannot introduce a line of blurred texels.
vec3 material(vec2 p,vec2 quadrant,vec3 average,float texels){
    float level=clamp(log2(max(1.,texels)),0.,9.);
    float guard=.5*exp2(ceil(level))/1024.;
    vec2 local=1.-abs(2.*fract(.5*p)-1.);
    vec2 coord=.5*(quadrant+clamp(local,guard,1.-guard));
    vec3 paint=textureLod(groundTiles,coord,level).rgb;
    return max(vec3(0.),mix(average,paint,light.w));
}
vec3 receiveLight(vec3 c){
    if(depth.w==0.)return c;
    float s=receiver.w;
    if(depth.w==1.){
        vec4 lamps;
        latticeShadows(sunMap,sunMap,groundDepth,lattice,size.xy,receiver.xy,receiver.z,false,s,lamps);
    }
    s=clamp(s,0.,1.);
    float w=clamp(softness.x,.001,.49);
    float k=shadowTint.w*mix(s,smoothstep(.5-w,.5+w,s),softness.x);
    // This lattice represents the receiving ground. Let the tips emerge from contact.
    k*=1.-.78*max(0.,info.y);
    return c*((1.-depth.z)*mix(vec3(1.),shadowTint.rgb,.12*k)+depth.z*(1.-k));
}
vec4 ground(vec4 maskPixel){
    // Arc and depth are local to the bed. Compress very deep beds into
    // their projected span to keep the painted leaves readable from above.
    vec2 pos=vec2(info.x,-(.12*uv.w+.49*info.w));
    vec2 p=pos/tile.x+tile.yz;
    vec2 bend=vec2(field(p*2.7),field(p*2.1+7.))-.5;
    p+=.095*bend;
    // All five maps rotate or scale the same warped coordinates. Measure
    // the footprint once, before discarding the parts between brush strokes.
    float texels=768.*max(length(dFdx(p)),length(dFdy(p)));
    if(maskPixel.r<=0.)discard;
    vec3 sand=material(p*.83,vec2(0,0),vec3(.85,.49,.175),texels*.83);
    vec3 humus=material(p.yx+.39,vec2(1,0),vec3(.062,.016,.007),texels);
    vec3 litter=material(p*1.14+.7,vec2(0,1),vec3(.43,.21,.041),texels*1.14);
    // Let a second, oblique group of fans cross reflected edges. A narrow
    // blend keeps the individual brush strokes legible in the interior.
    vec3 meanTurf=vec3(.099,.217,.015);
    vec3 turf=material(p,vec2(1,1),meanTurf,texels);
    vec2 other=mat2(.76,.38,-.38,.76)*p+.41;
    vec2 border=abs(fract(p)-.5);
    float join=smoothstep(.28,.49,max(border.x,border.y)+.11*bend.y);
    if(join>0.){
        vec3 crossTurf=material(other,vec2(1,1),meanTurf,texels*length(vec2(.76,.38)));
        turf=mix(turf,crossTurf,join);
    }
    float canopy=maskPixel.b;
    float contact=maskPixel.a;
    // At a clipped bed boundary the mask still samples half a covered texel.
    // Fade to zero at the actual ends and across the projected front/back,
    // using the whole bed so an internal page boundary stays invisible.
    float ends=smoothstep(0.,.28,min(info.x,tile.w-info.x));
    float sides=smoothstep(0.,.27,min(info.w,1.-info.w));
    float edge=min(meadow.y>0.?maskPixel.r:maskPixel.g,ends*sides);
    float patchiness=field(pos*vec2(4.,6.)+tile.yz);
    float variation=.75*(patchiness-.5)+.55*bend.x+.95*(turf.g-.21);
    // The mask already holds a smooth ramp. Change its slope and break up
    // the transition with the local turf, keeping both endpoints fixed.
    float t=edge/mix(cover.z,1.,edge);
    float breakup=cover.w*clamp(2.8*variation,-1.,1.);
    float feather=t+breakup*t*(1.-t);
    float shade=clamp(.35*canopy+.60*contact,0.,1.);
    vec3 earth=soil.rgb*sand/vec3(.85,.49,.175);
    earth=mix(earth,humus,light.y*clamp(.46*feather+.82*canopy,0.,1.));
    vec3 green=turf*moss.rgb/vec3(.075,.178,.017);
    float dense=smoothstep(0.,1.,soil.w+soil.w*(1.-soil.w)*(1.8*variation+.2*canopy-.65*(1.-feather)));
    vec3 mat=mix(litter*vec3(.56,.71,.64),green,dense);
    // Density thins the whole carpet. Exposure opens clearings first in
    // the hollows between roots, preserving the darker soil under crowns.
    float hollow=clamp(.5-variation-.24*canopy+.21*(1.-feather),.15,.85);
    float clearing=smoothstep(1.-hollow-.15,1.-hollow+.15,cover.y);
    float growth=cover.x*(1.-clearing);
    vec3 base=mix(earth,mat,growth);
    base=mix(base,root.rgb,.19*canopy*growth)*(1.-light.z*shade);
    if(meadow.y>0.){
        feather=max(feather,.83*maskPixel.r);
        float shortCover=meadow.z>0.?smoothstep(1.-meadow.z-.1,1.-meadow.z+.1,patchiness):0.;
        base=mix(moss.rgb*(.82+.24*patchiness),mix(base,green,.48),shortCover);
        base*=1.-.25*shade;
        if(meadow.w==0.)feather*=shortCover;
    }
    return vec4(encode(receiveLight(base)),maskPixel.r*moss.w*feather);
}
void main(){
    if(debugView.w>1.){result=vec4(.16,.047,.015,.32);return;}
    vec4 alpha=texture(mask,vec3(uv.xy,max(info.z,0.)));
    float aa=clamp(.65*fwidth(alpha.r),.20,.50);
    float footprint=fwidth(uv.y);
    float handedness=sign(dFdx(uv.x));
    if(info.y<0.){
        result=ground(alpha);
        if(debugView.x>0.)result=vec4(vec3(debugView.x>1. || meadow.y>0.?alpha.y:alpha.x),1.);
    }else{
        bool blade=info.z>=0.;
        float coverage=1.;
        float tone=uv.y;
        float warmth=0.;
        float relief=1.;
        float inClump=1.;
        if(blade){
            // Preserve narrow tips at distance. Only a narrow contour is
            // translucent at full resolution, even against the character.
            float cutoff=root.w+.25*middle.w*(1.-uv.z);
            float silhouette=smoothstep(max(0.,cutoff-aa),min(1.,cutoff+aa),alpha.r);
            float farMix=smoothstep(.004,.045,footprint);
            coverage=mix(silhouette,alpha.r,farMix);
            // Sink roots by slightly different amounts, without cutting the
            // silhouette into a straight row of opaque blade ends.
            if(uv.y<.22){
                float foot=field(vec2(info.x*7.,info.w*5.));
                float tufts=field(vec2(info.x*15.,info.w*7.+uv.y*4.));
                float contact=.055*foot+.047*tufts+.03*(1.-alpha.b);
                coverage*=smoothstep(0.,.08+contact,uv.y+.012-.48*contact);
            }
            if(debugView.w==0. && coverage<.002) discard;
            vec3 leaf=alpha.gba/max(.001,alpha.r);
            float fold=(2.*leaf.z-1.)*handedness;
            // Keep an olive interior, light the facing fold and let the thin
            // tips transmit a little warm daylight along the leaf.
            float backlight=smoothstep(.53,1.,leaf.x)*(1.-leaf.y);
            tone=clamp(leaf.x+.095*fold+.105*backlight,0.,1.);
            warmth=.50*fold+.40*(leaf.y-.5)+.46*backlight;
            inClump=mix(.78,1.08,leaf.y);
            relief=inClump*mix(1.09,.79,info.w);
        }
        vec3 c=tone<.55?mix(root.rgb,middle.rgb,tone/.55):mix(middle.rgb,tip.rgb,(tone-.55)/.45);
        c*=vec3(1.+.20*warmth,1.+.035*warmth,1.-.19*warmth);
        c*=relief;
        if(meadow.x>0.) c*=vec3(1.+.38*uv.w,1.+.07*uv.w,1.-.34*uv.w);
        // The root blend vanishes above its longest possible reach.
        if(uv.y<.27){
            float fibre=field(vec2(info.x*19.,info.w*13.));
            float low=1.-smoothstep(.0,.13+.14*fibre,uv.y);
            c=mix(c,moss.rgb*(.61+.28*fibre),low);
        }
        if(meadow.y>0.){
            if(shadeTint.w>0.){
                c=mix(c,shadeTint.rgb,.45*(1.-smoothstep(.0,.32,tone)));
                c=mix(c,sunlight.rgb,.58*smoothstep(.72,1.,tone));
            }
            if(info.z==5. && alpha.b>.97*alpha.r && uv.y>.60){
                vec3 petal=mix(vec3(.94,.08,.04),vec3(1.,.86,.68),step(0.,uv.w));
                c=mix(vec3(1.,.54,.02),petal,step(.5*alpha.r,alpha.a));
            }
        }
        c*=1.+tip.w*uv.w;
        // Rosettes and flowers, the last two layers of a profile, keep their own colour.
        if(paletteRoot.w>0. && blade && (info.z<4. || meadow.y==0.)){
            // The clump's own height, before the wind: the bending weight is not linear in it.
            float h=clamp(uv.y,0.,1.);
            vec3 ramp=mix(paletteRoot.rgb,paletteMiddle.rgb,smoothstep(0.,.55,h));
            ramp=mix(ramp,paletteTip.rgb,smoothstep(paletteTip.w,1.,h));
            // The blades' own light and shade, without the colour of the style.
            float detail=clamp(tone*inClump*atlasLight.x,.65,1.35);
            // uv.w is one number for the whole clump, -1 to 1, from where it is rooted.
            float gain=1.+clamp(uv.w,-1.,1.)*paletteMiddle.w;
            c=mix(c,ramp*(detail*gain),paletteRoot.w);
        }
        result=vec4(encode(receiveLight(c)),coverage);
    }
    result.rgb*=light.x;
    if(debugView.z>0.)result.rgb=mix(vec3(.94,.48,.12),vec3(.14,.68,.91),info.w);
    if(debugView.y>0. && abs(mod(info.x+4.,8.)-4.)<.012)result=vec4(1.,.32,.08,1.);
    if(debugView.w>0.)result=vec4(.8,1.,.26,1.);
}
