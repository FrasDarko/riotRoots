/// @file
/// @brief Repeatable random numbers for particles: a function of who is born, never of when it is computed.
/// @details Every random value of a particle comes from hashing four keys: the instance's seed, the emitter,
/// the birth ordinal and what the number is for. Nothing depends on the GPU thread that runs it, an address
/// in memory, the frame rate or how many particles a quality setting keeps, so the same seed replays the
/// same events, and lowering the quality removes particles without changing the ones that stay.
/// The same arithmetic is written in GLSL in `shaders/aetherRandom.glsl`; change both together.
///
/// @code
///   using namespace prkos::aether;
///   std::uint32_t seed = instanceSeed(levelSeed, 42);              // once per effect instance
///   double life = uniform(seed, 3, 117, Draw::Lifetime);           // emitter 3, its 117th birth
///   double angle = range(seed, 3, 117, Draw::Direction, -.5, .5);
/// @endcode
#pragma once
#include <cstdint>

namespace prkos::aether {
/// @brief What a random number is drawn for. Each purpose has its own stream; never reorder the values.
enum class Draw : std::uint32_t {
    Lifetime = 1,
    Speed,
    Direction,
    PositionU,
    PositionV,
    Rotation,
    Spin,
    Size,
    Phase,
    Keep,        ///< Whether a thinned quality keeps this birth.
    Probability, ///< Whether an event with a probability fires.
    Colour,
    Count, ///< How many children an event spawns between its bounds.
};

/// @brief A 32-bit integer hash with good avalanche (the "lowbias32" finaliser). Pure integer arithmetic,
/// identical on every compiler and in GLSL.
constexpr std::uint32_t mix32(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

/// @return The random bits of one purpose of one birth of one emitter.
constexpr std::uint32_t drawBits(std::uint32_t seed, std::uint32_t emitter, std::uint32_t birth, Draw what) {
    std::uint32_t h = mix32(seed ^ 0x9e3779b9U);
    h = mix32(h ^ (emitter * 0x85ebca6bU));
    h = mix32(h ^ (birth * 0xc2b2ae35U));
    h = mix32(h ^ (std::uint32_t(what) * 0x27d4eb2fU));
    return h;
}

/// @return A number in [0, 1) with 24 random bits: exact in a float, as on the GPU.
constexpr double uniform(std::uint32_t seed, std::uint32_t emitter, std::uint32_t birth, Draw what) {
    return double(drawBits(seed, emitter, birth, what) >> 8) * (1.0 / 16777216.0);
}

/// @return A number in [low, high).
constexpr double range(std::uint32_t seed, std::uint32_t emitter, std::uint32_t birth, Draw what, double low,
                       double high) {
    return low + (high - low) * uniform(seed, emitter, birth, what);
}

/// @return The seed of an effect instance from its owner's seed and a serial the owner chooses (for
/// example the order in which a level's effects are placed, or `prkos::localSeed` of an authored id).
constexpr std::uint32_t instanceSeed(std::uint32_t ownerSeed, std::uint32_t serial) {
    return mix32(mix32(ownerSeed) ^ (serial * 0x632be5abU + 0x1b873593U));
}
} // namespace prkos::aether
