// The material buildings are cast from (prkos/procgen/buildings/material.hpp): its pigment, a field in space,
// its fine surface, a repeating tile laid on along the three axes, and the relief of its skin, which is worked
// out ahead and kept as it is drawn (buildingSkin.frag). Everything is taken where the surface
// lies before the projection (`p`, level metres: x right, y down, z back from the gameplay plane) and by its
// normal in the same frame, so that nothing shows where one wall, floor or element ends and another begins.
//
// The including shader declares the samplers `ceramicSurface`, `ceramicWear` and `ceramicSkin`.
#include "spaceNoise.glsl"
layout(set = 3, binding = 1, std140) uniform Ceramic {
    vec4 pigments[4]; // Linear colours by prkos::buildings::Pigment; in w: how far the others stand off the
                      // first, the relief, the wear, the view (prkos::paint::View).
    vec4 scales;      // One over: Material::patchM, warpScaleM, rimM; warpM.
    vec4 weights;     // patches, detail, rim; rareScale.
    vec4 thresholds;  // secondaryBelow, accentAbove, rareAbove, edge (PigmentField).
    vec4 tile;        // One over the tile's period and over the wear's, the tone's share, the slope's range.
    vec4 chipping;    // The linear colour under the pigment; the range of the growth's slope, per metre.
    vec4 minerals;    // What settles where the rock meets a building: its linear colour and its share at 1.
    vec4 sediment;
    vec4 skin;        // What the kept slopes of the skin cover before they repeat, one over metres across and
                      // down; their range, 0 when there are none.
    vec4 windows;     // How deep the groove round a window's frame is, metres; the share of the fine relief on
                      // the clean ceramic of a window.
    uvec4 seeds;      // x: of the noises.
};

// -- the pigment: the arithmetic of prkosEngine/procgen/buildings/src/material.cpp, step by step; change both
// How far `value` lies above a threshold, 0 to 1: over the pigment's own soft edge, or over a pixel where that
// is wider.
float above(float value, float threshold) {
    float e = max(thresholds.w, .75 * fwidth(value));
    return smoothstep(threshold - e, threshold + e, value);
}
// The pigment at `p`, linear. `zone`: a slow random number from -1 to 1 there, for what else varies.
vec3 pigmentAt(vec3 p, out float zone) {
    uint seed = seeds.x * 8u;
    vec3 turnedP = turn * p;
    vec3 warp = valueNoise(turnedP * scales.y, seed);
    vec3 q = (turnedP + scales.w * warp) * scales.x;
    float rim = weights.z * gradientNoise(turnedP * scales.z, seed + 1u);
    float field = weights.x * gradientNoise(q, seed + 2u) + weights.y * gradientNoise(2. * q, seed + 3u) + rim;
    float rareField = gradientNoise(weights.w * q, seed + 4u) + rim;
    float rare = above(rareField, thresholds.z);
    vec3 c = mix(pigments[1].rgb, pigments[0].rgb, above(field, thresholds.x));
    c = mix(c, pigments[2].rgb, above(field, thresholds.y));
    c = mix(c, pigments[3].rgb, rare);
    zone = warp.x;
    return mix(pigments[0].rgb, c, pigments[0].w);
}

// -- the fine surface: a repeating map laid on square to each axis, by how much the surface faces it
struct Triplanar {
    vec3 weight;
    vec3 p, dx, dy; // the place and its change from pixel to pixel
};
Triplanar triplanar(vec3 p, vec3 n) {
    vec3 w = n * n;
    w *= w;
    return Triplanar(w / (w.x + w.y + w.z), p, dFdx(p), dFdy(p));
}
// The map's first two channels, and the gradient in space of the height whose slopes along u and v the last two
// hold: a projection's u and v run along two of the axes, so its slopes are components of the gradient and need
// no tangent frame. (That the weights change over a curve is left out: at 1.5 mm of height it tilts the surface
// by less than a degree.)
vec2 laidOn(sampler2D map, Triplanar t, float perMetre, float range, out vec3 gradient) {
    vec2 sum = vec2(0);
    gradient = vec3(0);
    // square to x: u = y, v = z; square to y: u = x, v = z; square to z: u = x, v = y
    if (t.weight.x > .002) {
        vec4 c = textureGrad(map, t.p.yz * perMetre, t.dx.yz * perMetre, t.dy.yz * perMetre);
        sum += t.weight.x * c.rg;
        gradient.yz += t.weight.x * c.ba;
        gradient.yz -= t.weight.x * (128. / 255.);
    }
    if (t.weight.y > .002) {
        vec4 c = textureGrad(map, t.p.xz * perMetre, t.dx.xz * perMetre, t.dy.xz * perMetre);
        sum += t.weight.y * c.rg;
        gradient.xz += t.weight.y * c.ba;
        gradient.xz -= t.weight.y * (128. / 255.);
    }
    if (t.weight.z > .002) {
        vec4 c = textureGrad(map, t.p.xy * perMetre, t.dx.xy * perMetre, t.dy.xy * perMetre);
        sum += t.weight.z * c.rg;
        gradient.xy += t.weight.z * c.ba;
        gradient.xy -= t.weight.z * (128. / 255.);
    }
    gradient *= 255. / 127. * range;
    return sum;
}
// How much of an equalised growth field shows at `amount`: where it is highest first, and over that share of
// the surface, with an edge `width` of the field wide (edgeOf()).
float grown(float growth, float amount, float width) {
    return amount <= 0. ? 0. : smoothstep(1. - amount - .5 * width, 1. - amount + .5 * width, growth);
}
// That edge: `width`, less where little shows, but never nothing, and a pixel where that is more.
float edgeOf(float width, float amount, float pixel) {
    return max(clamp(amount, .04, width), 1.5 * pixel);
}

