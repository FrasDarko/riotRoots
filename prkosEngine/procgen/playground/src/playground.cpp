#include "prkos/procgen/playground/playground.hpp"

#include "zones.hpp"

#include <array>
#include <numbers>
#include <stdexcept>

namespace prkos::playground {
namespace {
struct ZoneEntry {
    ZoneInfo info;
    void (*lay)(Course&);
};
constexpr std::array<ZoneEntry, 8> table{{
    {{Zone::Terrain, "Terrain", "Level ground, waves, slopes, steps and bare rock."}, terrain},
    {{Zone::Canyons, "Canyons", "Single gaps over pits: level, up, down and for a double jump."}, canyons},
    {{Zone::Caves, "Caves", "An uneven floor under a rock ceiling, with two terraces to jump between."},
     caves},
    {{Zone::Tunnels, "Tunnels",
      "A tunnel of three heights, up and down again, and a blind one too low for her."},
     tunnels},
    {{Zone::SingleBuilding, "Single Building", "A hall with a broken floor, ledges and a way out."},
     singleBuilding},
    {{Zone::TwoBuildings, "Two Buildings",
      "Jumps from roof to roof, a shaft for wall jumps and platforms between facades."},
     twoBuildings},
    {{Zone::Bridges, "Bridges", "A whole bridge, one with even gaps and one with growing ones."}, bridges},
    {{Zone::Platforms, "Platforms", "Series that change only the gap, only the landing or only the height."},
     platforms},
}};
static_assert([] {
    for (std::size_t k = 0; k < table.size(); ++k) {
        if (std::size_t(table[k].info.zone) != k) {
            return false;
        }
    }
    return true;
}());
} // namespace

std::span<const ZoneInfo> zones() {
    static const auto infos = [] {
        std::array<ZoneInfo, table.size()> all{};
        for (std::size_t k = 0; k < all.size(); ++k) {
            all[k] = table[k].info;
        }
        return all;
    }();
    return infos;
}

std::string_view nameOf(Zone zone) {
    return table[std::size_t(zone)].info.name;
}

std::vector<double> Ratios::samples() const {
    std::vector<double> all;
    if (!(std::isfinite(from) && std::isfinite(to) && std::isfinite(step) && from > 0 && to >= from &&
          step > 0)) {
        return all;
    }
    const double count = std::floor((to - from) / step + 1e-6) + 1;
    if (count <= double(mostSamples)) {
        for (int k = 0; k < int(count); ++k) {
            all.push_back(from + k * step);
        }
    }
    return all;
}

std::vector<double> Ratios::few(std::size_t most) const {
    const auto all = samples();
    if (all.size() <= most || most < 2) {
        return all;
    }
    std::vector<double> some;
    for (std::size_t k = 0; k < most; ++k) {
        some.push_back(all[(k * (all.size() - 1) + (most - 1) / 2) / (most - 1)]);
    }
    return some;
}

std::string problemOf(const Options& options) {
    if (options.zones.empty()) {
        return "choose at least one zone";
    }
    const Ratios& r = options.ratios;
    if (!(r.from > 0) || !(r.to <= 3)) {
        return "the range must lie over 0 % and up to 300 %";
    }
    if (!(r.to >= r.from)) {
        return "the range must not end before it starts";
    }
    if (!(r.step > 0)) {
        return "the range's step must be greater than 0";
    }
    return r.samples().empty() ? "the range has more than " + std::to_string(mostSamples) + " samples"
                               : std::string();
}

Fit fit(double lengthM, double platformM, double gapM) {
    if (!(lengthM > 0) || !(platformM > 0) || !(gapM > 0)) {
        return {};
    }
    const int n = int(std::floor((lengthM + gapM) / (platformM + gapM) + 1e-9));
    return {n, n > 0 ? lengthM - n * platformM - (n - 1) * gapM : lengthM};
}

Playground generate(const profile::MovementProfile& her, const Options& options) {
    her.validate();
    if (const std::string problem = problemOf(options); !problem.empty()) {
        throw std::invalid_argument("A playground: " + problem);
    }
    Playground made;
    made.ground.push_back({u"ground", {}});
    made.style.seed = options.seed;
    made.style.autoEntrances = false; // every way in is drawn
    made.style.swell = 0;             // a face stands where a gap is measured to it
    double x = 0;
    for (const Zone zone : options.zones) {
        Course course(made, her, options, zone, x);
        course.begin();
        table[std::size_t(zone)].lay(course);
        course.edge();
        made.areas.push_back(course.area());
        x = course.x;
    }
    // The ground line lies under every pit, and a slope leads up from it at either end.
    auto& line = made.ground.front().points;
    double lowest = 0;
    for (const WorldPoint p : line) {
        lowest = std::max(lowest, p.y);
    }
    made.groundY = std::ceil(lowest + 2);
    const double fall = made.groundY - bedM, along = fall / std::tan(30 * std::numbers::pi / 180);
    line.insert(line.begin(), {-along, made.groundY - .1});
    line.push_back({x + along, made.groundY - .1});
    return made;
}

} // namespace prkos::playground
