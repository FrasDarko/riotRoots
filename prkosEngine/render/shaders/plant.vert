#version 450
// Static socket coordinates, arc lengths in metres. Only the four joints and clock change.
layout(location=0) in vec4 bindingPoint;
layout(location=1) in vec4 timing;
layout(location=2) in vec3 colour;
layout(location=3) in vec3 normal;
layout(location=4) in vec2 uv;
layout(set=1,binding=0,std140) uniform Placement {
    vec4 joints[4];
    vec4 spans[4];
    vec4 clock;
    vec4 view;
};
layout(location=0) out vec3 pigment;
void main(){
    int index=int(bindingPoint.y);
    while(index>0 && clock.x<spans[index].x){--index;}
    vec4 j=joints[index], span=spans[index];
    float arc=bindingPoint.x;
    vec2 pivot=j.xy+j.zw*clamp((min(arc,clock.x)-span.x)/span.y,0.,1.);
    float total=spans[3].x+spans[3].y;
    float growth=timing.w==0. ? smoothstep(0.,.03*total,clock.x-arc)
        : smoothstep(timing.x,timing.y,timing.w==33. ? clock.y : clock.x/total);
    float flutter=timing.z<0. ? 0. : clock.w*sin(clock.z*5.+timing.z)*uv.y;
    float c=cos(flutter), s=sin(flutter);
    mat2 rotation=mat2(span.z,-span.w,span.w,span.z)*mat2(c,-s,s,c);
    if(arc==0.){rotation=mat2(1.);}
    vec2 p=pivot+growth*(rotation*bindingPoint.zw);
    gl_Position=vec4(view.xy+p*view.zw,0.,1.);
    vec3 n=vec3(rotation*normal.xy,normal.z);
    pigment=colour*(.79+.27*max(0.,dot(n,normalize(vec3(.48,.45,1.)))));
}
