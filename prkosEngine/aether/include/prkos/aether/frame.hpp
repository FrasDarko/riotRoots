/// @file
/// @brief What the game hands Aether each frame: time, camera, light sources and what stands in the way.
/// @details Every input has a safe meaning when it is missing: without sources nothing adds light, without
/// obstacles the plane is open, without medium nothing is seen of it; particles and textures stay visible
/// without the light transport. Masks and shape lists are borrowed for the duration of one call.
///
/// Three masks are kept apart on purpose (AETHER_08, rule 1): what blocks *light* in the plane, what
/// particles and the medium *collide* with, and what stands *in front* of the medium as the camera sees it.
/// A metal beam may cast a shadow in the fog while fog is still seen in front of it; a character in front of
/// the fog cuts it out of the picture without being a wall for its light.
///
/// @code
///   using namespace prkos::aether;
///   FrameContext frame{.frame = n, .elapsedSeconds = dt, .paused = menuOpen,
///                      .previous = lastView, .current = {camera, viewport}, .cameraCut = teleported};
///   LightSource lamp{.id = 7, .position = crawlerLampAt, .colour = {1, .8f, .5f}, .intensity = 4,
///                    .directional = true, .directionRad = heading, .apertureRad = .6};
///   FrameInputs inputs{.sources = std::span(&lamp, 1), .obstacles = {.light = wallMask}};
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/plane.hpp"
#include "prkos/aether/types.hpp"
#include "prkos/geometry/camera.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <span>

namespace prkos::aether {
/// @brief The camera of a frame as the game drew it.
struct ViewState {
    Camera camera;
    Viewport viewport{1920, 1080, 1920, 1080};
};

/// @return The rectangle of the plane the view shows. @pre The viewport has positive pixel sizes.
PlaneRect visibleRect(const ViewState& view);

/// @brief One frame's time and view.
struct FrameContext {
    std::uint64_t frame = 0;     ///< Increases by one per drawn frame; resources retire by it.
    double elapsedSeconds = 0;   ///< Game time since the previous frame, already scaled; never wall time.
    bool paused = false;         ///< No time passes: no emission, no motion, no catching up afterwards.
    ViewState previous, current; ///< Last frame's view and this one's.
    bool cameraCut = false;      ///< The view jumped: history in screen-fixed images cannot be carried over.
    GridSize output{1920, 1080}; ///< Size of the HDR image Aether returns.
    double marginM = 2;          ///< Sources and obstacles this far outside the view still count.
};

/// @brief Where an instance of an effect is and how fast it moves.
struct Transform {
    WorldPoint position{};  ///< Plane metres.
    double rotationRad = 0; ///< Turns the effect's local frame (positive turns x towards y: clockwise).
    double scale = 1;       ///< Scales the effect's local positions and particle sizes.
    WorldPoint velocity{};  ///< m/s: what particles may inherit at birth.
};

/// @brief A light source in the plane that is not part of an effect: a lamp, a glowing core, a window.
/// @details Its light enters the same transfer as every effect's. A directional source sits in an opaque
/// housing of radius `housingM` open over `apertureRad` around `directionRad`: the light leaves only
/// through the opening and real obstacles shadow the beam beyond it. Nothing the caller marks as the
/// source's own body (a Crawler's silhouette) may fill the opening; Aether clears the obstacle masks inside
/// the housing for that reason.
struct LightSource {
    std::uint64_t id = 0; ///< Stable from frame to frame.
    SourceShape shape = SourceShape::Disc;
    WorldPoint position{}; ///< Disc and box centre, or a segment's first end.
    WorldPoint to{};       ///< Segment: second end.
    double radius = .05;   ///< Disc radius (finite: a point would flicker as it moves between cells).
    WorldPoint halfSize{.05, .05};
    Rgb colour{1, 1, 1};  ///< Linear.
    double intensity = 1; ///< Power; a receiver 1 m away in open space gets intensity / (2 pi).
    bool directional = false;
    double directionRad = 0;
    double apertureRad = 3.141592653589793;
    /// Radius of the housing around a directional source. The masks are cleared only inside it, so it must
    /// cover the lamp's own body: a body drawn beyond it closes the opening.
    double housingM = .12;
    bool alsoIn3D = false; ///< Also offer this effect source to the scene material renderer.
    bool opaque = false;   ///< The emitting surface blocks light that arrives from elsewhere.
};

/// @brief A simple shape that blocks light, collides, or hides the medium.
enum class ObstacleKind { Box, Disc, Segment };
struct ObstacleShape {
    ObstacleKind kind = ObstacleKind::Box;
    WorldPoint centre{};         ///< Box and disc centre, or a segment's first end.
    WorldPoint to{};             ///< Segment: second end.
    WorldPoint halfSize{.5, .5}; ///< Box.
    double radius = .5;          ///< Disc radius, or a segment's half thickness.
    float coverage = 1;          ///< Share of light it blocks, 0 to 1 (1: a wall; .4: a grating).
    bool blocksLight = true;
    bool collides = true;
    bool hidesMedium = false; ///< Stands in front of the medium as the camera sees it.
};

/// @brief A borrowed coverage image (0: open, 1: closed) on a grid of the plane.
struct CoverageMask {
    GridMap map;
    std::span<const float> values; ///< map.size.cells() values, row-major; empty: no mask.
    bool empty() const {
        return values.empty() || !map.valid();
    }
    /// @return Coverage at a plane point, bilinear, 0 outside the mask.
    float sample(WorldPoint p) const;
};

/// @brief Everything that stands in the way this frame.
struct Obstacles {
    std::span<const ObstacleShape> shapes;
    CoverageMask light;           ///< C: blocks light in the plane.
    CoverageMask collision;       ///< Particles and the medium do not enter it.
    CoverageMask front;           ///< M_front: stands in front of the medium for the camera.
    CoverageMask sky{};           ///< Fraction of ambient sky light in the medium. Empty means open sky.
    CoverageMask sun{};           ///< Visibility of the common parallel light on the play plane.
    Rgb sunlight{};               ///< Radiance of the sun or moon before occlusion.
    std::uint64_t validFrame = 0; ///< The frame the masks were made for; older ones are used and reported.
};

/// Optional gameplay geometry in world metres. For world particles this replaces the
/// view-dependent collision mask. Explicit obstacle shapes still apply, and the medium
/// keeps its grid. Set cellM to the smallest feature the particle sweep must detect.
struct ParticleSolids {
    std::function<bool(WorldPoint)> contains;
    double cellM = .02;
    std::uint64_t revision{}; ///< Nonzero for geometry that stays fixed until its revision changes.
};

/// First solid along each ray from a burst. Shared by the plume, pressure front and medium.
struct BlastBoundary {
    WorldPoint origin;
    double radius{};
    std::uint64_t revision{};
    std::array<float, 384> distances{};
    bool contains(WorldPoint p) const;
};

/// @brief The world-level inputs of one frame. All spans are borrowed for the call.
struct FrameInputs {
    std::span<const LightSource> sources;
    Obstacles obstacles;
    PlaneFrame plane; ///< Only for 3D callers; a 2D game keeps the default.
    ParticleSolids particleSolids{};
};
} // namespace prkos::aether
