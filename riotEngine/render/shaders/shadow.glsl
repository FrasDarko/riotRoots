// The sun's shadows (riot::paint::PainterlyRenderer), shared by every shader that lights a surface in them:
// rock and rooms. They are cast every frame on a lattice fixed in the level, from the depth of everything
// drawn with them, in the terrain's units (+z away from the viewer); `soft` holds the softened shadow,
// `depth` what lies nearest in each texel (far where nothing does). `lattice` is its corner in the
// surface's metres, its texels per metre and 1 when it is cast, `size` its texels in use.

// The shadow at `position` (the surface's metres) on a surface at depth `z`, 0 to 1: the lattice's four
// nearest texels, each by its distance and by how close its depth is to z, so that the shadow does not bleed
// across depth edges (the terrain painter's bilateral sampling).
float sunShadow(sampler2D soft, sampler2D depth, vec4 lattice, vec2 size, vec2 position, float z) {
    if (lattice.w == 0.) {
        return 0.;
    }
    vec2 f = clamp((position - lattice.xy) * lattice.z - .5, vec2(0), size - 1.001);
    ivec2 p = ivec2(f);
    vec2 t = f - vec2(p);
    vec4 weight = vec4((1. - t.x) * (1. - t.y), t.x * (1. - t.y), (1. - t.x) * t.y, t.x * t.y);
    const ivec2 corner[4] = ivec2[](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1));
    float sum = 0., closest = 1e30, shadow = 0.;
    int best = 0;
    for (int k = 0; k < 4; k++) {
        float zk = texelFetch(depth, p + corner[k], 0).r;
        if (zk >= 1e29) {
            weight[k] = 0.;
            continue;
        }
        float dz = zk - z;
        weight[k] /= 1. + .5 * dz * dz;
        sum += weight[k];
        if (abs(dz) < closest) {
            closest = abs(dz);
            best = k;
        }
    }
    if (sum < 1e-4) {
        return texelFetch(soft, p + corner[best], 0).r;
    }
    for (int k = 0; k < 4; k++) {
        shadow += texelFetch(soft, p + corner[k], 0).r * weight[k];
    }
    return shadow / sum;
}
