#include "riot/procgen/legacyTerrain/windErosion.hpp"

namespace riot::legacyTerrain::geology {
namespace {
// Barycentric position between two irregular, ordered resistance knots. At a knot
// the incision closes, so adjacent bays may choose different internal structures.
struct Bay {
    double position, length, inclination, resistance;
    std::int64_t index;
};
Bay bayAt(double x, double start, double end, double length, std::uint32_t seed) {
    const auto count = std::max<std::int64_t>(1, std::llround((end - start) / length));
    const double spacing = (end - start) / count;
    auto knot = [&](std::int64_t i) {
        return start + spacing * (i + (i == 0 || i == count ? 0. : .60 * (unit(seed, i, 113) - .5)));
    };
    auto i = std::clamp<std::int64_t>(static_cast<std::int64_t>((x - start) / spacing), 0, count - 1);
    if (x < knot(i) && i > 0) {
        --i;
    } else if (i + 1 < count && x > knot(i + 1)) {
        ++i;
    }
    const double left = knot(i), width = knot(i + 1) - left;
    return {std::clamp((x - left) / width, 0., 1.), width, unit(seed, i, 114) * 2. - 1., unit(seed, i, 115),
            i};
}
} // namespace

double windThickness(double x, double top, double base, double start, double end, double crown, bool elevated,
                     Style style, std::uint32_t seed, Variation study) {
    const double edge = std::max(0., std::min(x - start, end - x));
    const double resistance = noise(x, 6.3, seed, 103);
    if (elevated) {
        // The resistant shelf has an offset shoulder and a long lee-side tail. Free tips
        // lose their surface lamina first. Keep the small measured overlap at the crown.
        const double sweep = unit(seed, 0, 105) > .5 ? 1. : -1.;
        const double offset = (x - crown) * sweep;
        const double reach = offset < 0. ? .65 + .65 * resistance : 1.05 + 2.05 * resistance;
        const double shoulder = smooth(1. - std::abs(offset) / reach);
        return .055 + smooth(edge / (.46 + .76 * resistance)) *
                          (.13 + .30 * resistance + .18 * noise(x, 1.58, seed, 109) +
                           shoulder * (.37 + .58 * resistance));
    }
    // Independent long and medium beds can yield a low spur, a substantial bluff or an exposed
    // cliff. Relief at a hilltop contributes depth locally and endpoints weather into low beaks.
    const double width = std::min(1., (end - start) / 22.);
    const double bluff = noise(x, 18., seed, 107);
    const double scale = study == Variation::OpenBeds ? .68 : (style == Style::Compact ? 1.24 : 1.);
    const double shoulder = smooth(edge / (1.4 + 3.4 * resistance));
    const double worn = std::sqrt(smooth(edge / (.42 + 1.2 * bluff)));
    return .065 + scale * worn *
                      (1.42 + 1.05 * resistance +
                       shoulder * (1.0 + 2.65 * width * bluff + 1.85 * resistance + 1.4 * (base - top) +
                                   1.4 * noise(x + .8, 3.6, seed, 108)));
}

Section windSection(double x, double top, double depth, double start, double end, Style style,
                    std::uint32_t seed, Variation study) {
    const double bottom = top + depth;
    const bool openBed = study == Variation::OpenBeds;
    const auto bay = bayAt(x, start, end,
                           openBed                           ? 8.2
                           : study == Variation::RockNetwork ? 15.3
                                                             : 12.8,
                           seed);
    const bool quiet = style == Style::Compact && bay.resistance > .40;
    if (quiet || depth < .18) {
        return {x, top, bottom, bottom, bottom, bottom, bottom, Layer::Rock};
    }
    // Exposed sides etch at different rates. A tilted bed displaces the upwind and downwind
    // noses by different amounts. Keep the boundary position independent of the render tessellation.
    const double u = bay.position;
    const double warped = u + bay.inclination * .17 * (4. * u * (1. - u));
    const double left = .025 + .10 * bay.resistance;
    const double right = .98 - .07 * unit(seed, bay.index, 117);
    const double v = std::clamp((warped - left) / (right - left), 0., 1.);
    const double opening = std::sqrt(std::max(0., 4. * v * (1. - v)));
    const double resistance = noise(x, 2.85, seed, 119);
    double flank = openBed ? opening
                           : std::min(smooth(v / (.12 + .25 * bay.resistance)),
                                      smooth((1. - v) / (.16 + .29 * (1. - bay.resistance))));
    if (study == Variation::WindCarved) {
        // A pocket at an exterior cliff loses its overlying face before a paper-thin
        // spur can turn back into the slope. Preserve some resistant side wall at the rim.
        flank *= smooth(std::min(x - start, end - x) / (1.20 + 1.60 * resistance));
    }
    const double tilt = (v - .5) * bay.inclination;
    const double axis = std::clamp(.54 + .32 * tilt + .14 * (resistance - .5), .30, .76);
    const double core = style == Style::Compact ? .55 : .94;
    // Intersect the removed pocket with the bed. The roof thins above the throat, while
    // the floor can run down through the outer envelope and emerge again farther along.
    double roof = depth * axis * (1. - core * flank * (.83 + .13 * resistance));
    double floor = depth * (axis + (1. - axis) * flank * (.68 + .28 * bay.resistance));
    if (style == Style::NaturalBridges || (study != Variation::OpenBeds && bay.resistance < .30)) {
        floor = std::min(depth, floor + depth * flank * (.20 + .25 * resistance));
    }
    if (study == Variation::RockNetwork) {
        // Construct two tapering rails between resistant nodes. Their broad feet meet at a node;
        // an oblique web crosses the clear space between the independently sized rails below.
        const double foot = std::clamp(std::abs(2. * u - 1.), 0., 1.);
        const double node = std::pow(foot, 3.6);
        roof = depth * (.08 + .13 * resistance + .41 * node);
        floor = std::max(roof, depth * (.89 - .40 * node + .08 * tilt));
        if (style == Style::NaturalBridges) {
            floor = std::min(depth, floor + depth * flank * .24);
        }
        // Fuse the independent rails on each physically grounded node.
        floor = std::lerp(roof, floor, std::min(smooth(u / .10), smooth((1. - u) / .17)));
    }
    const bool network = study == Variation::RockNetwork || study == Variation::WindCarved;
    const bool rib =
        network &&
        (style == Style::Branched ||
         (style != Style::Compact && bay.resistance > (study == Variation::RockNetwork ? .23 : .46)));
    double ribTop = roof, ribBottom = roof;
    if (rib) {
        // A remnant follows a bedding plane from chamber floor into the roof. Saturation
        // at both ends seats the same continuous rib against the host. Width depends on
        // erosion exposure, leaving an asymmetric second opening beside the main passage.
        const double progress = bay.inclination > 0. ? u : 1. - u;
        const double path = (progress - .18 - .16 * bay.resistance) * 2.45 + .18 * std::sin(progress * 5.4) +
                            .12 * (resistance - .5);
        const double half = .033 + .072 * (1. - flank) + .022 * resistance;
        ribTop = std::lerp(roof, floor, std::clamp(path - half, 0., 1.));
        ribBottom = std::lerp(roof, floor, std::clamp(path + half, 0., 1.));
    }
    const bool backed = style == Style::Compact || (style == Style::Cavernous && bay.resistance > .38) ||
                        (style == Style::Mixed && bay.resistance > .81);
    return {x,
            top,
            top + roof,
            top + ribTop,
            top + ribBottom,
            top + floor,
            bottom,
            backed ? Layer::Recess : Layer::Through};
}

std::pair<double, double> windStem(const ColumnInput& input, double t) {
    const double rise = input.foot.y - input.crown.y;
    const double bend = 4. * t * (1. - t);
    const double bias = std::tanh(input.lean * 1.7);
    const double stride = input.foot.x - input.crown.x;
    const double sweep = input.study == Variation::RockNetwork ? .31 : .22;
    // The crown extends out along the overhang, then turns into a dipping stratum. The
    // tip is embedded at the exact selected witness even when it joins a neighbouring stem.
    const double center =
        std::lerp(input.crown.x, input.foot.x, t) +
        bend * ((.72 - t) * stride * .57 + bias * std::min(rise * sweep, 1.42) * (.40 + .88 * t));
    const double neck = .068 + (.11 + .05 * bias) * input.radius;
    const double crown = input.radius * (input.study == Variation::OpenBeds ? .70 : .96);
    const double foot =
        input.junction ? std::max(.04, neck * .41) : (input.footRadius + .25 * input.radius) * .81;
    const double half = neck + (crown - neck) * std::pow(1. - t, 5.) + (foot - neck) * std::pow(t, 4.);
    const double hollow = bias * bend * (.54 - t);
    return {center - half * (1. + hollow), center + half * (1. - hollow)};
}
} // namespace riot::legacyTerrain::geology
