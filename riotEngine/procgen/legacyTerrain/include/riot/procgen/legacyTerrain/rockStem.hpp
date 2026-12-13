#pragma once
/// @file
/// @brief Reference-derived geological stems for RIOT Engine, independent of presentation and gameplay.
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include <array>

namespace riot::legacyTerrain {
/// @brief Experimental shape family for a single rooted formation, in G2 comparison order.
enum class StemMethod { Independent, VariableWidth, Blended };
/// @brief Metric authored routes and bounded root contact. +Y points down. Paths may run in either order.
struct StemInput {
    organic::Path platform, ground; ///< Exact open authored lines, with distinct stable owners.
    std::vector<organic::Reservation> reservations; ///< Authored closed clearance boxes in world metres.
    double rootX{}, rootWidthM{}; ///< Horizontal centre and extent of the usable receiver interval.
    double neckRatio{};           ///< Optional horizontal waist width / cap span, strictly between 0 and 1.
    double waistDepth{};     ///< Fraction of centre rise from cap to neck, within (0.1, 0.9). Zero selects
                             ///< automatic proportions.
    std::uint32_t seed = 37; ///< Combined with the two stable route IDs for local variation.
    bool operator==(const StemInput&) const = default;
    /// @brief Load one elevated and one ground route in v1 terrain JSON with a stemStudy contact declaration.
    /// @param path UTF-8 JSON document on disk. All distances are in metres.
    /// @return Owned input ready for validation at generation time.
    /// @throws std::exception on malformed data or unsupported route composition.
    static StemInput load(const std::filesystem::path& path);
};
/// @brief Independent steady-clock CPU stages, in microseconds, for one cache lookup or generation.
struct StemTimings {
    double construction{}, sampling{}, blending{}, validation{}, triangulation{};
    bool reused{};
};
/// @brief Owned visual geometry. The ring closes implicitly. Triangles have positive world signed area.
struct StemGeometry {
    organic::Ring outline;
    std::vector<std::array<WorldPoint, 3>> triangles;
    std::array<WorldPoint, 2> neck{}, root{}; ///< Paired left and right contour landmarks in metres.
    std::string diagnostic;                   ///< An unresolved input publishes a reason and empty geometry.
};
/// @brief One stable formation's synchronous cache. Owner-thread updates replace the last result atomically
/// with respect to exceptions. Unrelated owners use separate instances. No camera or global cache.
class RockStem {
public:
    /// @brief Generate or reuse the contour for the full authored input and experiment.
    /// @return An owned result borrowed until the next changed update or destruction.
    /// @param input Exact authored lines, reservations, seed and receiver. The caller retains its input.
    /// @param method Select the side construction and bounded root treatment.
    /// @param timings Optional profiling output, reset on each call.
    const StemGeometry& update(const StemInput& input, StemMethod method, StemTimings* timings = nullptr);

private:
    std::optional<StemInput> previous;
    StemMethod family{};
    StemGeometry current;
};
} // namespace riot::legacyTerrain