// The slope of the groove round a window's frame, on its wall: `across` runs from just over 0 at the frame to 1,
// 0 off the groove. Its height is -grooveDepthM sin^2(pi across) (prkos/procgen/buildings/extrusion.hpp); the
// slope is the mean over the pixel, so from afar the groove calms down to the plain wall.
vec2 grooveSlope(float across, vec2 drawnAt) {
    vec2 metres = vec2(dFdx(drawnAt.x), dFdy(drawnAt.y));
    vec2 pixel = vec2(dFdx(across), dFdy(across));
    float wide = length(pixel);
    if (across <= 0. || wide >= 1.) {
        return vec2(0);
    }
    const float pi = 3.14159265;
    float left = wide > 1e-4 ? sin(pi * wide) / (pi * wide) : 1.;
    return -windows.x * pi * sin(2. * pi * across) * left * pixel / metres;
}
// What is seen of the material at `p`: its linear colour, and the normal the light takes, from the geometry's
// normal `n` (towards the viewer in z). `open`: how much light the place gets, 1 outside and at the front, less
// the deeper it lies in a hollow. `settled`: minerals and sediment there, 0 to 1; whether it is the clean
// ceramic of a window's frame; how far across the groove round one. `drawnAt`: where it is drawn, level metres.
vec3 ceramicAt(vec3 p, inout vec3 n, float open, vec4 settled, vec2 drawnAt) {
    float zone;
    bool clean = settled.z > .5; // alike over a triangle
    vec3 colour = pigmentAt(p, zone);
    if (clean) {
        colour = pigments[0].rgb;
    }
    vec3 outward = vec3(n.xy, -n.z); // in the material's frame, where z runs back
    Triplanar t = triplanar(p, outward);

    vec3 slope;
    float tone = laidOn(ceramicSurface, t, tile.x, tile.w, slope).r;
    colour *= 1. + tile.z * (tone * 255. - 128.) / 127.;

    // Wear lies in patches, more where a surface is open to the weather, walked on, or a rounded front edge:
    // all of them change slowly over the surface, so it begins and ends nowhere in a line. The growth maps
    // are equalised, so an amount is also the share that shows: about a twentieth at a wear of .5.
    float edge = 4. * n.z * n.z * (1. - n.z * n.z) * smoothstep(.8, .95, open);
    float exposure = mix(.6, 1., smoothstep(.62, 1., open)) * (.7 + .5 * edge + .4 * max(-n.y, 0.));
    float worn = clean ? 0. : pigments[2].w * exposure * smoothstep(-.35, .6, zone);
    // (sampled for every pixel: its gradients need them all)
    vec3 rim;
    vec2 growth = laidOn(ceramicWear, t, tile.y, chipping.w, rim);
    vec2 pixel = fwidth(growth);
    float amount = .42 * worn, width = edgeOf(.1, amount, pixel.x), chipped = grown(growth.x, amount, width);
    // A chip bares the mass under the pigment's skin, a third of a millimetre down.
    colour = mix(colour, chipping.rgb * (1. + tile.z * (tone * 255. - 128.) / 127.), .7 * chipped);
    slope -= .0003 * chipped * (1. - chipped) * 6. / width * rim;
    float scratches = .3 * worn;
    colour *= 1. - .10 * grown(growth.y, scratches, edgeOf(.2, scratches, pixel.y));

    vec2 groove = grooveSlope(settled.w, drawnAt);
    if (clean) {
        // A window's frame and ribs: the same mass, plain and nearly smooth.
        slope *= windows.y;
    } else {
        // What settled where the rock meets the building (terrain::paint::ochre::settled).
        colour = mix(colour, minerals.rgb, minerals.w * settled.x);
        colour = mix(colour, sediment.rgb, sediment.w * settled.y);
        slope += (textureLod(ceramicSkin, drawnAt * skin.xy, 0.).xyz * 255. - 128.) / 127. * skin.z;
    }
    // The height's gradient along the surface tilts the normal away from where it rises.
    slope *= pigments[1].w;
    slope.xy += groove;
    vec3 tilted = normalize(outward - (slope - dot(slope, outward) * outward));
    n = vec3(tilted.xy, -tilted.z);
    return colour;
}
