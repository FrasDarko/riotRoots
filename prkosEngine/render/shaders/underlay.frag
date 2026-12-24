#version 450
// A premultiplied image at the same pixel scale as the canvas, between the level and the actors.
layout(set=2,binding=0) uniform sampler2D layer;
layout(set=3,binding=0,std140) uniform Light { vec4 illumination; };
layout(location=0) out vec4 pixel;
void main() {
    pixel = illumination.y > 0. ? texture(layer, gl_FragCoord.xy * illumination.yz)
                                : texelFetch(layer, ivec2(gl_FragCoord.xy), 0);
    if (illumination.y > 0.) {
        // Preserve the hue of bright HDR emitters on the painter's display-range target.
        float peak = max(pixel.r, max(pixel.g, pixel.b));
        if (peak > .50) {
            pixel.rgb *= (.50 + .46 * (1. - exp(-2. * (peak - .50)))) / peak;
        }
    }
    pixel.rgb *= illumination.x;
}
