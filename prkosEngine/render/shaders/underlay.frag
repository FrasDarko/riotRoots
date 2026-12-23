#version 450
// A premultiplied image at the same pixel scale as the canvas, between the level and the actors.
layout(set=2,binding=0) uniform sampler2D layer;
layout(set=3,binding=0,std140) uniform Light { vec4 illumination; };
layout(location=0) out vec4 pixel;
void main() {
    pixel = texelFetch(layer, ivec2(gl_FragCoord.xy), 0);
    pixel.rgb *= illumination.x;
}
