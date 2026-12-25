/// @file
/// @brief The medium of the plane: one velocity field and the density it carries, fixed in the world.
/// @details Particles, smoke and fog move in the same velocity: a base wind, a swirl that is divergence-free
/// by construction (`(dpsi/dy, -dpsi/dx)` of a smooth stream function of place and time, seeded), and the
/// pushes effects give it (impulses, shockwaves, wind, vortices), which fade by `pushFade` per second.
/// Three kinds of density are kept apart: the atmosphere (a function of place, never carried), the dynamic
/// smoke effects inject (carried, fading by `decay`), and instant masks drawn by particles each frame (not
/// kept; the renderer adds them). This class holds the first two; `densityAt` adds them.
///
/// Its grids lie on a lattice fixed in the plane (`placeOnLattice`), so moving the camera moves no smoke:
/// when the grids move by whole cells their content moves with them, and what comes into view starts empty.
/// A cut clears the dynamic density. Resizing resamples it. Walls (the collision mask) take the velocity's
/// component into them away and stop the backward trace of the advection at the last open place, so smoke
/// does not leak through a thin wall even where the density beyond it is zero.
///
/// This is the CPU form, which the reference renderer and the tests use; `shaders/mediumStep.comp` is the
/// GPU form of the same step. Not thread-safe; one owner steps it in fixed steps.
///
/// @code
///   using namespace prkos::aether;
///   Medium medium({.wind = {.4, 0}, .seed = 7});
///   medium.place(simulated, {480, 270}, {240, 135}, false);
///   MediumPush blast{.kind = MediumKind::Shockwave, .centre = at, .radius = 6, .amount = 8, .ringRadius =
///   r}; medium.step(1. / 60, time, std::span(&blast, 1), {}, walls); prkos::WorldPoint v =
///   medium.velocityAt(p);   // what particles follow
/// @endcode
#pragma once
#include "prkos/aether/definition.hpp"
#include "prkos/aether/frame.hpp"
#include "prkos/aether/plane.hpp"
#include "prkos/aether/types.hpp"
#include "prkos/math/vector.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace prkos::aether {
/// @brief How the medium behaves when nothing pushes it. Starting values, to be tuned per level.
struct MediumSettings {
    WorldPoint wind{.3, 0};          ///< m/s everywhere.
    double swirl = .35;              ///< m/s: typical speed of the turbulence.
    double swirlSizeM = 3;           ///< Size of its eddies.
    double swirlSeconds = 8;         ///< Time for its pattern to change.
    double pushFade = 1.5;           ///< 1/s: how fast pushes fade.
    double decay = .05;              ///< 1/s: share of dynamic density lost per second.
    double maxDensity = 50;          ///< Upper bound of dynamic density.
    double atmosphere = .15;         ///< Density of the air everywhere.
    double atmosphereGradient = 0;   ///< Change of it per metre downwards (fog lying low: positive).
    double atmosphereReferenceY = 0; ///< Where the atmosphere has its base value.
    std::uint32_t seed = 1;
};

/// @brief What an effect does to the medium during one fixed step. Effects' MediumEventDefs become these.
struct MediumPush {
    MediumKind kind = MediumKind::Puff;
    WorldPoint centre{};
    double radius = 1;
    double amount = 1;
    double ringRadius = 0;   ///< Shockwave: where its front is in this step.
    double width = .5;       ///< Shockwave: front width.
    double speed = 20;       ///< Shockwave: front speed (sets how long a place feels it).
    double directionRad = 0; ///< Wind.
    bool once = true;        ///< Puff, Hollow, Impulse happen once; the others act per second.
    std::shared_ptr<const BlastBoundary> boundary{};
};

/// @brief Smoke a particle puts into the medium, applied in the step after it was drawn (a fixed rule: the
/// particles of a step read the medium that step finished, and feed the next one).
struct DensitySplat {
    WorldPoint centre{};
    double radius = .1;
    double perSecond = 0; ///< Density added per second over the disc.
    std::shared_ptr<const BlastBoundary> boundary{};
};

/// @brief The velocity and dynamic density of the plane.
class Medium {
public:
    explicit Medium(const MediumSettings& settings = {});

