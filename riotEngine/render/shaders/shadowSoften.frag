#version 450
// A shadow on the lattice, softened: the mean of the 3 x 3 texels around each texel, as the terrain painter
// softens its shadow edges. The sun's has one channel, the lamps' one for each lamp.
layout(location = 0) out vec4 soft;
layout(set = 2, binding = 0) uniform sampler2D shadow;
layout(set = 3, binding = 0, std140) uniform Size {
    vec4 size; // xy: the lattice's texels in use.
};
void main() {
    ivec2 here = ivec2(gl_FragCoord.xy), used = ivec2(size.xy);
    vec4 sum = vec4(0);
    float count = 0.;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            ivec2 p = here + ivec2(x, y);
            if (all(greaterThanEqual(p, ivec2(0))) && all(lessThan(p, used))) {
                sum += texelFetch(shadow, p, 0);
                count += 1.;
            }
        }
    }
    soft = sum / count;
}
