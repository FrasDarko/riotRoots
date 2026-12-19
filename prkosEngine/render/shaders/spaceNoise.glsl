// The noises in space the buildings' material is made of (buildingMaterial.glsl, buildingSkin.frag): the
// arithmetic of prkosEngine/procgen/buildings/src/material.cpp, step by step; change both.
const mat3 turn = mat3(.8, -.6, 0., .36, .48, -.8, .48, .64, .6); // by columns
vec3 randomAt(ivec3 node, uint seed) {
    uvec3 n = uvec3(node);
    uint h = n.x * 0x8DA6B343u ^ n.y * 0xD8163841u ^ n.z * 0xCB1AB31Fu ^ seed * 0x9E3779B9u;
    h ^= h >> 16;
    h *= 0x45D9F3B5u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 16;
    return vec3(uvec3(h, h >> 10, h >> 20) & 1023u) / 511.5 - 1.;
}
vec3 eased(vec3 f) {
    return f * f * f * (f * (f * 6. - 15.) + 10.);
}
float gradientNoise(vec3 p, uint seed) {
    vec3 whole = floor(p), f = p - whole, u = eased(f);
    ivec3 node = ivec3(whole);
    float along[4];
    for (int k = 0; k < 4; k++) {
        ivec3 c = ivec3(0, k & 1, k >> 1);
        vec3 d = f - vec3(c);
        along[k] = mix(dot(randomAt(node + c, seed), d),
                       dot(randomAt(node + c + ivec3(1, 0, 0), seed), d - vec3(1, 0, 0)), u.x);
    }
    return mix(mix(along[0], along[1], u.y), mix(along[2], along[3], u.y), u.z);
}
vec3 valueNoise(vec3 p, uint seed) {
    vec3 whole = floor(p), u = eased(p - whole);
    ivec3 node = ivec3(whole);
    vec3 along[4];
    for (int k = 0; k < 4; k++) {
        ivec3 c = ivec3(0, k & 1, k >> 1);
        along[k] = mix(randomAt(node + c, seed), randomAt(node + c + ivec3(1, 0, 0), seed), u.x);
    }
    return mix(mix(along[0], along[1], u.y), mix(along[2], along[3], u.y), u.z);
}
// The same noise, and how it changes along each axis.
vec3 valueNoise(vec3 p, uint seed, out mat3 slopes) {
    vec3 whole = floor(p), f = p - whole, u = eased(f), steep = 30. * f * f * (f - 1.) * (f - 1.);
    ivec3 node = ivec3(whole);
    vec3 along[4], change[4];
    for (int k = 0; k < 4; k++) {
        ivec3 c = ivec3(0, k & 1, k >> 1);
        vec3 a = randomAt(node + c, seed), b = randomAt(node + c + ivec3(1, 0, 0), seed);
        along[k] = mix(a, b, u.x);
        change[k] = b - a;
    }
    vec3 low = mix(along[0], along[1], u.y), high = mix(along[2], along[3], u.y);
    slopes = mat3(steep.x * mix(mix(change[0], change[1], u.y), mix(change[2], change[3], u.y), u.z),
                  steep.y * mix(along[1] - along[0], along[3] - along[2], u.z), steep.z * (high - low));
    return mix(low, high, u.z);
}
