/// @file
/// @brief Projection of immutable geometry and moving silhouettes into a frame's optical masks.
/// @code
/// auto walks = std::span(ground.walks).first(ground.rockWalkCount);
/// WorldMasks masks({ground.rock, ground.taken, ground.structures, daylight.get(), walks});
/// Obstacles inputs = masks.prepare(plan, frame, actors, settings);
/// @endcode
#pragma once
#include "prkos/aether/gpuPlan.hpp"
#include "prkos/geometry/daylight.hpp"
#include "prkos/geometry/shapes.hpp"

#include <functional>
#include <memory>

namespace prkos::aether {
/// World-space atmosphere. Positive gradients increase density below the reference height.
struct WorldFog {
    float density{}, gradient{}, smoke = 1;
    double referenceY{};
    std::array<float, 3> colour{.51f, .58f, .655f};
    bool operator==(const WorldFog&) const = default;
};
/// How the painter clips the atmosphere. This never changes the transfer or simulation plan.
enum class FogEdges { Low, Sdf, Native, Adaptive };
/// Shared command-line key and human-readable label for one mode.
struct FogEdgeChoice {
    FogEdges mode;
    const char* key;
    const char* label;
};
inline constexpr std::array fogEdgeModes{FogEdgeChoice{FogEdges::Low, "low", "Low"},
                                         FogEdgeChoice{FogEdges::Sdf, "sdf", "SDF"},
                                         FogEdgeChoice{FogEdges::Native, "native", "Native"},
                                         FogEdgeChoice{FogEdges::Adaptive, "adaptive", "Adaptive"}};
/// Null for an invalid mode received from a tool.
constexpr const FogEdgeChoice* fogEdgeChoice(FogEdges mode) {
    for (const auto& choice : fogEdgeModes) {
        if (choice.mode == mode) {
            return &choice;
        }
    }
    return nullptr;
}
/// Controls for Aether's target planner and light transfer on the play plane.
struct WorldQuality {
    int profile = 1, step = 0, lightLimit = 128;
    /// Long side in pixels of the film and the sprites. Zero draws both with every pixel of the window at
    /// every step (Budget::fullImages); the light, its shadows and the smoke keep their own sizes.
    int outputWidth = 384;
    int memoryMiB = 64;
    /// Long side in pixels before the profile scales smoke and flow. Zero follows outputWidth.
    int simulationWidth = 0;
    bool shadows = true, level = true, actors = true, vegetation = true, sun = true, reuse = true;
    prkos::aether::ShadowMethod method = prkos::aether::ShadowMethod::Rhrc;
    FogEdges edges = FogEdges::Adaptive;
    float coverage = 1, thinKeep = .5f, sharpness = 6, sigmaPlane = 1.2f, scatter = 2;
    bool adaptiveSmoke = false;
    bool operator==(const WorldQuality&) const = default;
};
/// World and tools use the same sizing rules. Only a zero outputWidth follows the window's resolution.
TargetPlan worldTargets(const FrameContext& frame, const WorldQuality& quality);

/// Borrowed for the lifetime of a world. Each solid uses even-odd fill. Subtract the cuts once,
/// then union the structures (non-zero winding, including their openings).
struct WorldGeometry {
    std::span<const std::shared_ptr<const SolidRegion>> rock{};
    std::span<const Ring> cuts{};
    std::span<const std::vector<Ring>> structures{};
    const geometry::Daylight* daylight{};
    std::span<const Path> rockWalks{}; ///< Walkable rock tops, excluding building floors.
    std::span<const Ring> panes{};     ///< Of the structures, what light passes and nothing else does.
};
/// Gameplay for collision, Optical for light (the same less the panes), Front for the final cut against the
/// visible faces.
enum class SolidProjection { Gameplay, Optical, Front };
/// Visit half-open horizontal spans in contour compositing order (row, left, right, solid).
/// Optical and display masks share the same clipping, winding and building cut rules.
void projectSolids(const WorldGeometry& geometry, GridMap map, SolidProjection projection,
                   const std::function<void(int, int, int, bool)>& write);
struct MaskSettings {
    bool level = true;       ///< Static optical shadows. Collision and front cover are independent.
    float opacity = 1;       ///< Zero disables optical shadows only.
    WorldPoint towardsSun{}; ///< Projected direction. Zero disables the sun field.
    Rgb sunlight{};
    std::span<const WorldPoint> apertures{}; ///< Lamp openings in moving silhouettes only.
    bool deferFront = false;                 ///< The compositor may already have a higher-resolution cover.
};
/// A world's static contours stay cached on a world-fixed lattice until the grid changes.
/// All returned spans stay valid until the next call. The same masks feed both simulation and rendering.
class WorldMasks {
public:
    explicit WorldMasks(WorldGeometry world = {}) : geometry(world) {}
    Obstacles prepare(const TargetPlan& plan, std::uint64_t frame, std::span<const ObstacleShape> moving,
                      const MaskSettings& settings = {});
    /// Fetch the static fallback after prepare deferred it. Moving covers always populate Obstacles::front.
    CoverageMask frontCover();

private:
    WorldGeometry geometry;
    GridMap map;
    Grid<float> solid, optical, ///< The level for characters, and for light where it has panes.
        light, collision, staticFront, front, sky, daylight, sun;
    void rasterise(const GridMap& next);
    void stamp(const ObstacleShape& shape);
    void castSun(WorldPoint direction);
};
} // namespace prkos::aether
