// The GPU twin of prkos/aether/random.hpp: the same integer hash, the same streams, the same 24-bit numbers.
// A particle's random values depend on (instance seed, emitter, birth ordinal, purpose) only: never on the
// thread, the slot it lands in or the frame rate.
// Purposes (Draw in random.hpp); never renumber.
const uint drawLifetime = 1u;
const uint drawSpeed = 2u;
const uint drawDirection = 3u;
const uint drawPositionU = 4u;
const uint drawPositionV = 5u;
const uint drawRotation = 6u;
const uint drawSpin = 7u;
const uint drawSize = 8u;
const uint drawPhase = 9u;
const uint drawKeep = 10u;

uint aetherMix32(uint x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint aetherDrawBits(uint seed, uint emitter, uint birth, uint what) {
    uint h = aetherMix32(seed ^ 0x9e3779b9u);
    h = aetherMix32(h ^ (emitter * 0x85ebca6bu));
    h = aetherMix32(h ^ (birth * 0xc2b2ae35u));
    h = aetherMix32(h ^ (what * 0x27d4eb2fu));
    return h;
}

// [0, 1) with 24 random bits: exactly the CPU's value, as a float.
float aetherUniform(uint seed, uint emitter, uint birth, uint what) {
    return float(aetherDrawBits(seed, emitter, birth, what) >> 8) * (1.0 / 16777216.0);
}
