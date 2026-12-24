#version 450
// Positive Y points down in the world. Flower sockets use the generator's Y-up frame.
layout(location=0) in vec4 root;
layout(location=1) in vec4 support;
#ifdef SECTION
layout(location=2) in vec3 section;
#endif
#ifdef FLOWER
layout(location=2) in vec4 socket;
layout(location=3) in vec4 timing;
layout(location=4) in vec3 colour;
layout(location=5) in vec3 normal;
layout(location=6) in vec2 uv;
#endif
layout(set=1,binding=0,std140) uniform Placement {
    vec4 camera; // centre, clip units per metre
    vec4 clock; // seconds, growth front, wind, flexibility
    vec4 style; // plane, material, moss (negative for a projected walk span), atlas side
    vec4 contacts[4];
    vec4 segments[4]; // rest delta, start, length
    vec4 limits;
};
layout(location=0) out vec3 pigment;
layout(location=1) out vec4 surface;
layout(location=2) flat out vec4 settings;

float noise(float k) {
    vec3 p=fract(vec3(k)*vec3(.1031,.103,.0973));
    p+=dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
float influence(vec2 p,float flexibility){
    float x=dot(p,vec2(.95,.32)), t=clock.x;
    float wind=.52*sin(x-t*2.3)+.29*sin(.46*x-t*1.4)+.19*sin(2.1*x-t*3.1);
    float v=wind*flexibility*clock.z;
    for(int i=0;i<4;i++){
        vec4 c=contacts[i];
        if(c.z>0.) v+=c.w*(1.-smoothstep(0.,c.z,distance(p,c.xy)));
    }
    return v;
}
#ifdef FLOWER
mat2 turn(float angle){
    float c=cos(angle),s=sin(angle);
    return mat2(c,-s,s,c);
}
vec2 flower(float growth){
    float a=influence(root.xy,max(limits.x,limits.y));
    float limit=a<0.?limits.x:limits.y;
    float t=abs(a)/max(.00001,limit);
    float bend=limit<.00001?0.:t<=.8?a:sign(a)*limit*(1.-.04/(t-.6));
    float progress=smoothstep(0.,.8,growth);
    float tip=progress*(segments[3].z+segments[3].w);
    vec2 pivot=vec2(0.);
    mat2 rotation=mat2(1.);
    for(int i=0;i<4;i++){
        vec4 s=segments[i];
        mat2 r=turn(bend*.25*float(i+1));
        pivot+=r*s.xy*clamp((min(tip,socket.x)-s.z)/s.w,0.,1.);
        if(socket.x>0. && i<=int(socket.y) && tip>=s.z) rotation=r;
    }
    float size=timing.w==0.?smoothstep(0.,.03*(segments[3].z+segments[3].w),tip-socket.x)
        : smoothstep(timing.x,timing.y,timing.w==33.?growth:progress);
    if(timing.z>=0.) rotation*=turn(.07*abs(clock.z)*sin(clock.x*5.+timing.z+root.w*6.28)*uv.y);
    vec3 n=vec3(rotation*normal.xy,normal.z);
    pigment=colour*(.75+.32*max(0.,dot(n,normalize(vec3(.48,.45,1.)))))*(.89+.18*root.w);
    vec2 offset=socket.zw;
    if(limits.z>0.){
        pigment*=vec3(1.+.13*(2.*root.w-1.),1.,1.-.14*(2.*root.w-1.));
        // Keep a connected stem in the side projection as its width falls below a pixel.
        if(timing.w==0. && abs(offset.x)>0.)
            offset.x=sign(offset.x)*max(abs(offset.x),limits.z*.56/root.z);
    }
    return (pivot+rotation*offset*size)*root.z*vec2(1.,-1.);
}
#endif
void main(){
    float g=smoothstep(0.,.12,clock.y-support.w);
    settings=style;
    surface=vec4(support.z,0.,0.,g);
    vec2 p=root.xy;
#ifdef FLOWER
    p+=flower(g);
#else
    vec2 d=support.xy, t=vec2(-d.y,d.x);
    float h=root.z*g;
    float row, side=0., lean=0., light=root.w;
#ifdef SECTION
    row=section.x;
    surface.z=section.y;
    if(style.y==0. || style.y==5.) {
        // Extend the support to the bottom of the view. Fragment depth is in metres.
        float depth=row<0.?max(0.,camera.y+1./camera.w-p.y+.05):0.;
        if(style.y==5.) depth=row<0.?section.z:0.;
        surface.y=depth;
        if(style.y==5. && style.z<0.) {
            // Section depth is the distance from the rear roots to the back rim.
            float across=row<0.?1.:0.;
            p.y+=across*(-style.z)-section.z;
            surface.y=across;
        } else p.y+=depth;
        pigment=vec3(1.);
        gl_Position=vec4((p-camera.xy)*camera.zw*vec2(1.,-1.),0.,1.);
        return;
    }
#else
    if(style.y==6.){
        // Instance layout: both ends of a band, its coverage tint and growth offset.
        const vec2 quad[6]=vec2[](vec2(0,0),vec2(1,0),vec2(1,1),vec2(1,1),vec2(0,1),vec2(0,0));
        vec2 st=quad[gl_VertexIndex];
        p=mix(root.xy,root.zw,st.x);
        p.y-=st.y*max(limits.x*1.65,limits.y*1.8)*g;
        pigment=support.rgb;
        gl_Position=vec4((p-camera.xy)*camera.zw*vec2(1.,-1.),0.,1.);
        return;
    }
    bool tuft=style.y==2.;
    int blade=tuft?gl_VertexIndex/3:0;
    int v=tuft?gl_VertexIndex%3:gl_VertexIndex%9;
    float offset=tuft?(float(blade)-4.5)*.01:0.;
    float k=floor((support.z+offset)*100.);
    float variation=noise(k);
    light=variation*.67+.33*root.w;
    lean=(noise(k*5.57)-.5)*.48;
    h*=.56+.44*noise(k*2.3);
    // Each tuft shares a root, while close blades have a separate middle joint.
    const vec2 corners[9]=vec2[](vec2(-1,0),vec2(1,0),vec2(.65,.5),
        vec2(.65,.5),vec2(-.65,.5),vec2(-1,0),vec2(-.65,.5),vec2(.65,.5),vec2(0,1));
    vec2 corner=tuft?vec2(v==0?-1.:v==1?1.:0.,v==2?1.:0.):corners[v];
    row=corner.y;
    side=corner.x*(.008+.011*variation)*g;
    // Recover the support tangent from D = normalize(.35*N + .65*up).
    float lengthD=-.65*d.y+sqrt(max(0.,.1225-.4225*d.x*d.x));
    vec2 n=(lengthD*d+vec2(0.,.65))/.35;
    p+=offset*vec2(-n.y,n.x);
#endif
    float bend=clamp(influence(root.xy,clock.w)+lean,-.55,.55);
    float x=bend*(row==.5?.30:row);
    float y=sqrt(max(0.,row*row-x*x));
    p+=h*(d*y+t*x)+side*t;
    vec3 base=vec3(.115,.285,.155);
    vec3 tip=mix(vec3(.29,.64,.26),vec3(.92,.89,.34),light);
    pigment=mix(base,tip,pow(row,.85))*(.84+.24*light);
    surface.y=row;
#endif
    gl_Position=vec4((p-camera.xy)*camera.zw*vec2(1.,-1.),0.,1.);
}
