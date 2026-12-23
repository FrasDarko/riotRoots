#version 450
layout(set=2,binding=0) uniform sampler2D moss;
layout(location=0) in vec3 pigment;
layout(location=1) in vec4 surface;
layout(location=2) flat in vec4 settings;
layout(location=0) out vec4 result;
float random2(vec2 xy){
    vec3 p=fract(vec3(xy.xyx)*vec3(.1031,.103,.0973));
    p+=dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
float noise(vec2 p){
    vec2 i=floor(p),u=fract(p);
    u=u*u*(3.-2.*u);
    return mix(mix(random2(i),random2(i+vec2(1,0)),u.x),
        mix(random2(i+vec2(0,1)),random2(i+1.),u.x),u.y);
}
void main(){
    float arc=surface.x, v=surface.y;
    vec3 c=pigment;
    if(settings.y==5.){
        // A thin translucent coating on the existing rock. Never replace the cliff with nursery soil.
        float page=surface.z+floor(arc/8.), n=settings.w/128.;
        vec2 tile=vec2(mod(page,n),floor(page/n));
        bool across=settings.z<0.;
        vec2 uv=vec2(fract(arc/8.),across?v:min(1.,v/.25));
        float amount=texture(moss,(tile*128.+.5+uv*127.)/settings.w).r*surface.w;
        float grain=noise(vec2(arc,v)*63.);
        float coverage=smoothstep(.04,.48,amount*(.63+.8*grain))*(1.-smoothstep(.10,.22,v));
        if(across){
            float fringe=noise(vec2(arc*11.,v*9.));
            float rim=smoothstep(.0,.08,min(v,1.-v)+.05*(fringe-.5));
            coverage=rim*smoothstep(.05,.46,amount*(.35+.65*fringe+.7*grain));
        }
        result=vec4(mix(vec3(.12,.23,.09),vec3(.59,.68,.23),amount*grain),coverage*.8);
        return;
    }
    if(settings.y==0.){
        vec2 p=vec2(arc,v);
        float grain=noise(p*72.);
        float stone=noise(p*vec2(7.,10.))*.65+noise(p*26.)*.35;
        float soil=v+.14*stone+.04*grain+.21*noise(p*vec2(1.7,3.8));
        c=mix(vec3(.42,.266,.17),vec3(.135,.137,.16),smoothstep(.15,1.56,soil));
        c*=.77+.34*stone+.11*grain+.09*step(.73,stone);
        if(settings.z>0. && v<.8){
            float page=surface.z+floor(arc/8.), n=settings.w/128.;
            vec2 tile=vec2(mod(page,n),floor(page/n));
            vec2 uv=vec2(fract(arc/8.),v/.8);
            float mask=texture(moss,(tile*128.+.5+uv*127.)/settings.w).r;
            float amount=mask*surface.w;
            vec3 green=mix(vec3(.12,.238,.137),vec3(.63,.75,.22),grain*stone+.42*amount);
            c=mix(c,green,smoothstep(.03,.38,amount+.28*(stone-.5)*amount));
        }
    } else if(settings.y==3.){
        // Coverage in continuous arc coordinates. Fade subpixel cuts at distance.
        float u=arc*100.;
        float weight=1.-smoothstep(.6,2.,fwidth(u));
        float a=u+v*v*(random2(vec2(floor(u*.14),5.))-.5)*3.;
        float variation=random2(vec2(floor(a),11.));
        float edge=.54+.46*variation-.52*abs(fract(a)-.5);
        if(v>mix(.74,edge,weight)) discard;
        c*=mix(1.,.72+variation*.6,weight);
    }
    if(settings.x==0.) c=mix(c*vec3(.61,.85,.85),vec3(.47,.67,.67),.51);
    if(settings.x==2.) c*=vec3(.51,.68,.78);
    result=vec4(c,1.);
}
