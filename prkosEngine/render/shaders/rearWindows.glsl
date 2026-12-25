// Light that enters through the rear windows from behind the level, for every surface inside: the buildings'
// (building.frag) and the characters' (model.frag). Looking through the rear wall, only empty samples of the
// shadow lattice show sky. Each step towards the source crosses a different part of the window. An
// intervening sill, partition or storey cuts the beam before it can enter the neighbouring room.
//
// `lattice` and `size` are the lattice as latticeShadows() (shadow.glsl) takes it, `position` where the surface
// is drawn in its frame, `z` its depth and `surfaceM` how far that lies behind the building's front, metres;
// `backM` how far behind it the rear wall stands, `towards` the direction towards the light (z < 0),
// `metresPerUnit` and `rise` the view's. Returns the share of the direct light that reaches the surface (x) and
// the lit share of the air between it and the front (y), both 0 to 1.
#include "latticeDepth.glsl"
vec2 rearWindowLight(sampler2D depthMap, vec4 lattice, vec2 size, vec2 position, float z, float surfaceM,
                     float backM, vec3 towards, float metresPerUnit, float rise) {
    float surface = clamp(surfaceM, 0., backM);
    vec2 dir = towards.xy / max(.05, -towards.z);
    dir.y -= rise; // the rear of the oblique projection is drawn higher
    vec2 start = (position - lattice.xy) * lattice.z;
    vec2 offset = dir * (backM * lattice.z);
    float scatter = 0.;
    float depthAtFront = z - surfaceM / metresPerUnit;
    float toWall = 1. - surface / backM;
    // The projected sill should stay smooth even when a footprint spans many pixels.
    // Sample the surface separately so its shadow is independent of the fog step size.
    vec2 hit = start + offset * toWall;
    float direct = 0.;
    if (all(greaterThanEqual(hit, vec2(1))) && all(lessThan(hit, size - 1.))) {
        vec4 sky = step(vec4(1e29), textureGather(depthMap, hit / vec2(textureSize(depthMap, 0)), 0));
        vec2 f = fract(hit - .5);
        direct = mix(mix(sky.w, sky.z, f.x), mix(sky.x, sky.y, f.x), f.y);
    }
    int steps = int(clamp(ceil(length(offset) * .28), 5., 32.));
    float ds = 1. / float(steps);
    for (int i = 0; i < steps; ++i) {
        float t = (float(i) + .5) * ds;
        vec2 p = start + offset * t;
        if (any(lessThan(p, vec2(0))) || any(greaterThanEqual(p, size))) break;
        float depth = texelFetch(depthMap, ivec2(p), 0).r;
        bool stopped = isThin(depth) ? stops(depth, depthAtFront + (surface + t * backM) / metresPerUnit, 0.)
                                     : depth < depthAtFront + .12 / metresPerUnit;
        if (stopped) {
            if (t <= toWall) direct = 0.;
            break;
        }
        scatter += step(1e29, depth) * clamp((t - toWall) * float(steps) + .5, 0., 1.);
    }
    return vec2(direct, scatter * ds);
}
// The part of a light from behind that comes round to the front (prkos::paint::SkyLight::front): from the
// same side and height, but in front of the level.
vec3 frontOf(vec3 towards) {
    return normalize(vec3(towards.xy, abs(towards.z)));
}
