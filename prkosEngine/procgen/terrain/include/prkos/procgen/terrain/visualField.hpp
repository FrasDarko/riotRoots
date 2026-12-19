/// @file
/// @brief The fields the OchreV1 look is made of: the bedding of the rock and its compactness.
/// @details Both are functions of a position, computed from the description's own data and from the noise of
/// visual.hpp, never stored: the generator asks them where it decides (which candidate openings of the body
/// stay), the painter where it colours, and both get the same number for the same rock.
///
/// BEDDING. The rock lies in layers that run parallel to the walkable surface above it. Every surface (a
/// curve of `Source::curves`) has a DATUM, the curve smoothed over a few metres; a point of the rock belongs
/// to the surface whose datum is nearest above it, and has the coordinates q = (s, t): `s` metres along the
/// datum and `t` metres below it. The layers are bands of `t` of 2 to 6 m (primary layers) whose boundaries
/// wander along `s` over 10 to 30 m without ever crossing; every layer has a hardness, and the change from
/// one hardness to the next is smoothed over 0.15 to 0.4 m. The thickness and the hardness of layer k of a
/// surface come from the surface's persistent identity, so they stay with the curve when others are edited.
///
/// COMPACTNESS. C in 0..1 says how solid the rock is at a point of the level: 1 is compact material that
/// keeps its surface, 0 is eaten away. It is a smooth zone noise of the level's world pushed up and down by
/// the hardness of the layer (hard rock stays compact, soft rock opens).
///
/// @code
///   using namespace prkos::terrain;
///   const visual::Bedding bedding(description.source.curves, description.visual.surfaceIds,
///                                 visual::noiseSeed(description.source.seed));
///   const visual::WorldFrame frame{description.visual.originM[0], description.visual.originM[1]};
///   const visual::BedSample bed = bedding.at(xUnits, yUnits);                   // where in the layers
///   const double xm = frame.xM(xUnits), ym = frame.yM(yUnits);
///   const double C = visual::compactnessAt(params, seed, xm, ym, bed.bedHardness).C;
///   const double H = visual::hardAt(seed, bed.bedHardness, xm, ym);            // the painter's `H`
/// @endcode
#pragma once
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace prkos::terrain::visual {
/// @brief Where a point lies in the bedding of the rock.
struct BedSample {
    int surface = -1; ///< Index of the curve whose rock it is (in `Source::curves`); -1: there is no surface.
    double s = 0;     ///< Metres along the datum of that surface.
    double t = 0;     ///< Metres below the datum, at least 0.
    double slopeDeg = 0;       ///< Direction of the layers: 0 horizontal, y down, so rising to the right < 0.
    std::uint32_t seed = 0;    ///< The surface's own noise seed, for noise tied to its layers (q = (s, t)).
    int layer = 0;             ///< Index of the primary layer, counted from the datum.
    double layerTop = 0;       ///< Where the layer begins below the datum at this `s`, metres.
    double layerThickness = 0; ///< How thick it is at this `s`, metres.
    double bedHardness = 0.5;  ///< Hardness of the layer, 0..1, smoothed across its boundaries.
    double boundaryDistance = 1e9; ///< Metres, along `t`, to the nearest boundary between primary layers.
};

/// @brief The layers of every surface of a terrain.
/// @details Immutable once built, cheap to ask (a binary search), safe to share between threads.
class Bedding {
public:
    Bedding() = default;
    /// @param curves `Source::curves`: the walkable surfaces in generator units, left to right.
    /// @param surfaceIds The persistent identity of each curve (`VisualInfo::surfaceIds`); a missing or zero
    /// identity is replaced by the curve's ordinal plus one, so a terrain built without identities still has
    /// layers, only ones that follow the order of its curves.
    /// @param seed The level's noise seed (visual::noiseSeed).
    Bedding(std::span<const std::vector<Point>> curves, std::span<const std::uint64_t> surfaceIds,
            std::uint32_t seed);

    /// @return Where in the layers the point (x, y), in generator units, lies; `surface` is -1 when the
    /// terrain has no surface.
    BedSample at(double x, double y) const;

    /// @return Whether there is no surface at all (flat ground).
    bool empty() const {
        return surfaces_.empty();
    }
    /// @return A hash of everything at() depends on: equal for equal layers.
    std::uint64_t key() const;

private:
    struct Surface {
        double x0 = 0, step = 0;        ///< Units: the first sample of the datum and the spacing.
        std::vector<double> y;          ///< The smoothed datum, units.
        std::vector<double> s;          ///< Metres along it, at every sample.
        std::uint32_t seed = 0;         ///< Noise seed of this surface.
        std::vector<double> top;        ///< Where layer k begins below the datum, metres; top[0] = 0.
        std::vector<double> hard, band; ///< Hardness of layer k; half width of the change at its top.
    };
    std::vector<Surface> surfaces_;
};

/// @brief The compactness of the rock at a point and the numbers it was made of.
struct Compactness {
    double zone = 0; ///< The zone noise, 0..1.
    double hard = 0; ///< The hardness `H` of the point, 0..1 (see hardAt).
    double C = 0;    ///< The compactness, 0..1.
};

/// @return The hardness `H` of the rock at the level position (xm, ym) metres: the layer's hardness with a
/// fine variation, `clamp01(0.65 * bedHardness + 0.35 * N(p / 6, 13))`.
double hardAt(std::uint32_t seed, double bedHardness, double xm, double ym);

/// @return The compactness at the level position (xm, ym) metres.
/// @param bedHardness BedSample::bedHardness, or 0.5 where the point has no layers (outside the rock).
Compactness compactnessAt(const VisualParamsV2& params, std::uint32_t seed, double xm, double ym,
                          double bedHardness);

/// @brief The four kinds of rock by compactness, which a map of compactness shows.
enum class Zone : std::uint8_t { AlmostWhole, Weak, Medium, Eroded };

/// @return The zone of a compactness. The limits are those at which the default parameters make the zones
/// 35, 30, 25 and 10 per cent of the rock.
Zone zoneOf(double compactness);
} // namespace prkos::terrain::visual
