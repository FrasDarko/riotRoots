#version 450
layout(location=0) in vec4 root;
layout(location=1) in vec4 card; // arc, v, distance from walk in metres, edge
layout(location=2) in vec4 data; // tint, height, atlas or moss U, depth
layout(set=1,binding=0,std140) uniform Placement {
    vec4 camera;
    vec4 wind;
    vec4 owner; // translation, projected half-span, number of actors
    vec4 feet[4][16]; // current contact followed by 15 samples over 0.60 s
};
layout(location=0) out vec4 uv;
layout(location=1) out vec4 info;
// Accumulate the strongest pressure on each side independently. An old
// contact fades in world space even if the actor stops or turns around.
vec2 deflect(vec2 p){
    // Measure depth at the root before projection. On thin beds the
    // relative limit also protects the foreground and background rows.
    float distanceToWalk=max(card.z/.24,abs(data.w-.5)/.18);
    if(distanceToWalk>=1.)return vec2(0.);
    float influence=1.-smoothstep(.75,1.,distanceToWalk);
    float ground=p.y-owner.z*(1.-2.*data.w);
    vec3 peak=vec3(0.);
    for(int actor=0;actor<int(owner.w);++actor){
        for(int j=0;j<16;++j){
            vec4 foot=feet[actor][j];
            float dx=p.x-foot.x;
            if(abs(dx)>=foot.z)continue;
            float lift=ground-foot.y;
            float slope=.48*abs(dx);
            float contact=(1.-smoothstep(.06+slope,max(.14,data.y*.91)+slope,lift))
                         *(1.-smoothstep(.10+slope,.36+slope,-lift));
            float age=j==0?0.:(float(j-1)+wind.w)/15.;
            float pressure=contact*(1.-smoothstep(min(.04,.2*foot.z),foot.z,abs(dx)))
                                  *(1.-smoothstep(0.,1.,age));
            float speed=clamp(foot.w/4.5,-1.,1.);
            // Side leaves part even if the foot is exactly over the root.
            float side=dx+.20*root.z;
            float away=side*inversesqrt(side*side+.015);
            float push=away*(.56-.30*abs(speed))+.57*speed;
            peak=max(peak,pressure*vec3(-push,push,1.));
        }
    }
    float lean=(peak.y-peak.x)*influence;
    return vec2(lean,.22*peak.z*influence+.36*lean*lean);
}
void main(){
    vec2 p=root.xy+owner.xy;
    bool base=card.z<0.;
    float weight=base ? -1. : (card.y==.5 ? .30 : card.y);
    if (!base) {
        float bend=0.;
        if(wind.x!=0. && weight>0.){
            bend=clamp(wind.x*sin(6.2831853*(p.x/wind.y-wind.z)),-.30,.30);
        }
        // Roots stay attached. Touch is independent of the wind switch.
        vec2 touch=weight>0. && owner.w>0. ? deflect(p) : vec2(0.);
        p+=root.zw+data.y*(vec2(0.,-card.y)+(vec2(bend,0.)+touch)*weight);
    }
    float layer=base ? 0. : floor(data.z*.5);
    uv=vec4(data.z-2.*layer,card.y,card.w,data.x);
    info=vec4(card.x+root.z,weight,layer,data.w);
    gl_Position=vec4((p-camera.xy)*camera.zw*vec2(1.,-1.),base?.999:.95*data.w,1.);
}
