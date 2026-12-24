/// @file
/// @brief Optional camera-only filtering of ordered building spans.
/// @code BuildingFilter f; f.prepare(vertices,2); f.filter(vertices,view,runs,stats); @endcode
#pragma once
#include "buildingRanges.hpp"
#include "prkos/sokrat/occlusion.hpp"
namespace prkos::paint {
/// Identical to the building vertex uniforms, including float rounding.
struct BuildingView {
    std::array<float, 4> camera;
    float front, units, low, inverseSpan;
    int width, height, columns;
    bool operator==(const BuildingView&) const = default;
};
/// One filter per immutable upload. Never used by a light or by the material cache.
struct BuildingFilter : BuildingRanges {
    sokrat::OcclusionMask mask;
    using Run = TriangleRuns::Run;
    static constexpr unsigned maxCandidates = 4096;
    std::array<unsigned, maxCandidates> indices;
    std::array<bool, maxCandidates> pinned;
    std::array<Run, maxCandidates * 2> output;
    unsigned retained{};
    // Static triangles only. A new upload destroys this entire cache. Light, actors and rock
    // may change without affecting the proof against every possible rock depth.
    std::array<Run, maxCandidates> prior;
    std::size_t priorCount{};
    BuildingView priorView{};
    OcclusionWork cached{};
    bool ready = false;
    /// Optional admission control. Only a fresh proof can omit geometry. A new upload
    /// starts with an immediate trial. A miss never extends a previous hidden decision.
    unsigned weak{}, skip{};
    bool adaptiveTrial() {
        if (skip) {
            --skip;
            return false;
        }
        return true;
    }
    void benefit(bool hidden) {
        if (hidden) {
            weak = 0;
        } else if (weak >= 59) {
            skip = 29;
        } else {
            ++weak;
        }
    }
    void prepare(std::span<const BuildingVertex> vertices, double metres) {
        ready = false;
        weak = skip = 0;
        BuildingRanges::prepare(vertices, metres);
    }
    /// True if output[0..retained) replaces the frustum list. All capacity failures fail open.
    bool filter(std::span<const BuildingVertex> vertices, const BuildingView& view, std::span<const Run> runs,
                OcclusionWork& stats);
};
} // namespace prkos::paint
