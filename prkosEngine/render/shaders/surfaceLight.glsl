// The level's light on a model's surface (model.frag): the sun, the ambient light, the daylight, the lamps and
// the shadows, as they light the rock and the buildings.
//
// The including shader declares before it: the sampler daylightMap, and a uniform block at set 3, binding 0
// with `lightMode`: the direction towards the sun in xyz (x right, y down, z towards the viewer; the sky's
// under prkos::paint::SkyLight). It includes lamp.glsl after this file, which uses it through the declarations
// below (includes stay one level deep).
layout(set = 3, binding = 1, std140) uniform Sun {
    // The sun's shadow lattice: its corner in the mesh's metres, texels per metre, 1 when cast.
    vec4 lattice;
    // Its texels in use; 1 when the lamps' shadows are cast; how far behind the buildings' front their rear
    // wall stands when light from behind enters through its windows, metres (0: none does).
    vec4 latticeSize;
    // The level's light, as the rock takes it: the ambient light, the sun's, how much of it a shadow takes,
    // and how much the rock's ramp lifts a shadow.
    vec4 light;
    vec4 lampFrame; // The lamps (lamp.glsl), in the mesh's metres.
    vec4 lamps[8];
    // The daylight's first node in the mesh's metres, its nodes per metre, 1 when there is one; its nodes
    // across and down, how much of the sky's direct light comes round to the front, and how far the gameplay
    // plane lies behind the buildings' front, metres.
    vec4 daylight;
    vec4 daylightFrame;
    // The sky's light (prkos::paint::SkyLight; all ones in the level's own): of the ambient light and of the
    // sun's, the colour at a luma of one and the strength.
    vec4 skyLight, sunLight;
    vec4 lampCones[4]; // Where each shines and the cosine of half its opening (lamp.glsl).
};
vec3 lampLight(int i, vec2 positionM, float z, out vec3 towards);
vec3 compressed(vec3 c);

// How much of the sky (x) and of the sun (y) reaches the point `at` of the plane of the level, in the mesh's
// metres (prkos/geometry/daylight.hpp): all of it without a daylight field and outside it.
vec2 daylightAt(vec2 at) {
    if (daylight.w == 0.) {
        return vec2(1.);
    }
    vec2 node = (at - daylight.xy) * daylight.z;
    if (any(lessThan(node, vec2(0.))) || any(greaterThan(node, daylightFrame.xy - 1.))) {
        return vec2(1.);
    }
    return texture(daylightMap, (node + .5) / daylightFrame.xy).rg;
}
vec3 displayColor(vec3 linearColor) {
    return mix(12.92 * linearColor, 1.055 * pow(max(linearColor, vec3(0)), vec3(1. / 2.4)) - .055,
               greaterThan(linearColor, vec3(.0031308)));
}
// What the lamps send to this surface (lamp.glsl), the directions towards them, and how much of it their
// shadows leave (receiveCast).
vec3 lampReceived[4], lampTowards[4];
vec4 lampLit;
// The light that reaches a surface drawn at `positionM` (the mesh's metres), `z` deep (the terrain's units),
// where the daylight lets `daySun` of the sun in and the shadows on it are `sunCast` of the sun's and
// `lampCast` of each lamp's (0 to 1): what those leave of the sun's light (returned) and of each lamp's
// (lampLit), and what the lamps send (lampReceived, lampTowards).
float receiveCast(vec2 positionM, float z, float daySun, float sunCast, vec4 lampCast) {
    lampLit = 1. - light.z * lampCast * vec4(lamps[1].w, lamps[3].w, lamps[5].w, lamps[7].w);
    for (int i = 0; i < int(lampFrame.z); i++) {
        lampReceived[i] = lampLight(i, positionM, z, lampTowards[i]);
    }
    return (1. - light.z * sunCast) * daySun;
}
// The level's light on a surface of normal `n` reached by `visibility` of the ambient light and `sunLit` of
// the sun's, and the lamps' light (receiveCast): the rock's shading value, lifted as the rock's ramp lifts it
// (light.w), in linear light (the rock is shaded in the display's values, a model in linear light), so that a
// face turned to the viewer in full sun shows its material's own colour, and a shadow on it is as deep as on
// the rock. The measure stays the same when the light stands behind the level: she is then as dark
// as the room she stands in, not lit by the ambient light alone as if that were the sun.
vec3 levelLight(vec3 n, float visibility, float sunLit, vec3 extra) {
    vec3 l = normalize(lightMode.xyz);
    vec3 v = light.y * extra + light.x * visibility * skyLight.w * skyLight.rgb +
             light.y * max(dot(n, l), 0.) * sunLit * sunLight.w * sunLight.rgb;
    if (daylightFrame.z > 0.) {
        v += light.y * daylightFrame.z * max(dot(n, vec3(l.xy, abs(l.z))), 0.) * sunLight.w * sunLight.rgb;
    }
    for (int i = 0; i < int(lampFrame.z); i++) {
        v += lampReceived[i] * light.y * max(dot(n, lampTowards[i]), 0.) * lampLit[i];
    }
    return pow((v + light.w) / max(light.x + light.y * abs(l.z) + light.w, 1e-4), vec3(2.2));
}
// The sun's and the lamps' highlights on a surface of normal `n`, `reflectance` and roughness `rough`, seen
// from the front, in linear light: as sharp as it is smooth, and taken by the shadows as the light is.
vec3 specularLight(vec3 n, vec3 reflectance, float rough, float sunLit) {
    vec3 halfway = normalize(normalize(lightMode.xyz) + vec3(0, 0, 1));
    vec3 spec = reflectance * pow(max(dot(n, halfway), 0.), mix(95., 5., rough * rough)) * (1. - rough * .72) *
                sunLit * sunLight.w * sunLight.rgb;
    for (int i = 0; i < int(lampFrame.z); i++) {
        float gloss = pow(max(dot(n, normalize(lampTowards[i] + vec3(0, 0, 1))), 0.), mix(95., 5., rough * rough));
        spec += reflectance * gloss * (1. - rough * .72) * lampReceived[i] * lampLit[i];
    }
    return spec;
}
// A painted surface in the display's values, lit to `shade` of its colour in full sun (levelLight in the
// display's values): the light sets how bright it is, but a shadow takes less of its colour than of its
// brightness (its chroma falls as the square root of the brightness), so that paint reads in shadow as in the
// sun. Above white it is compressed, keeping its hue, instead of clipped to white.
vec3 painted(vec3 c, float shade) {
    float y = dot(c, vec3(.2126, .7152, .0722));
    c = y + (c - y) * inversesqrt(clamp(shade, .4, 1.));
    return max(compressed(c), 0.);
}
