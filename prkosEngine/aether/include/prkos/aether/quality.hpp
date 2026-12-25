/// @file
/// @brief Resolutions, budgets and what to give up first: the internal images of a frame, planned.
/// @details The plane is drawn into several logical images of different resolutions (sharp sprites, soft
/// sprites, density, velocity, emission, occlusion, received light, composition). `planTargets` sizes them
/// from the output, a quality profile and the area the frame needs, keeps every image on the same plane
/// rectangles (`plane.hpp`), and checks the light transfer against the memory budget *before* anything is
/// allocated: a transfer that does not fit takes a smaller valid size, and if none fits it is switched off
/// with a reason, leaving ambient fog and direct effects.
///
/// Profiles give the share of the output's width and height each image gets; the transfer's size is for a
/// 16:9 view before its margin, and grows with the margin and the aspect so that its cells stay as fine.
/// The numbers are starting values for a first measurement, not results.
///
/// | Image | Low | Medium | High | Ultra |
/// | --- | --: | --: | --: | --: |
/// | sharp sprites | 75 % | 100 % | 100 % | 100 % |
/// | soft sprites | 25 % | 50 % | 50 % | 100 % |
/// | density | 12.5 % | 25 % | 25 % | 50 % |
/// | velocity | 6.25 % | 12.5 % | 25 % | 25 % |
/// | R-HRC | 256 x 144 | 512 x 288 | 512 x 288 | 1024 x 576 |
///
/// `qualityStep` lowers a profile in the order AETHER_09 gives: first decorative particles and flipbook
/// blending, then soft sprites, density and velocity, then the transfer's resolution, at last the transfer
/// itself. Each step keeps the state of every effect. SOKRAT's `QualityGovernor` can drive the step as one
/// `QualitySetting` (best 0, least `qualitySteps - 1`): it already has the separate thresholds for lowering
/// and raising, the window and the waiting times the work order asks for, so Aether adds none of its own.
///
/// @code
///   using namespace prkos::aether;
///   Budget budget{.profile = Profile::Medium, .memoryBytes = 160u << 20};
///   TargetPlan plan = planTargets(budget, {1920, 1080}, visible, 2.0);
///   if (!plan.transferOn) { log(plan.transferOff); }
///   TargetPlan cheaper = planTargets(budget, {1920, 1080}, visible, 2.0, 3);   // three steps down
///   effects.setQuality(cheaper.simulation);
/// @endcode
#pragma once
#include "prkos/aether/plane.hpp"
#include "prkos/aether/system.hpp"
#include "prkos/aether/telemetry.hpp"
#include "prkos/aether/types.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace prkos::aether {
enum class Profile { Low, Medium, High, Ultra };
/// @return "low", "medium", "high", "ultra".
const char* profileName(Profile p);

/// @brief Shares of the output a profile gives each image, and the transfer's size for 16:9.
struct ProfileSpec {
    double sharp = 1, soft = .5, density = .25, velocity = .125;
    GridSize transfer{512, 288};
};
ProfileSpec profileSpec(Profile p);

/// @brief What the game (later SOKRAT) allows Aether. Without SOKRAT the program sets it from its options.
struct Budget {
    Profile profile = Profile::Medium; ///< Wanted.
    bool transfer = true;              ///< Whether the light transfer may run at all.
    std::optional<std::uint64_t>
        memoryBytes{};             ///< For all of Aether's images and the transfer; empty: no limit.
    std::optional<double> gpuMs{}; ///< Target time of Aether's passes; kept for the governor.
    /// Optional upper bound on the actual light grid, including the margin and lattice slack.
    /// Zero size keeps the profile. Does not change the simulation or the sprite targets.
    GridSize transferLimit{};
    /// Resolution from which the profile sizes its density and velocity fields. Empty follows output.
    GridSize mediumOutput{};
    /// Draw sharp and soft elements with every pixel of the output, whatever the profile and the step say.
    /// Their size then follows the window, so `memoryBytes` bounds only the fields and the transfer: a
    /// larger window never coarsens the light.
    bool fullImages = false;
};

/// @brief One logical image of a frame.
struct Target {
    const char* name = "";
    GridMap map;          ///< Its rectangle of the plane and its size.
    int bytesPerCell = 8; ///< As planned on the GPU (RGBA16F 8, RG16F 4, R16F 2, R8 1).
    int copies = 1;       ///< Held at once: 2 for a field stepped from its own last state.
    /// @return Whether the frame uses this image at all.
    bool used() const {
        return map.valid();
    }
    std::uint64_t bytes() const {
        return map.size.cells() * std::uint64_t(bytesPerCell) * std::uint64_t(copies);
    }
};

/// @brief The images of a frame, sized and placed.
struct TargetPlan {
    Profile profile = Profile::Medium;
    int step = 0; ///< Quality steps below the profile.
    GridSize output;
    PlaneRect visible, extended; ///< What the camera shows, and that with the margin.
    /// Sharp and soft sprites and the composition cover `visible`; the fields and the transfer cover
    /// `extended`, on lattices fixed in the plane (`placeOnLattice`), so they hold still as the view moves.
    Target sharp, soft, density, velocity, emission, occlusion, light, composite;
    double transferCellM = 0; ///< Metres per transfer cell; 0 when off.
    bool transferOn = true;
    std::string transferOff; ///< Why not, when off.
    std::string limitedBy;   ///< What made the plan smaller than asked, if anything.
    std::uint64_t imageBytes = 0;
    std::uint64_t transferBytes = 0;
    SimulationQuality simulation; ///< For EffectSystem::setQuality.
};

/// Number of quality steps below a profile (0 is the profile itself).
inline constexpr int qualitySteps = 7;
/// Coarsest step that still requests light transfer, subject to the grid and memory budgets.
inline constexpr int lastTransferStep = qualitySteps - 2;

/// @brief Plan a frame's images.
/// @param visible The plane rectangle the camera shows. @param marginM How far beyond it sources and
/// obstacles still count (also the reach of the transfer beyond the view).
/// @param step 0 for the profile as it is, up to `qualitySteps - 1` for the cheapest.
TargetPlan planTargets(const Budget& budget, GridSize output, const PlaneRect& visible, double marginM,
                       int step = 0);

/// @brief Copy what a plan decided into the frame's report (profile, limits, transfer, planned memory).
void reportPlan(const TargetPlan& plan, Telemetry& telemetry);
} // namespace prkos::aether
