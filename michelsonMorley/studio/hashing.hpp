/// @file
/// @brief Content identities and stable derived numbers: what a revision, a cache key or a seed is made of.
/// @details A revision of a document is the 64-bit FNV-1a hash of its bytes, so two equal texts are one
/// revision wherever they came from (a save of our own, an editor, a copy). Derived seeds mix a scenario seed
/// with the stable id of what they belong to, so reordering a scene never changes another object's seed.
/// Not cryptographic: equal hashes of different texts are possible in principle and harmless here (the
/// texts themselves are compared wherever a wrong answer would lose work).
///
/// @code
///   using namespace michelsonMorley;
///   ContentHash revision = contentHash(text);                     // "is the file still what I read?"
///   std::uint32_t seed = derivedSeed(scene.seed, instance.id);    // the same for this instance forever
///   Hasher key;  key.add(revision).add(stepIndex).add(profileName);  std::uint64_t cacheKey = key.value();
/// @endcode
#pragma once
#include <cstdint>
#include <string_view>

namespace michelsonMorley {
/// @brief The identity of a text or a byte sequence.
using ContentHash = std::uint64_t;

/// @brief An incremental FNV-1a 64 hash of mixed values.
class Hasher {
public:
    Hasher& bytes(const void* data, std::size_t size) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            state = (state ^ p[i]) * 0x100000001b3ull;
        }
        return *this;
    }
    Hasher& add(std::string_view text) {
        add(std::uint64_t(text.size()));
        return bytes(text.data(), text.size());
    }
    Hasher& add(std::uint64_t value) {
        return bytes(&value, sizeof value);
    }
    Hasher& add(double value) {
        return bytes(&value, sizeof value);
    }
    std::uint64_t value() const {
        return state;
    }

private:
    std::uint64_t state = 0xcbf29ce484222325ull;
};

/// @return The revision of a text: the FNV-1a hash of its bytes.
inline ContentHash contentHash(std::string_view text) {
    return Hasher{}.bytes(text.data(), text.size()).value();
}

/// @return A seed for something with a stable id within a scenario: the same pair always gives the same
/// seed, and different ids give unrelated ones.
inline std::uint32_t derivedSeed(std::uint32_t scenarioSeed, std::string_view stableId) {
    std::uint64_t h = Hasher{}.add(std::uint64_t(scenarioSeed)).add(stableId).value();
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33;
    return std::uint32_t(h);
}
} // namespace michelsonMorley
