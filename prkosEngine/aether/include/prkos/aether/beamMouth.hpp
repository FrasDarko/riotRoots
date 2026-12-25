/// @file
/// @brief The light of a lamp that shines one way (LightSource::directional), close to the lamp.
/// @details On the transfer's grid such a lamp stands in a housing: a ring of closed cells with an opening.
/// The grid is far coarser than the lamp, so within the housing its cells show as blocks of trapped light.
/// The film therefore takes the light there from the lamp itself, per pixel, and passes over to the grid's
/// just outside; what other lights send there it takes from behind the housing. Nothing can cast a shadow
/// within: the housing keeps its inside clear. `fogFilm.frag` is the GPU form of lightAtMouths().
///
/// @code
///   const auto mouths = beamMouths(products.sources, transfer.map, sigmaPlane * density);
///   const Rgb light = lightAtMouths(mouths, p, received(p), received);
/// @endcode
#pragma once
#include "prkos/aether/frame.hpp"
#include "prkos/aether/plane.hpp"

#include <functional>
#include <span>
#include <vector>

namespace prkos::aether {
/// @brief The housing of a directional source on a grid of cells `cellM` across, radii in metres: a core that
/// shines, half a cell of open space, and a wall of at least two cells, which no grid can draw thinner. The
/// core is wider than the near end of a narrow opening, which would hold back half its light: the opening is
/// therefore never narrower than `slitM` to either side of the beam's middle.
struct Housing {
    double coreM{}, innerM{}, outerM{}, slitM{};
};
Housing housingOf(const LightSource& source, double cellM);

/// @brief Where a beam leaves its lamp.
struct BeamMouth {
    WorldPoint position{};
    WorldPoint direction{};      ///< Where it shines, of length one.
    WorldPoint behind{};         ///< The nearest place that the lamp's own light does not reach.
    double fromM{}, toM{};       ///< Between these distances the grid's light takes over.
    double halfRad{}, softRad{}; ///< Half its opening, and how far its edge fades to either side of that.
    double farSoftRad{};         ///< The latter at `toM`: as softly as the housing's opening lets it through.
    double lensM{};              ///< Closer than this the light grows no stronger.
    double lossPerM{};           ///< Extinction of the fog it shines through.
    Rgb power{};                 ///< What it sends to a place a metre in front of it, in clear air.
};
/// @param lossPerM Extinction of the fog, per metre along the plane.
/// @return The mouths of the directional ones among `sources`, in their order.
std::vector<BeamMouth> beamMouths(std::span<const LightSource> sources, const GridMap& grid, double lossPerM);
/// @param received The light at `p` as the grid has it. @param at The same for any other place.
/// @return The light at `p`, with that of each lamp whose housing it lies in.
Rgb lightAtMouths(std::span<const BeamMouth> mouths, WorldPoint p, Rgb received,
                  const std::function<Rgb(WorldPoint)>& at);
} // namespace prkos::aether
