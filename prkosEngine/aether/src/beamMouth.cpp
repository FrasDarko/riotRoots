#include "prkos/aether/beamMouth.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::aether {
namespace {
double smooth(double from, double to, double x) {
    const double t = std::clamp((x - from) / (to - from), 0., 1.);
    return t * t * (3 - 2 * t);
}
} // namespace

Housing housingOf(const LightSource& source, double cellM) {
    const double core = std::max(source.radius, .75 * cellM);
    const double inner = core + .5 * cellM;
    return {.coreM = core,
            .innerM = inner,
            .outerM = std::max(source.housingM, inner + 2 * cellM),
            .slitM = core + .5 * cellM};
}

std::vector<BeamMouth> beamMouths(std::span<const LightSource> sources, const GridMap& grid,
                                  double lossPerM) {
    std::vector<BeamMouth> mouths;
    const double cell = grid.cellWidth();
    for (const LightSource& source : sources) {
        if (!source.directional) {
            continue;
        }
        const Housing housing = housingOf(source, cell);
        const double half = std::clamp(source.apertureRad / 2, 0., std::numbers::pi);
        const WorldPoint way{std::cos(source.directionRad), std::sin(source.directionRad)};
        // Where the last of the core disappears behind the opening's edge; the grid's steps add half a cell.
        const double open = std::max(housing.slitM, housing.outerM * std::tan(std::min(half, 1.4)));
        const double edge = std::atan((housing.coreM + open + .5 * cell) / housing.outerM);
        const double back = housing.outerM + 1.5 * cell;
        mouths.push_back(
            {.position = source.position,
             .direction = way,
             .behind = {source.position.x - back * way.x, source.position.y - back * way.y},
             .fromM = housing.outerM + .5 * cell,
             .toM = housing.outerM + 2.5 * cell,
             .halfRad = half,
             .softRad = .1 * half + 1e-3,
             .farSoftRad = std::max(edge - half, .1 * half) + 1e-3,
             .lensM = std::max(source.radius, 1e-3),
             .lossPerM = std::max(lossPerM, 0.),
             .power = source.colour * float(std::max(source.intensity, 0.) / (2 * std::numbers::pi))});
    }
    return mouths;
}

Rgb lightAtMouths(std::span<const BeamMouth> mouths, WorldPoint p, Rgb received,
                  const std::function<Rgb(WorldPoint)>& at) {
    for (const BeamMouth& mouth : mouths) {
        const double x = p.x - mouth.position.x, y = p.y - mouth.position.y, d = std::hypot(x, y);
        if (d >= mouth.toM) {
            continue;
        }
        const auto& way = mouth.direction;
        const double off = std::atan2(std::abs(way.x * y - way.y * x), way.x * x + way.y * y);
        const double soft = std::lerp(mouth.softRad, mouth.farSoftRad, d / mouth.toM);
        const double beam = 1 - smooth(mouth.halfRad - soft, mouth.halfRad + soft, off);
        const Rgb own = mouth.power * float(beam * std::exp(-mouth.lossPerM * d) / std::max(d, mouth.lensM));
        const float grid = float(smooth(mouth.fromM, mouth.toM, d));
        received = received * grid + (own + at(mouth.behind)) * (1 - grid);
    }
    return received;
}
} // namespace prkos::aether
