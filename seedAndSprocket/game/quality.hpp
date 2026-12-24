/// @file
/// @brief How finely the game is drawn: what the player wants, what the player allows, and what is taken now.
/// @details The rock and the shadows each have a finest quality (`--detail`, `--shadow-detail`) and a
/// coarsest
/// (`--least-detail`, `--least-shadow-detail`). Between them prkos::sokrat::QualityGovernor chooses by how
/// long the frames take, one step at a time, and every change is written to the log with its reason and what
/// came of it. In fog, automatic quality stops at the coarsest step with light transfer. By default surface
/// shadows may go down to half. The rock stays at its selected detail
/// unless the player allows it. The quality is fixed with `--without quality` and, so that pictures and
/// measurements stay the same, in a run of `--frames` unless it names a `--target-fps`.
///
/// @code
///   Quality quality(options);
///   terrainLayer.setDetail(quality.rock());
///   // after every frame:
///   if (quality.follow({.seconds = elapsed, .workMs = made, .shadowsCast = cast})) {
///       terrainLayer.setDetail(quality.rock());
///       look.shadowDetail = quality.shadows();
///   }
/// @endcode
#pragma once
#include "game/options.hpp"

#include "prkos/render/detail.hpp"
#include "prkos/sokrat/quality.hpp"

#include <string>

namespace seedAndSprocket {
class Quality {
public:
    explicit Quality(const Options& options, bool atmosphere = false);
    /// @brief Take in a frame. @return Whether rock(), shadows() or aetherStep() changed.
    bool follow(const prkos::sokrat::QualityFrame& frame);
    prkos::paint::Detail rock() const;
    prkos::paint::Detail shadows() const;
    int aetherStep() const;
    /// @return What is coarser than the player wants, for the frame rate in the corner; empty: nothing.
    std::string lowered() const;
#ifdef PRKOS_ATLAS
    prkos::sokrat::QualityDecision latest{};
#endif

private:
    bool governs; ///< Off: the quality the player wants, whatever it costs.
    prkos::sokrat::QualityGovernor governor;
};
} // namespace seedAndSprocket
