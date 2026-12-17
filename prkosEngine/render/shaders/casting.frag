#version 450
#extension GL_GOOGLE_include_directive : require
layout(location = 0) in vec2 metres;
layout(location = 1) in vec4 surface;
layout(location = 2) in vec2 capTransition;
layout(location = 3) in vec2 positionM;
layout(location = 4) in float z; // In the terrain's units (casting.vert).
layout(location = 5) in float depthMetres;
layout(location = 0) out vec4 pixel;
layout(set = 2, binding = 0) uniform sampler2D pigment;
layout(set = 2, binding = 1) uniform sampler2D reliefMap;
layout(set = 2, binding = 2) uniform sampler2D responseMap;
#ifdef ROOM_MATERIAL
// The shared layers of a layered pack (prkos/render/layerPack.hpp), one array layer each.
layout(set = 2, binding = 3) uniform sampler2DArray layerAlbedo; // Substrates and corrosion: albedo, metal.
layout(set = 2, binding = 4) uniform sampler2DArray layerRelief; // Normal X and Y, roughness, height.
layout(set = 2, binding = 5) uniform sampler2DArray breakup;     // Chips, scratches, rust, grime; blotch.
layout(set = 2, binding = 6) uniform sampler2DArray coatFields;  // Coats 1 to 3 growth, their tone.
layout(set = 2, binding = 7) uniform sampler2D brushwork;        // Horizontal, vertical, dabs, mottle tone.
// The sun's shadow lattice (shadow.glsl): its softened cast shadow and its depth (far where empty).
layout(set = 2, binding = 8) uniform sampler2D castShadow;
layout(set = 2, binding = 9) uniform sampler2D latticeDepth;
layout(set = 2, binding = 10) uniform sampler2D lampShadow;
// How much of the sky and of the sun reaches each point of the level (prkos/geometry/daylight.hpp).
layout(set = 2, binding = 11) uniform sampler2D daylightMap;
#else
layout(set = 2, binding = 3) uniform sampler2D castShadow;
layout(set = 2, binding = 4) uniform sampler2D latticeDepth;
layout(set = 2, binding = 5) uniform sampler2D lampShadow;
layout(set = 2, binding = 6) uniform sampler2D daylightMap;
#endif
layout(set = 3, binding = 0, std140) uniform Material {
    vec4 sizeReliefPlane;
    vec4 lightMode;
    vec4 slotScale;
#ifdef ROOM_MATERIAL
    vec4 finishTintWear;
    vec4 finishUv; // Scale in local material axes, followed by cosine and sine of the rotation.
    vec4 finishOptics;
    vec4 finishShift; // Pattern start in repeats along U and V, roughness multiplier; w unused.
    vec4 layerAmounts; // Stains, damage and corrosion from 0 to 1, and 1 on a layered base.
    vec4 stainColour;  // What a fully stained white surface looks like, and the stains' opacity.
    vec4 layerSlots;   // Outer and inner substrate, surface rust and scale: array layers, -1 for none.
    vec4 oldCoats[3];  // The older coats under the paint, outermost first: their colour over the paint's.
    // How much of the paint has flaked off to them (0 to 1), their field's array layer, and the paint's
    // brushwork map (-1: not painted).
    vec4 paintHistory;
#endif
};
layout(set = 3, binding = 1, std140) uniform Sun {
    // The sun's shadow lattice: its corner in the mesh's metres, texels per metre, 1 when cast.
    vec4 lattice;
    vec4 latticeSize; // Its texels in use; 1 when the lamps' shadows are cast.
    // The level's light, as the rock takes it: the ambient light, the sun's, how much of it a shadow takes,
    // and how much the rock's ramp lifts a shadow.
    vec4 light;
    vec4 lampFrame; // The lamps (lamp.glsl), in the mesh's metres.
    vec4 lamps[8];
    // The daylight's first node in the mesh's metres, its nodes per metre, 1 when there is one; its nodes
    // across and down, how much lower than where it lies the mesh is drawn, and how far above itself a face
    // running back from an upper edge looks up its light.
    vec4 daylight;
    vec4 daylightFrame;
};
#include "lamp.glsl"
#include "shadow.glsl"
// How much of the sky (x) and of the sun (y) reaches this point: looked up where it lies in the plane of the
// level, as much lower as it is drawn higher for lying further back. A face running back from an upper edge
// (a floor, a roof's top) looks a little above itself, into the air it faces: a floor takes its room's
// light, a roof the sky's.
vec2 daylightHere() {
    if (daylight.w == 0.) {
        return vec2(1.);
    }
    vec2 at = positionM + vec2(0., lampFrame.x * depthMetres - daylightFrame.z);
    if (surface.z > 0.) {
        at.y -= daylightFrame.w;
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
// Fixed caps and the final incomplete centre tile share a narrow, registered transition.
vec4 sampleMap(sampler2D source, vec2 uv, vec2 dx, vec2 dy) {
    vec4 primary = textureGrad(source, uv, dx, dy);
    if (capTransition.y > 0.) {
        vec2 other = uv + vec2(capTransition.x / sizeReliefPlane.x, 0);
        return mix(primary, textureGrad(source, other, dx, dy), smoothstep(0., 1., capTransition.y));
    }
    return primary;
}
vec3 inspectSurface(vec3 color, vec3 pigmentRgb, vec3 n, float height, float rough, float metal) {
    // Inspection channels bypass the display lighting and rear-plane attenuation.
    int mode = int(lightMode.w);
    if (mode == 1) {
        color = vec3(.65);
    }
    if (mode == 2) {
        color = mix(vec3(.24, .52, .65), vec3(.92, .55, .17), slotScale.x / 6.);
    }
    if (mode == 3) {
        color = displayColor(pigmentRgb);
    }
    if (mode == 4) {
        vec2 cells = metres / .1;
        color = mix(vec3(.20, .41, .44), vec3(.86, .70, .36), mod(floor(cells.x) + floor(cells.y), 2.));
    }
    if (mode == 5) {
        color = vec3(n.x, -n.y, n.z) * .5 + .5;
    }
    if (mode == 6) {
        color = vec3(height);
    }
    if (mode == 7) {
        color = vec3(rough);
    }
    if (mode == 8) {
        color = vec3(metal);
    }
    if (mode == 9) {
        color = vec3(dot(color, vec3(.2126, .7152, .0722)));
    }
    return color;
}
#ifdef ROOM_MATERIAL
// How much of a layer covers a texel: a feature appears where its growth is highest and spreads as the
// amount rises. Nothing appears at amount zero.
float coverage(float growth, float amount, float width) {
    return amount <= 0. ? 0. : smoothstep(1. - amount, 1. - amount + width, min(growth, 1.));
}
// A field whose thresholds cut the shapes of a layer (growth, wear), sampled at `at` with the screen gradients
// `dx` and `dy`. Where its texels are larger than pixels, a cubic B-spline through four bilinear taps: the
// shapes keep smooth edges instead of showing the texels' steps. Where they are smaller, the mipmaps.
vec4 smoothField(sampler2DArray field, vec3 at, vec2 dx, vec2 dy) {
    vec2 size = vec2(textureSize(field, 0).xy);
    float footprint = max(length(dx * size), length(dy * size));
    vec4 filtered = footprint > .5 ? textureGrad(field, at, dx, dy) : vec4(0);
    if (footprint >= 1.) {
        return filtered;
    }
    vec2 t = at.xy * size - .5, i = floor(t), f = t - i, f2 = f * f, f3 = f2 * f;
    vec2 w0 = (1. - 3. * f + 3. * f2 - f3) / 6., w1 = (4. - 6. * f2 + 3. * f3) / 6.;
    vec2 w3 = f3 / 6., w2 = 1. - w0 - w1 - w3;
    vec2 g0 = w0 + w1, g1 = w2 + w3;
    vec2 a = (i - .5 + w1 / g0) / size, b = (i + 1.5 + w3 / g1) / size;
    vec4 cubic = g0.y * (g0.x * textureLod(field, vec3(a, at.z), 0.) + g1.x * textureLod(field, vec3(b.x, a.y, at.z), 0.)) +
                 g1.y * (g0.x * textureLod(field, vec3(a.x, b.y, at.z), 0.) + g1.x * textureLod(field, vec3(b, at.z), 0.));
    return mix(cubic, filtered, smoothstep(.5, 1., footprint));
}
// The breakup fields are equalized: an amount covers that fraction of a field. Two fields joined by max()
// each take this share, so that together they still cover about `amount`.
float either(float amount) {
    return 1. - sqrt(1. - amount);
}
// Lay layer `slot` over the surface by `amount`: colour, metal, normal, roughness and height.
void reveal(float slot, float amount, vec2 lm, vec2 ldx, vec2 ldy, inout vec3 colour, inout vec4 detail,
            inout vec3 response) {
    if (slot < 0. || amount <= 0.) {
        return;
    }
    vec4 a = textureGrad(layerAlbedo, vec3(lm, slot), ldx, ldy);
    vec4 r = textureGrad(layerRelief, vec3(lm, slot), ldx, ldy);
    colour = mix(colour, a.rgb, amount);
    response.rg = mix(response.rg, vec2(r.z, a.a), amount);
    vec2 slope = mix(detail.rg, r.xy, amount) * 2. - 1.;
    detail = vec4(slope * .5 + .5, sqrt(max(1. - dot(slope, slope), 0.)) * .5 + .5,
                  mix(detail.a, r.w * .5, amount));
}
// Weather a layered base: its paint and the older coats under it, stains on them, damage through them to
// the substrates, and rust where steel shows. Returns the screen gradient of the paint's edge, in metres,
// for the step it leaves.
vec2 weather(vec2 uv, vec2 dx, vec2 dy, inout vec3 colour, inout vec4 detail, inout vec3 response,
             out float keep) {
    // The shared layers are 2.56 m squares, the blotch field 5.12 m.
    vec2 metresPerRepeat = sizeReliefPlane.xy / 2.56;
    vec2 lm = uv * metresPerRepeat, ldx = dx * metresPerRepeat, ldy = dy * metresPerRepeat;
    vec4 fields = smoothField(breakup, vec3(lm, 0), ldx, ldy);
    float blotch = textureGrad(breakup, vec3(lm * .5, 1), ldx * .5, ldy * .5).r;
    // The element under the texel (a tile, board or sheet; 0 in a joint), and whether a neighbour three
    // texels away is another one. Ids are compared unfiltered, and fade out once texels are too small to see.
    ivec2 size = textureSize(responseMap, 0);
    ivec2 at = ivec2(fract(uv) * vec2(size)) % size;
    float id = texelFetch(responseMap, at, 0).a;
    float joint = 0.;
    for (int k = 0; k < 4; ++k) {
        ivec2 o = ivec2(k == 0 ? 3 : k == 1 ? -3 : 0, k == 2 ? 3 : k == 3 ? -3 : 0);
        joint += texelFetch(responseMap, (at + o + size) % size, 0).a != id ? .25 : 0.;
    }
    float footprint = max(length(dx * vec2(size)), length(dy * vec2(size)));
    joint *= 1. - smoothstep(1.5, 3., footprint);
    float element = fract(sin(id * 3317.3 + dot(finishShift.xy, vec2(78.233, 37.719))) * 43758.5453);
    colour *= 1. + (element - .5) * .08;

    // Paint: brushed on in strokes, over older coats of other colours that show where it has flaked off,
    // first along joints. Each old coat shows its own strokes; all of them the coverage of a hand-painted
    // coat. The tone maps are in the display's values (128 unchanged); the fields are 5.12 m squares.
    vec2 pm = lm * .5, pdx = ldx * .5, pdy = ldy * .5;
    vec4 brush = textureGrad(brushwork, pm, pdx, pdy);
    float broad = pow(1. + .4 * (brush.a - .5), 2.2);
    vec3 base = colour * broad;
    if (paintHistory.z >= 0.) {
        colour = base * pow(1. + .6 * (brush[int(paintHistory.z)] - .5), 2.2);
    }
    float flaked = 0.;
    if (paintHistory.x > 0.) {
        vec4 coats = smoothField(coatFields, vec3(pm, paintHistory.y), pdx, pdy);
        vec3 old = base * pow(1. + .6 * (coats.a - .5), 2.2);
        for (int k = 0; k < 3; ++k) {
            float growth = coats[k] + joint * .05;
            float shown = coverage(growth, paintHistory.x, clamp(fwidth(growth) * 1.5, .015, .15));
            colour = mix(colour, old * oldCoats[k].rgb, shown);
            flaked = max(flaked, shown);
        }
    }

    // Stains: broad blotches, and grime that settles in joints and hollows. Soaked into the surface, they
    // fade out over a wide rim and are densest where they began.
    float stains = either(layerAmounts.x), damage = either(layerAmounts.y), corrosion = layerAmounts.z;
    float cavity = 1. - smoothstep(.15, .55, detail.a);
    float grime = fields.a * .7 + cavity * .25 + joint * .1;
    float density = max(coverage(blotch, stains, .22) * (.45 + .55 * smoothstep(1. - stains, 1., blotch)),
                        .6 * coverage(grime, stains, .3));
    colour *= mix(vec3(1), stainColour.rgb, stainColour.a * density);
    response.r = mix(response.r, max(response.r, .82), .6 * density);

    // Damage: chips and scratches, more along joints and on some elements than others. The outer
    // substrate shows first; the inner one where the same damage goes 0.15 deeper.
    float wear = max(fields.r, fields.g) + joint * (.1 + .2 * fields.r) + (element - .5) * .1;
    float width = clamp(fwidth(wear) * 1.5, .015, .15);
    float outer = layerSlots.x < 0. ? 0. : coverage(wear, damage, width);
    float inner = layerSlots.y < 0. ? 0. : coverage(wear - .15, damage, width);
    reveal(layerSlots.x, outer, lm, ldx, ldy, colour, detail, response);
    reveal(layerSlots.y, inner, lm, ldx, ldy, colour, detail, response);
    keep = 1. - outer;

    // Corrosion where steel is bare, under damaged paint as it advances, and through paint at its height.
    float steel = layerSlots.z < 0. ? 0. : max(max(response.g, outer * corrosion), .5 * smoothstep(.6, 1., corrosion));
    float rust = coverage(fields.b, corrosion, clamp(fwidth(fields.b) * 1.5, .015, .15));
    reveal(layerSlots.z, rust * smoothstep(.1, .6, steel), lm, ldx, ldy, colour, detail, response);
    reveal(layerSlots.w, coverage(fields.b - .25, corrosion, .04) * smoothstep(.3, .8, steel), lm, ldx, ldy,
           colour, detail, response);

    // The edge of the paint is a small step, half as high where only the top coat has flaked: its
    // gradient in the mesh's metres.
    float edge = max(outer, .5 * flaked);
    vec2 screen = vec2(dFdx(edge), dFdy(edge));
    mat2 jacobian = transpose(mat2(dFdx(positionM), dFdy(positionM)));
    return abs(determinant(jacobian)) > 1e-14 ? inverse(jacobian) * screen : vec2(0);
}
#endif
// What the lamps send to this surface (lamp.glsl), the directions towards them, and how much of it their
// shadows leave.
vec3 lampReceived[4], lampTowards[4];
vec4 lampLit;
// The level's light on a surface of normal `n` reached by `visibility` of the ambient light and `sunLit` of
// the sun's, and the lamps' light: the rock's shading value, lifted as the rock's ramp lifts it (light.w), in
// linear light (the rock is shaded in the display's values, a room in linear light), so that a face turned to
// the viewer in full sun shows its material's own colour, and a shadow on it is as deep as on the rock.
vec3 levelLight(vec3 n, float visibility, float sunLit) {
    vec3 l = normalize(lightMode.xyz);
    vec3 v = vec3(light.x * visibility + light.y * max(dot(n, l), 0.) * sunLit);
    for (int i = 0; i < int(lampFrame.z); i++) {
        v += lampReceived[i] * light.y * max(dot(n, lampTowards[i]), 0.) * lampLit[i];
    }
    return pow((v + light.w) / max(light.x + light.y * max(l.z, 0.) + light.w, 1e-4), vec3(2.2));
}
// A painted surface in the display's values, lit to `shade` of its colour in full sun (levelLight in the
// display's values): the light sets how bright it is, but a shadow takes less of its colour than of its
// brightness (its chroma falls as the square root of the brightness), so that paint reads in shadow as in the
// sun. Above white it is compressed, keeping its hue, instead of clipped to white.
vec3 painted(vec3 c, float shade) {
    float y = dot(c, vec3(.2126, .7152, .0722));
    c = y + (c - y) * inversesqrt(clamp(shade, .4, 1.));
    float m = max(max(c.r, c.g), c.b), knee = .85;
    if (m > knee) {
        c *= (knee + (1. - knee) * (1. - exp((knee - m) / (1. - knee)))) / m;
    }
    return max(c, 0.);
}
void main() {
    // How much of the sun and of each lamp reaches the surface: what the shadows rock and rooms cast leave.
    float sunCast;
    vec4 lampCast;
    latticeShadows(castShadow, lampShadow, latticeDepth, lattice, latticeSize.xy, positionM, z,
                   latticeSize.z != 0., sunCast, lampCast);
    vec2 day = daylightHere();
    float sunLit = (1. - light.z * sunCast) * day.y;
    lampLit = 1. - light.z * lampCast;
    for (int i = 0; i < int(lampFrame.z); i++) {
        lampReceived[i] = lampLight(i, positionM, z, lampTowards[i]);
    }
#ifdef ROOM_MATERIAL
    // The rim of an edge catching the light: no material, only light fading out across its border. It is
    // the sun's, so a cast shadow takes it as it takes the sun.
    if (capTransition.y < -29.5) {
        float fade = 1. - smoothstep(0., 1., capTransition.x);
        float a = int(lightMode.w) == 0 ? clamp(surface.w, 0., 1.) * fade * sunLit : 0.;
        // A rim's tangent slot carries its outward normal: only edges facing the sun catch it.
        a *= smoothstep(.15, .75, dot(normalize(surface.xy), normalize(lightMode.xy)));
        pixel = vec4(1., .96, .88, a);
        return;
    }
#endif
    vec2 uv = metres / sizeReliefPlane.xy;
#ifdef ROOM_MATERIAL
    mat2 textureRotation=mat2(finishUv.z,finishUv.w,-finishUv.w,finishUv.z);
    uv=textureRotation*(uv/finishUv.xy)+finishShift.xy;
#endif
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec4 albedo = sampleMap(pigment, uv, dx, dy), detail = sampleMap(reliefMap, uv, dx, dy);
    vec3 response = sampleMap(responseMap, uv, dx, dy).rgb;
#ifdef ROOM_MATERIAL
    // Weathering follows the registered pigment and height instead of a second patterned overlay.
    response.r=clamp(response.r*finishShift.z,.05,1.);
    float wear=finishTintWear.a*(.35+.65*max(detail.a,dot(albedo.rgb,vec3(.213,.715,.072))));
    albedo.rgb*=finishTintWear.rgb;
    albedo.rgb=mix(albedo.rgb,albedo.rgb*.84+vec3(.035,.029,.021),wear);
    response.r=mix(response.r,.82,wear);
    // A layered base keeps its relief only where its paint is intact.
    float keep = 1.;
    vec2 paintEdge = vec2(0);
    if (layerAmounts.w > 0.) {
        paintEdge = weather(uv, dx, dy, albedo.rgb, detail, response, keep);
    }
#endif
    vec2 tangent = normalize(surface.xy), across = vec2(-tangent.y, tangent.x);
    vec3 local = detail.rgb * 2. - 1.;
    // Source normals encode +green up the image. Positive metric V points down/across the strip.
    // Height gradients use a footprint large enough to remain band-limited under minification.
    vec2 texels = max(1. / vec2(textureSize(reliefMap, 0)), max(abs(dFdx(uv)), abs(dFdy(uv))));
    // Registrations with no height map have identical height at all four neighbours.
    // Keep normal and pigment sampling, reflection and pass order unchanged.
    vec2 dh = vec2(0.);
    if (slotScale.z == 0.) {
        dh = vec2(sampleMap(reliefMap, uv + vec2(texels.x, 0), dx, dy).a -
                      sampleMap(reliefMap, uv - vec2(texels.x, 0), dx, dy).a,
                  sampleMap(reliefMap, uv + vec2(0, texels.y), dx, dy).a -
                      sampleMap(reliefMap, uv - vec2(0, texels.y), dx, dy).a);
    }
    vec2 gradient = dh * sizeReliefPlane.z / (2. * texels * sizeReliefPlane.xy);
#ifdef ROOM_MATERIAL
    gradient *= keep;
#endif
    // A mirrored rib land increases V on the opposite side of its guide. The two Jacobians
    // distinguish it from a rotated land without reflecting the machined world-space slope.
    vec2 px = dFdx(positionM), py = dFdy(positionM);
    float orientation = (px.x * py.y - px.y * py.x) * (dx.x * dy.y - dx.y * dy.x) < 0. ? -1. : 1.;
    vec2 slope = (vec2(local.x, -local.y) - gradient * max(.12, local.z)) * slotScale.y;
#ifdef ROOM_MATERIAL
    slope=transpose(textureRotation)*slope;
#endif
    slope.y = slope.y * orientation - surface.z * max(.12, local.z);
    vec3 n = normalize(vec3(tangent * slope.x + across * slope.y, max(.12, local.z)));
#ifdef ROOM_MATERIAL
    // Paint about two millimetres thick: its broken edge catches the light on one side.
    vec2 edgeSlope = paintEdge * .002 * slotScale.y;
    n = normalize(vec3(n.xy / n.z + edgeSlope * min(1., .6 / max(length(edgeSlope), 1e-4)), 1.));
#endif
    // Diffuse pigment and roughness-dependent specular are evaluated in linear light.
    vec3 l = normalize(lightMode.xyz), halfway = normalize(l + vec3(0, 0, 1));
    float rough = clamp(response.x, .05, 1.), metal = response.y;
    float visibility = mix(1., .94 + .06 * detail.a, slotScale.y) * day.x;
    vec3 lighting = levelLight(n, visibility, sunLit);
    float shade = dot(pow(lighting, vec3(1. / 2.2)), vec3(.2126, .7152, .0722));
    vec3 diffuse = albedo.rgb * lighting;
    // Brass masks reflect warm; the bare steel of a layered base reflects its own colour.
    vec3 metalColour = mix(vec3(.58, .34, .13), albedo.rgb, .4);
#ifdef ROOM_MATERIAL
    metalColour = mix(metalColour, albedo.rgb, layerAmounts.w);
#endif
    vec3 reflectance = mix(vec3(.045), metalColour, metal);
    vec3 spec =
        reflectance * pow(max(dot(n, halfway), 0.), mix(95., 5., rough * rough)) * (1. - rough * .72) * sunLit;
    for (int i = 0; i < int(lampFrame.z); i++) {
        float gloss = pow(max(dot(n, normalize(lampTowards[i] + vec3(0, 0, 1))), 0.), mix(95., 5., rough * rough));
        spec += reflectance * gloss * (1. - rough * .72) * lampReceived[i] * lampLit[i];
    }
    vec3 color = displayColor((diffuse + spec) * sizeReliefPlane.w);

#ifdef ROOM_MATERIAL
    // An exposed rear window transmits exterior light into the room. The original glass map
    // controls its distribution; the crown receives more sky than the sheltered sill.
    if (slotScale.x == 8. && capTransition.y < 0.) {
        vec2 pane = clamp(vec2(capTransition.x, -1. - capTransition.y), 0., 1.);
        float jamb = smoothstep(.0, .19, min(pane.x, 1. - pane.x));
        // Rolled glass brightens toward the open upper sky, with a cooler reflected sill.
        // The registered transmission and painterly luminance preserve variation within each light.
        float crown=smoothstep(.04,finishOptics.w,1.-pane.y);
        float sky=response.b*(.29+.71*jamb)*(.37+.63*crown)*
                  (.83+.17*dot(albedo.rgb,vec3(.21,.72,.07)));
        // Height and roughness soften the rolled glass without painting over its master pigment.
        float haze=mix(.84,1.08,response.r);
        vec3 transmitted = mix(vec3(.33,.44,.47),vec3(.98,.61,.30),crown) * sky * haze *
                           finishOptics.y * (.68 + .32 * max(l.z, 0.)) * day.x;
        // Two soft diagonal reflections across each pane, and grime settled towards the sill.
        float d = pane.x + .55 * pane.y;
        float sheen = .55 * exp(-pow((d - .42) / .07, 2.)) + .35 * exp(-pow((d - .58) / .025, 2.));
        float grime = smoothstep(.55, 1., pane.y) * (.65 + .35 * detail.a);
        vec3 glazed = (diffuse + spec) * sizeReliefPlane.w + transmitted + sheen * vec3(.16, .18, .19) * jamb;
        color = displayColor(mix(glazed, glazed * vec3(.78, .74, .66), .45 * grime));
        albedo.a = max(albedo.a, .90);
        response.b *= .18;
    } else if (capTransition.y < -9.5) {
        // A frame member behind the gameplay plane: the further back, the darker and flatter it is.
        float back = clamp(-10. - capTransition.y, 0., 1.);
        vec3 level = normalize(mix(n, vec3(0, 0, 1), .4 * back));
        vec3 shade = albedo.rgb * levelLight(level, visibility, sunLit);
        color = displayColor((shade * mix(.97, .64, back) * vec3(.90, .99, 1.02) + spec * (1. - .6 * back)) *
                             sizeReliefPlane.w);
    } else if (capTransition.y < -2.5) {
        // The rear sheet receives less indirect light beside its returns and under the ceiling.
        vec2 room = clamp(vec2(capTransition.x, -3. - capTransition.y), 0., 1.);
        float exposed = smoothstep(.0, finishOptics.z, min(room.x, 1. - room.x)) *
                        smoothstep(.0, .875 * finishOptics.z, min(room.y, 1. - room.y));
        vec3 lit = (diffuse * mix(vec3(.48,.53,.55), vec3(1.05,1.10,1.08), exposed) + spec) * sizeReliefPlane.w;
        // Air between the gameplay plane and the rear wall: a little less colour, a little cooler.
        lit = mix(lit, vec3(dot(lit, vec3(.2126, .7152, .0722))), .22) * vec3(.95, .98, 1.02);
        color = displayColor(lit);
    }
#endif
#ifdef ROOM_MATERIAL
    albedo.a*=finishOptics.x;
#endif
    color = painted(color, shade);
    color = inspectSurface(color, albedo.rgb, n, detail.a, rough, metal);
    float weight = surface.w;
    pixel = vec4(color, albedo.a * (1. - response.b) * clamp(weight, 0., 1.));
}
