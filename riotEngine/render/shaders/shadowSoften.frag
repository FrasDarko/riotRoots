#version 450
// A shadow on the lattice, softened along one axis: the mean of the texels within `size.z` texels of each
// texel in a row (`size.w` 0) or a column (1). The two one after the other take the mean of a square, as the
// terrain painter softens its shadow edges. The sun's has one channel, the lamps' one for each lamp.
layout(location = 0) out vec4 soft;
layout(set = 2, binding = 0) uniform sampler2D shadow;
layout(set = 3, binding = 0, std140) uniform Size {
    vec4 size; // xy: the lattice's texels in use; z: the reach of the mean in texels; w: 0 a row, 1 a column.
};
void main() {
    ivec2 here = ivec2(gl_FragCoord.xy), axis = size.w == 0. ? ivec2(1, 0) : ivec2(0, 1);
    int r = int(size.z), at = size.w == 0. ? here.x : here.y, used = int(size.w == 0. ? size.x : size.y);
    int lo = max(at - r, 0), hi = min(at + r, used - 1);
    vec4 sum = vec4(0);
    for (int k = lo - at; k <= hi - at; k++) {
        sum += texelFetch(shadow, here + k * axis, 0);
    }
    soft = sum / float(hi - lo + 1);
}