    /// @brief Change settings; the fields stay.
    void configure(const MediumSettings& settings);
    const MediumSettings& settings() const {
        return config;
    }

    /// @brief Lay the grids over `wanted` for this frame.
    /// @details The density cell is `wanted.width() / densitySize.width` rounded to a ladder of half octaves
    /// (`cellLadder`), so that zooming changes it rarely; the velocity grid covers the same area with its
    /// own size. Within one cell size content moves by whole-cell shifts; a new cell size resamples it; `cut`
    /// clears the dynamic density and the pushes.
    void place(const PlaneRect& wanted, GridSize densitySize, GridSize velocitySize, bool cut);

    /// @brief Advance by one fixed step. Order inside: pushes, velocity (walls applied), advection of the
    /// density with walls, decay, sources (the splats of the previous step and continuous pushes), clamp.
    /// When readVelocity is false and no density needs transport, only the pushes need updating.
    void step(double dt, double time, std::span<const MediumPush> pushes,
              std::span<const DensitySplat> sources, const CoverageMask& walls, bool readVelocity = true,
              bool adaptiveSmoke = false);

    /// @return Velocity at a plane point, m/s: the grid's (which includes wind and swirl), or wind and swirl
    /// alone outside it.
    WorldPoint velocityAt(WorldPoint p) const;
    /// @return Atmosphere plus dynamic density at a plane point.
    float densityAt(WorldPoint p) const;
    /// @return The atmosphere alone.
    float atmosphereAt(WorldPoint p) const;
    /// @return The swirl and wind at a point and time, without pushes or walls (for anything outside the
    /// grid).
    WorldPoint freeVelocity(WorldPoint p, double time) const;

    /// @brief One of the swirl's four plane waves: at a point and time it adds
    /// `amplitude * (ky, -kx) * cos(kx x + ky y + omega t + phase)`, m/s.
    struct SwirlWave {
        double kx = 0, ky = 0, amplitude = 0, omega = 0, phase = 0;
    };
    /// @return The swirl's waves (all with amplitude 0 when there is no swirl); `freeVelocity` is the wind
    /// plus their sum, and a GPU step takes them as they are.
    std::array<SwirlWave, 4> swirlWaves() const;

    const Grid<float>& density() const {
        return dynamic;
    }
    /// False guarantees an all-zero field. The analytic atmosphere is independent of it.
    bool hasSmoke() const {
        return smoke;
    }
    const Grid<math::Vec2>& velocity() const {
        return flow;
    }
    /// @return The effects' pushes on the velocity grid, as the next step starts from them.
    const Grid<math::Vec2>& pushes() const {
        return push;
    }
    const LatticeGrid& densityGrid() const {
        return densityLattice;
    }
    const LatticeGrid& velocityGrid() const {
        return velocityLattice;
    }
    /// @brief Forget all smoke and pushes (a reset of the world).
    void clear();
    /// @return Bytes held by the fields, both copies of each.
    std::size_t bytes() const;

private:
    void shift(Grid<float>& field, Grid<float>& spare, CellShift by);
    void shift(Grid<math::Vec2>& field, Grid<math::Vec2>& spare, CellShift by);
    float sampleDensity(const Grid<float>& field, WorldPoint p) const;
    WorldPoint sampleFlow(WorldPoint p) const;

    MediumSettings config;
    std::array<SwirlWave, 4> cachedWaves{};
    bool smoke = false;
    LatticeGrid densityLattice, velocityLattice;
    Grid<float> dynamic, dynamicNext; ///< Read the one, write the other, swap.
    Grid<math::Vec2> push, pushNext;  ///< Pushes of effects, fading.
    Grid<math::Vec2> flow; ///< Total velocity of the last step: wind + swirl + push, walls applied.
    Grid<float> wall;      ///< Collision coverage on the velocity grid, of the last step.
    Grid<float> wallFine;  ///< The same on the density grid.
    struct SmokeRange {
        int left, right; ///< Possible destinations in a density row, right exclusive.
    };
    std::vector<SmokeRange> smokeRows;
    double lastTime = 0;
    bool placed = false;
};
} // namespace prkos::aether
