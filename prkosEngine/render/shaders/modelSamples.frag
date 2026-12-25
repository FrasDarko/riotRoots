#version 450
#extension GL_GOOGLE_include_directive : require
// The shadows the rock and the buildings cast on the models, found at both ends of each of their capsules
// (prkos::paint::ModelPass::capsules), which model.vert spreads over each model: texel x for end x of the
// capsules in turn, in row 0 the sun's shadow, in row 1 each lamp's (a channel each). The lattice holds no
// model: an end takes what the rock and the buildings cast where its ray, followed on away from the light, comes
// to lie behind them (the same ray), softened as the lattice is; where that leaves the lattice first, the
// ray towards the light looks for them itself (latticeMarch.glsl). Towards a strip the rays look for them
// themselves, to points all along it.
layout(location = 0) out vec4 shadow;
layout(set = 2, binding = 0) uniform sampler2D depth;
layout(set = 2, binding = 1) uniform sampler2D min4;
layout(set = 2, binding = 2) uniform sampler2D min16;
layout(set = 2, binding = 3) uniform sampler2D sunSoft;  // What the rock and the buildings cast, softened:
layout(set = 2, binding = 4) uniform sampler2D lampSoft; // in the sun, and in the lamps' light.
layout(set = 3, binding = 0, std140) uniform Ends {
    vec4 ray;    // The screen direction towards the sun (unit), how much nearer it comes per texel, the bias.
    vec4 limits; // The nearest depth, the most steps, the lattice's texels in use (x, y).
    vec4 sunCast;  // Where the lattice holds the sun's shadow (texels x0, y0, x1, y1).
    vec4 lampCast; // And the lamps'.
    vec4 frame;    // Metres per texel, metres per unit of depth, the view's rise, the number of lamps.
    vec4 lamps[4]; // Each: where it is drawn in texels, its depth, its reach in metres.
    vec4 halves;   // Half the length of each lamp that is a strip, metres.
    vec4 ends[192]; // Each: where it is drawn in texels, its depth.
};
#include "shadow.glsl"
#include "latticeMarch.glsl"
#include "strip.glsl"

bool within(vec2 f, vec4 area) {
    return all(greaterThanEqual(f, area.xy)) && all(lessThan(f, area.zw));
}
// The softened shadows the lattice holds at `f`, `z` deep, in the lattice's texels.
void softAt(vec2 f, float z, bool lamps, out float sun, out vec4 lamp) {
    latticeShadows(sunSoft, lampSoft, depth, vec4(0, 0, 1, 1), limits.zw, f, z, lamps, sun, lamp);
}

void main() {
    ivec2 here = ivec2(gl_FragCoord.xy);
    vec2 f = ends[here.x].xy;
    float z = ends[here.x].z, sun;
    vec4 lamp;
    shadow = vec4(0);
    int steps = int(limits.y);
    if (here.y == 0) {
        vec2 at = f;
        float atZ = z;
        if (latticeReaches(depth, min4, min16, at, atZ, -ray.xy, ray.z, steps, limits.zw) &&
            within(at, sunCast)) {
            softAt(at, atZ, false, shadow.r, lamp);
        } else {
            bool meets =
                latticeMeets(depth, min4, min16, f, z, ray.xy, -ray.z, ray.w, steps, limits.zw, limits.x);
            shadow.r = meets ? 1. : 0.;
        }
        return;
    }
    for (int i = 0; i < int(frame.w); i++) {
        vec4 hangs = lamps[i];
        vec2 away = f - hangs.xy;
        float behind = (hangs.z - z) * frame.y, length2d = length(away);
        vec3 toLamp = vec3(-away * frame.x + vec2(0., frame.z * behind), -behind);
        float d = stripDistance(toLamp, halves[i]);
        if (d >= hangs.w) {
            continue;
        }
        if (halves[i] > 0.) {
            const int points = 16;
            vec2 angles = stripAngles(toLamp, halves[i]);
            for (int k = 0; k < points; k++) {
                float along = stripPoint(angles, toLamp, halves[i], (float(k) + .5) / float(points));
                bool meets = latticeMeetsTowards(depth, min4, min16, f, z, hangs.xy + vec2(along / frame.x, 0.),
                                                 hangs.z, ray.w, limits.zw, limits.x);
                shadow[i] += meets ? 1. / float(points) : 0.;
            }
            continue;
        }
        if (length2d < 1.) {
            continue;
        }
        vec2 at = f;
        float atZ = z;
        bool found = false;
        if (latticeReaches(depth, min4, min16, at, atZ, away / length2d, (z - hangs.z) / length2d,
                           int((hangs.w - d) / frame.x), limits.zw) &&
            within(at, lampCast)) {
            // within the lamp's reach, where lampMarch.frag cast its shadow
            float back = (hangs.z - atZ) * frame.y;
            found = length(vec3((hangs.xy - at) * frame.x + vec2(0., frame.z * back), -back)) < hangs.w;
        }
        if (found) {
            softAt(at, atZ, true, sun, lamp);
            shadow[i] = lamp[i];
        } else {
            bool meets =
                latticeMeetsTowards(depth, min4, min16, f, z, hangs.xy, hangs.z, ray.w, limits.zw, limits.x);
            shadow[i] = meets ? 1. : 0.;
        }
    }
}
