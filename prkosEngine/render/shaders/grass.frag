#version 450
layout(set=2,binding=0) uniform sampler2DArray mask;
layout(set=3,binding=0,std140) uniform Profile {
    vec4 moss;
    vec4 root;
    vec4 middle;
    vec4 tip;
    vec4 debugView;
    vec4 light;
};
layout(location=0) in vec4 uv;
layout(location=1) in vec4 info;
layout(location=0) out vec4 result;
vec3 encode(vec3 linearRGB){
    return mix(12.92*linearRGB,1.055*pow(max(linearRGB,vec3(0.)),vec3(1./2.4))-.055,greaterThan(linearRGB,vec3(.0031308)));
}
// Ground fibre stays in the local frame even when its owner moves.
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
void main(){
    vec4 alpha=texture(mask,vec3(uv.xy,max(info.z,0.)));
    float aa=clamp(.65*fwidth(alpha.r),.20,.50);
    float footprint=fwidth(uv.y);
    float handedness=sign(dFdx(uv.x));
    if(info.y<0.){
        if(alpha.x<=0.)discard;
        float e=alpha.y;
        vec2 xy=vec2(info.x,info.w);
        float fine=1.-smoothstep(.007,.03,fwidth(info.x));
        float tuft=field(xy*vec2(19.,11.));
        vec2 fibre=vec2(xy.x-.19*xy.y,xy.y+.3*xy.x);
        float leaf=field(fibre*vec2(165.,48.)+tuft*2.);
        float flecks=(.44*(tuft-.5)+.96*(leaf-.5))*fine;
        float coverage=clamp(alpha.x+flecks*alpha.x*(1.-alpha.x)*3.,0.,1.);
        vec3 base=mix(moss.rgb,root.rgb,.5*e);
        base=mix(base,middle.rgb,smoothstep(.48,.97,leaf)*fine*.44);
        result=vec4(encode(base*(1.12-.33*e+flecks*.53)),coverage*moss.w*(.55+.45*e));
        if(debugView.x>0.)result=vec4(vec3(debugView.x>1.?e:alpha.x),1.);
    }else{
        bool blade=info.z>=0.;
        float coverage=1.;
        float tone=uv.y;
        float warmth=0.;
        float relief=1.;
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
                float foot=field(vec2(info.x*33.,info.w*19.));
                float tufts=field(vec2(info.x*91.,info.w*7.+uv.y*4.));
                float contact=.042*foot+.025*tufts+.035*(1.-alpha.b);
                coverage*=smoothstep(0.,.09+contact,uv.y+.012-.44*contact);
            }
            if(debugView.w==0. && coverage<.002) discard;
            vec3 leaf=alpha.gba/max(.001,alpha.r);
            float fold=(2.*leaf.z-1.)*handedness;
            // Keep an olive interior, light the facing fold and let the thin
            // tips transmit a little warm daylight along the leaf.
            float backlight=smoothstep(.53,1.,leaf.x)*(1.-leaf.y);
            tone=clamp(leaf.x+.095*fold+.105*backlight,0.,1.);
            warmth=.50*fold+.40*(leaf.y-.5)+.46*backlight;
            relief=mix(.78,1.08,leaf.y)*mix(1.09,.79,info.w);
        }
        vec3 c=tone<.55?mix(root.rgb,middle.rgb,tone/.55):mix(middle.rgb,tip.rgb,(tone-.55)/.45);
        c*=vec3(1.+.20*warmth,1.+.035*warmth,1.-.19*warmth);
        float fibre=field(vec2(info.x*19.,info.w*13.));
        float low=1.-smoothstep(.0,.13+.14*fibre,uv.y);
        c=mix(c*relief,moss.rgb*(.61+.28*fibre),low);
        result=vec4(encode(c*(1.+tip.w*uv.w)),coverage);
    }
    result.rgb*=light.x;
    if(debugView.z>0.)result.rgb=mix(vec3(.94,.48,.12),vec3(.14,.68,.91),info.w);
    if(debugView.y>0. && abs(mod(info.x+4.,8.)-4.)<.012)result=vec4(1.,.32,.08,1.);
    if(debugView.w>0.)result=vec4(.8,1.,.26,1.);
}
