// The models' shadows (prkos::paint::PainterlyRenderer): each model stands for a few capsules, one along each
// of its larger joints (prkos::paint::ModelPass::capsules), whose shadows are found where they fall, soft,
// from wherever the light comes. Shared by the passes that lay them over the shadow lattice
// (modelShadow.frag) and by the models, which take each other's (model.vert). strip.glsl comes before it.
//
// The including shader declares among its uniforms `capsuleFrame`: the number of models, the half width of a
// shadow's soft edge where it leaves a capsule and how much it widens per metre on from there; `casters`, two
// for each model: the sphere round its capsules (centre, radius), then its capsules' first and number; and
// `capsules`, two for each: one end and its radius, then the other end. All in one frame: metres as the level
// lies, not as it is drawn: x right, y down, z behind the gameplay plane.

// How much of a light `reach` metres away from `p` in the direction `dir` (unit) the other models
// take, excluding `self` and the carrier of `lamp` (-1 for the sun). The most any
// capsule takes, all of it within its shadow's core, less over its soft edge, which widens with the distance
// from the capsule, by `widens` per metre more than capsuleFrame has it; and nothing from a capsule on the far
// side of `p`.
// range.z carries one bit for each lamp that can reach this caster, excluding its own carrier.
float capsulesShadow(vec3 p, vec3 dir, float reach, int self, int lamp, float widens) {
    float shadow = 0.;
    widens += capsuleFrame.z;
    for (int m = 0; m < int(capsuleFrame.x); m++) {
        vec4 sphere = casters[2 * m], range = casters[2 * m + 1];
        if (m == self || (lamp >= 0 && (int(range.z) & (1 << lamp)) == 0)) {
            continue;
        }
        vec3 c = sphere.xyz - p;
        float tc = clamp(dot(c, dir), 0., reach);
        if (length(c - tc * dir) > sphere.w + capsuleFrame.y + widens * (tc + sphere.w)) {
            continue;
        }
        for (int i = int(range.x); i < int(range.x + range.y); i++) {
            vec4 a = capsules[2 * i];
            // the ray's nearest point to the segment from a to b, and how far from it
            vec3 e = capsules[2 * i + 1].xyz - a.xyz, w0 = p - a.xyz;
            float ee = dot(e, e), de = dot(dir, e), dw = dot(dir, w0), ew = dot(e, w0);
            float across = ee - de * de;
            float u = across > 1e-8 ? clamp((ew - dw * de) / across, 0., 1.) : 0.;
            float along = u * de - dw;
            float t = clamp(along, 0., reach);
            u = ee > 1e-8 ? clamp((ew + t * de) / ee, 0., 1.) : 0.;
            float d = length(w0 + t * dir - u * e);
            float soft = capsuleFrame.y + widens * t;
            float side = clamp(1. + along / max(a.w, 1e-4), 0., 1.);
            shadow = max(shadow, (1. - smoothstep(a.w - soft, a.w + soft, d)) * side);
            if (shadow >= 1.) {
                return 1.;
            }
        }
    }
    return shadow;
}

// The same for lamp `lamp`, whose middle is `toLamp` from `p`: a point, or a strip `halfM` to either side of it.
// A strip's shadow is that of a few of its points, each soft over the share of the strip it stands for.
float lampCapsulesShadow(vec3 p, vec3 toLamp, float halfM, float reach, int self, int lamp) {
    float nearest = stripDistance(toLamp, halfM);
    if (nearest >= reach || nearest <= 1e-3) {
        return 0.;
    }
    if (halfM <= 0.) {
        return capsulesShadow(p, toLamp / nearest, nearest, self, lamp, 0.);
    }
    const int points = 4;
    vec2 angles = stripAngles(toLamp, halfM);
    float widens = (angles.y - angles.x) / float(2 * points), shadow = 0.;
    for (int k = 0; k < points; k++) {
        vec3 to = toLamp + vec3(stripPoint(angles, toLamp, halfM, (float(k) + .5) / float(points)), 0., 0.);
        float d = length(to);
        shadow += capsulesShadow(p, to / d, d, self, lamp, widens);
    }
    return shadow / float(points);
}
