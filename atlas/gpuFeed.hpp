/// @file
/// @brief Optional local Vulkan layer's non-blocking query results, on SDL's render thread.
/// @code
/// auto& sample = feed.samples[frame % feed.samples.size()];
/// @endcode
#pragma once
#include <array>
#include <cstdint>

namespace atlas {
inline constexpr const char* gpuProperty = "prkos.profile.atlas.v1";
struct GpuFeed {
    struct Measurement {
        std::uint64_t world{};
        long long frame = -1;
        std::uint64_t first{}, last{};
        unsigned pending{}, queries{};
        bool lost{};
    };
    std::array<Measurement, 128> samples{};
    double periodNs{};
    std::uint64_t world{};
    long long frame = -1;
    bool valid{};
};
} // namespace atlas
