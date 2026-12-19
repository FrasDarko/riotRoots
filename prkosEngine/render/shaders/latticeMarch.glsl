// Rays through the shadow lattice (prkos::paint::PainterlyRenderer): `depth` holds the nearest depth of each
// texel in the terrain's units (EMPTY or more where nothing is), `min4` and `min16` the nearest of each 4 x 4
// and 16 x 16 block. Rock, rooms, castings and buildings are solid behind their
// nearest depth. Shared by the passes that
// cast shadows on the lattice (shadowMarch.frag, lampMarch.frag) and on the models, which look through it from
// the ends of their capsules (modelSamples.frag). A ray takes a texel per step from `f` at depth `z`, moving `step` texels (at
// most one along each axis) and `dz` deeper, skips the blocks that cannot stop it, and ends where it leaves
// the `size` texels in use.

const float EMPTY = 1e29;

// Whether nothing in the block of `size` texels around `f` (whose nearest depths `level` holds) lies in front
// of the ray by more than `bias` all the way through the block, and in `n` the steps to its last texel in the
// block, at most `left`.
bool passesBlock(sampler2D level, int size, vec2 f, vec2 step, vec2 inverse, float z, float dz, float bias,
                 int left, out int n) {
    ivec2 p = ivec2(f);
    vec2 start = vec2(p & ivec2(-size));
    float tx = step.x < 0.   ? (start.x - f.x) * inverse.x
               : step.x > 0. ? (start.x + size - f.x) * inverse.x
                             : 1e9;
    float ty = step.y < 0.   ? (start.y - f.y) * inverse.y
               : step.y > 0. ? (start.y + size - f.y) * inverse.y
                             : 1e9;
    n = min(int(ceil(min(tx, ty))) - 1, left);
    float deepest = max(z, z + float(max(n, 0)) * dz);
    return texelFetch(level, p / size, 0).r >= deepest - bias;
}

vec2 inverseOf(vec2 step) {
    return vec2(step.x != 0. ? 1. / step.x : 0., step.y != 0. ? 1. / step.y : 0.);
}

// Whether the ray meets anything in front of it by more than `bias` within `last` steps: not once it comes
// nearer than `nearest` - 1, which nothing is.
bool latticeMeets(sampler2D depth, sampler2D min4, sampler2D min16, vec2 f, float z, vec2 step, float dz,
                  float bias, int last, vec2 size, float nearest) {
    vec2 inverse = inverseOf(step);
    for (int s = 0; s < last;) {
        f += step;
        z += dz;
        s++;
        if ((dz <= 0. && z < nearest - 1.) || f.x < 0. || f.y < 0. || f.x >= size.x || f.y >= size.y) {
            return false;
        }
        int n;
        if (passesBlock(min16, 16, f, step, inverse, z, dz, bias, last - s, n) ||
            passesBlock(min4, 4, f, step, inverse, z, dz, bias, last - s, n)) {
            if (n > 0) { // Nothing in this block for the ray: on to the last step still inside it.
                f += float(n) * step;
                z += float(n) * dz;
                s += n;
            }
            continue;
        }
        if (texelFetch(depth, ivec2(f), 0).r < z - bias) {
            return true;
        }
    }
    return false;
}

// Whether the ray meets anything in front of it on its way to the point `to` (texels) at depth `toZ`, a
// texel per step: the lamps' march.
bool latticeMeetsTowards(sampler2D depth, sampler2D min4, sampler2D min16, vec2 f, float z, vec2 to, float toZ,
                         float bias, vec2 size, float nearest) {
    vec2 away = to - f;
    float length2d = length(away);
    if (length2d < 1.) {
        return false;
    }
    return latticeMeets(depth, min4, min16, f, z, away / length2d, (toZ - z) / length2d, bias, int(length2d),
                        size, nearest);
}

// Whether the ray, from its first texel on, comes to lie behind something within `last` steps (a texel no
// farther than it): then `f` and `z` are where it does.
bool latticeReaches(sampler2D depth, sampler2D min4, sampler2D min16, inout vec2 f, inout float z, vec2 step,
                    float dz, int last, vec2 size) {
    vec2 inverse = inverseOf(step);
    for (int s = 0; s <= last;) {
        if (f.x < 0. || f.y < 0. || f.x >= size.x || f.y >= size.y) {
            return false;
        }
        // a block all of which lies behind the ray, as far as it goes in it: past it
        int n;
        if (passesBlock(min16, 16, f, step, inverse, z, dz, -1e-3, last - s, n) ||
            passesBlock(min4, 4, f, step, inverse, z, dz, -1e-3, last - s, n)) {
            n = max(n, 0) + 1;
        } else if (texelFetch(depth, ivec2(f), 0).r <= z) {
            return true;
        } else {
            n = 1;
        }
        f += float(n) * step;
        z += float(n) * dz;
        s += n;
    }
    return false;
}
