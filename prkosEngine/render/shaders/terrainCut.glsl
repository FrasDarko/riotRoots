// The rock that buildings set into the terrain take (prkos/procgen/buildings/terrainCut.hpp: CutField), for the
// shaders that draw the rock (terrain.frag, rockDepth.frag): whether the rock drawn at `positionM` (level
// metres), `z` deep (the terrain's units), lies in what a building takes of it, or in the contact band at the
// edge of that, where the rock covers the outer edge of the building's shell. The field holds per texel the
// signed distance to the edge of the cut (metres, negative inside), how far back from the buildings' front
// the envelope reaches (0 outside it) and the signed distance to the edge of the envelope: four floats, the
// distances interpolated here, so that both edges are smooth. A building is drawn walkFrontM lower than where
// it lies and rises by the view's rise per metre back, so the point of the level a building would have drawn
// here at the rock's depth is where what is taken is looked up: the rock is cut in depth, as deep as each part
// reaches, and the rock behind that stays. The contact is looked up where the building's front is drawn, as
// the edge it covers is: rock whose face lies at the front covers all of it, rock further back less, and rock
// `view.z` metres or more behind the front none (the building stands out of it there, as it does).
//
// frame: the centre of texel (0, 0), level metres; texels per metre; 1 when there is a field.
// size: its texels across and down; the depth of the buildings' front, and the units per metre, of the
// terrain.
// view: the view's rise; how much lower than where it lies a building is drawn (walkFrontM); how far behind
// the buildings' front the rock still covers some of the contact, metres.
const int rockKept = 0;    // Rock: the rock as it is.
const int rockTaken = 1;   // In what a building takes: none of it is drawn.
const int rockContact = 2; // At the edge of a building's front, in its envelope: it covers the shell there.
// The field at a point of the level: the distance to the cut, the deepest depth round it and the distance to
// the envelope; off the field, nothing. The distances are interpolated between the four texels round the
// point (the field is not filtered by the sampler): the edges are the distances', not the texels'.
vec3 cutAt(sampler2D field, vec4 frame, vec4 size, vec2 at) {
    vec2 t = (at - frame.xy) * frame.z;
    if (t.x < 0. || t.y < 0. || t.x > size.x - 1. || t.y > size.y - 1.) {
        return vec3(1, 0, 1);
    }
    ivec2 i = clamp(ivec2(floor(t)), ivec2(0), ivec2(size.xy) - 2);
    vec2 f = t - vec2(i);
    vec4 a = texelFetch(field, i, 0), b = texelFetch(field, i + ivec2(1, 0), 0);
    vec4 c = texelFetch(field, i + ivec2(0, 1), 0), d = texelFetch(field, i + ivec2(1, 1), 0);
    vec4 near = mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
    return vec3(near.r, max(max(a.g, b.g), max(c.g, d.g)), near.b);
}
int rockCut(sampler2D field, vec4 frame, vec4 size, vec4 view, vec2 positionM, float z) {
    if (frame.w == 0.) {
        return rockKept;
    }
    float behind = max(z - size.z, 0.) / size.w;
    vec2 front = vec2(positionM.x, positionM.y - view.y);
    vec3 edge = cutAt(field, frame, size, front);
    // The share of the band between the envelope's edge (edge.z = 0) and the cut's (edge.x = 0) covered.
    float reach = 1. - behind / view.z;
    if (edge.z < 0. && edge.x >= 0. && behind < edge.y && -edge.z < reach * (edge.x - edge.z)) {
        return rockContact;
    }
    vec3 deep = behind > 0. ? cutAt(field, frame, size, front + vec2(0, view.x * behind)) : edge;
    return deep.x < 0. && behind < deep.y ? rockTaken : rockKept;
}
