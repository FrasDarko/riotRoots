#version 450
// Premultiplied canvas layers or a reduced HDR atmosphere with optional display-resolution cover.
layout(set=2,binding=0) uniform sampler2D layer;
layout(set=2,binding=1) uniform sampler2D cover;
layout(set=2,binding=2) uniform sampler2D pages;
layout(set=2,binding=3) uniform sampler2D foreground;
layout(set=3,binding=0,std140) uniform Light {
    vec4 illumination; // brightness, inverse viewport, cover mode
    vec4 mapping;      // display pixels to logical mask cells
    vec4 wall;         // preview box bounds in display pixels
    vec4 flags;        // box opacity, separate foreground
};
layout(location=0) out vec4 pixel;
// FogMask stores solid coverage. Decode flat pages without sampling the detail texture.
// The one-cell border in each 18x18 page gives the same bilinear footprint as a dense mask.
float solidCover(vec2 p) {
    vec2 cell = p * mapping.xy + mapping.zw;
    vec2 size = vec2(textureSize(cover, 0));
    if (illumination.w > 2.5) {
        vec2 tile = floor(cell / 16.);
        vec4 page = texelFetch(pages, ivec2(tile), 0);
        if (page.b < .5) return page.a;
        vec2 origin = round(page.rg * 255.) * 18.;
        return textureLod(cover, (origin + 1. + cell - tile * 16.) / size, 0.).r;
    }
    if (illumination.w > 1.5) {
        float d = textureLod(cover, cell / (size * 4.), 0.).r;
        // The silhouette is halfway through the fade, just like fogCover on the CPU.
        return smoothstep(0., 1., d);
    }
    return textureLod(cover, cell / size, 0.).r;
}

void main() {
    pixel = illumination.y > 0. ? texture(layer, gl_FragCoord.xy * illumination.yz)
                                : texelFetch(layer, ivec2(gl_FragCoord.xy), 0);
    if (illumination.y > 0.) {
        if (illumination.w > .5) {
            float solid = solidCover(gl_FragCoord.xy);
            if (flags.x > 0.) {
                vec2 d = min(gl_FragCoord.xy - wall.xy, wall.zw - gl_FragCoord.xy);
                solid = max(solid, flags.x * smoothstep(-6., 6., min(d.x,d.y)));
            }
            pixel *= 1. - solid;
            if (flags.y > .5) {
                vec4 front = texture(foreground, gl_FragCoord.xy * illumination.yz);
                pixel = front + pixel * (1. - front.a);
            }
        }
        // Preserve the hue of bright HDR emitters on the painter's display-range target.
        float peak = max(pixel.r, max(pixel.g, pixel.b));
        if (peak > .50) {
            pixel.rgb *= (.50 + .46 * (1. - exp(-2. * (peak - .50)))) / peak;
        }
    }
    pixel.rgb *= illumination.x;
}
