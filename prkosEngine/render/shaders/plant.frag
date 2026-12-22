#version 450
layout(location=0) in vec3 pigment;
layout(location=0) out vec4 result;
void main(){
    result=vec4(pigment,1.);
}
