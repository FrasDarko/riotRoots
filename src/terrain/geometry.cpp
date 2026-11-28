#include "profile.hpp"
#include "riot/terrain.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
namespace riot::terrain {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point begin) {
    return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
}
double smooth(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3. - 2. * t);
}
double unit(std::uint32_t seed, std::int64_t cell, unsigned channel) {
    // Mix an owner-local state with signed geological station and independent morphology channel.
    // All overflow is defined unsigned arithmetic, including stations to the left of world zero.
    auto value = seed + static_cast<std::uint32_t>(cell) * 0x9e3779b9u + channel * 0x85ebca6bu;
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value / 4294967296.;
}
double noise(double x, double period, std::uint32_t seed, unsigned channel) {
    const auto cell = static_cast<std::int64_t>(std::floor(x / period));
    return std::lerp(unit(seed, cell, channel), unit(seed, cell + 1, channel), smooth(x / period - cell));
}
void append(Mesh& mesh, Strip strip) {
    if (mesh.strips.empty()) {
        mesh.bounds = {strip.a.x, strip.a.x, strip.a.y, strip.a.y};
    }
    for (auto p : {strip.a, strip.b, strip.c, strip.d}) {
        mesh.bounds.left = std::min(mesh.bounds.left, p.x);
        mesh.bounds.right = std::max(mesh.bounds.right, p.x);
        mesh.bounds.top = std::min(mesh.bounds.top, p.y);
        mesh.bounds.bottom = std::max(mesh.bounds.bottom, p.y);
    }
    mesh.strips.push_back(strip);
}
struct Section {
    double x, top, ceiling, seamTop, seamBottom, floor, bottom;
    Layer hollow;
};
struct Grammar {
    double width, height, branch, recess;
};
Grammar grammar(Style style) {
    switch (style) {
    case Style::Compact:
        return {.30, .21, 0, 1};
    case Style::NaturalBridges:
        return {.95, .92, 0, 0};
    case Style::Branched:
        return {.92, .90, 1, 0};
    case Style::Cavernous:
        return {.80, .73, .13, .55};
    case Style::Mixed:
        return {.85, .82, .4, .25};
    }
    throw std::invalid_argument("Unknown terrain interpretation");
}
Section slice(std::span<const WorldPoint> profile, std::span<const organic::Bounds> spaces,
              std::span<const organic::Ring> lowerProfiles, double x, double start, double end, double crownX,
              bool elevated, Style style, std::uint32_t seed) {
    const double top = profileHeight(profile, x);
    const double edge = std::min(x - start, end - x);
    // Nearby lower ground thickens a shoulder under a hill. These probes bound the profile dependency
    // to six metres on either side, irrespective of the length of the route or the viewport size.
    const double base = std::max({top, profileHeight(profile, x - 6), profileHeight(profile, x + 6),
                                  profileHeight(profile, x - 3), profileHeight(profile, x + 3)});
    // A substantial basal bed line reads as a section through land even at a discontinuity.
    // The roof follows the authored polyline. The eroded underground edge follows slower strata.
    double depth = (base - top + 3.35 + .65 * noise(x, 7.8, seed, 1) + .30 * noise(x, 1.7, seed, 2)) *
                   (.26 + .74 * std::pow(smooth(edge / (.95 + 1.35 * noise(x, 3, seed, 3))), .62));
    if (elevated) {
        // The shelf thickens beside its actual buttress, then tapers toward the free lips. A displaced
        // second shoulder avoids a symmetric mushroom even on an exactly horizontal authored top.
        const double knuckle = 1 - smooth(std::abs(x - crownX) / (1.15 + .7 * noise(x, 3.5, seed, 26)));
        depth = (.23 + .44 * noise(x, 2.4, seed, 4) + .16 * noise(x, .75, seed, 7) + .64 * knuckle) *
                (.19 + .81 * smooth(edge / (.45 + .75 * noise(x, 2., seed, 8))));
    }
    // Open the underside continuously before a protected box. Keeping all remaining rock above
    // its ceiling avoids enclosed stray fragments. The authored line itself is checked by planning.
    for (const auto& space : spaces) {
        const double distance = std::max({0., space.left - x, x - space.right});
        if (space.bottom > top && distance < 1.0) {
            const double limit = std::max(0., space.top - top);
            depth = std::min(depth, std::lerp(limit, depth, smooth(distance)));
        }
    }
    // Where shelves overlap, reserve headroom in the foreground as a function of their actual
    // separation. Blend out beyond a lower endpoint so the underside stays continuous.
    for (const auto& lower : lowerProfiles) {
        const double distance = std::max({0., lower.front().x - x, x - lower.back().x});
        if (distance >= 1.) {
            continue;
        }
        const double gap = profileHeight(lower, x) - top;
        if (gap > 0) {
            depth = std::min(depth, std::lerp(std::max(.30 * gap, gap - 1.75), depth, smooth(distance)));
        }
    }
    const double bottom = top + depth;
    // A jittered sequence of geological abutments defines the lens endpoints. Adjacent cells join
    // through solid rock. The lens can lean between its floor and roof, and split around a rock rib.
    constexpr double period = 8.5;
    auto knot = [&](std::int64_t i) { return period * (i + .48 * (unit(seed, i, 10) - .5)); };
    auto cell = static_cast<std::int64_t>(std::floor(x / period));
    if (x < knot(cell)) {
        --cell;
    } else if (x >= knot(cell + 1)) {
        ++cell;
    }
    const double u = (x - knot(cell)) / (knot(cell + 1) - knot(cell));
    auto shape = grammar(style);
    if (style == Style::Mixed) {
        // Vary the local facies at a scale larger than individual ribs. Parameters vary continuously
        // inside a bank, while each through/recess decision belongs to one whole aperture.
        const double facies = noise(x, 6.7, seed, 31);
        shape.width = .32 + .64 * smooth(facies * 1.6);
        shape.height = .24 + .69 * smooth(facies * 1.55);
        shape.branch = smooth((facies - .40) * 4);
        shape.recess = .34;
    }
    const double skew = .29 * (unit(seed, cell, 12) - .5);
    const double v = u + skew * 4 * u * (1 - u) + .035 * std::sin(6.2831853 * u);
    const double normalized = (2 * v - 1) / std::max(.06, shape.width * (.87 + .13 * unit(seed, cell, 14)));
    const double core = std::max(0., 1 - normalized * normalized);
    const double lens = std::pow(core, .47 + .23 * unit(seed, cell, 24));
    // Erosion cuts elongated notches on the inner wall. Their metric wavelengths stay readable
    // in close view. Both contours taper back into the same rock at either end of a lens.
    const double shelf = noise(x + .48, 1.25, seed, 23) - .5;
    const double scallop = .16 * (noise(x, 2.8, seed, 22) - .5) + .075 * shelf;
    const double tilt = (u - .5) * (.19 + .18 * unit(seed, cell, 13));
    const double middle = std::clamp(.51 + tilt + .08 * (noise(x, 2.9, seed, 5) - .5), .36, .66);
    const double amplitude = elevated ? 0. : shape.height * lens * smooth(edge / .95);
    const double ceiling = top + depth * middle * (1 - amplitude * (.91 + scallop));
    const double floor = top + depth * (middle + (1 - middle) * amplitude * (.75 - .7 * scallop));
    // A slanted ligament crosses the lens. Clamp it at both walls so it fuses into its host even
    // as aperture height and the branch thickness shrink to zero at the abutments.
    const double direction = unit(seed, cell, 37) > .46 ? v : 1 - v;
    const double ribPosition =
        std::clamp((2.0 + unit(seed, cell, 39)) * (direction - .27 - .15 * unit(seed, cell, 40)) +
                       .19 * std::sin(direction * 6),
                   0., 1.);
    const double ribWidth = (.065 + .105 * unit(seed, cell, 18)) * shape.branch;
    // A recessed chamber retains one inner wall. Sub-pixel ribs would read as scratches.
    const bool divide = shape.branch > .18;
    const double ribTop = std::lerp(ceiling, floor, divide ? std::clamp(ribPosition - ribWidth, 0., 1.) : 0.);
    const double ribBottom =
        std::lerp(ceiling, floor, divide ? std::clamp(ribPosition + ribWidth, 0., 1.) : 0.);
    const auto hollow = unit(seed, cell, 21) < shape.recess ? Layer::Recess : Layer::Through;
    return {x, top, ceiling, ribTop, ribBottom, floor, bottom, hollow};
}
} // namespace
Mesh geology::buildSection(const SectionInput& section, Metrics& stats) {
    const auto begin = Clock::now();
    // Six-centimetre longitudinal stations are in world metres. Exact authored corners, protected
    // box sides and both chunk ends are inserted separately, including sub-station walking segments.
    constexpr double step = .06;
    std::vector<double> stations{section.left, section.right};
    for (auto i = static_cast<std::int64_t>(std::floor(section.left / step)) + 1; i * step < section.right;
         ++i) {
        stations.push_back(i * step);
    }
    auto insert = [&](double x) {
        if (x > section.left && x < section.right) {
            stations.push_back(x);
        }
    };
    for (auto p : section.profile) {
        insert(p.x);
    }
    for (const auto& lower : section.lowerProfiles) {
        for (auto p : lower) {
            insert(p.x);
        }
    }
    for (auto box : section.spaces) {
        insert(box.left);
        insert(box.right);
    }
    std::sort(stations.begin(), stations.end());
    stations.erase(std::unique(stations.begin(), stations.end()), stations.end());
    std::vector<Section> slices;
    slices.reserve(stations.size());
    for (double x : stations) {
        slices.push_back(slice(section.profile, section.spaces, section.lowerProfiles, x, section.start,
                               section.end, section.crownX, section.elevated, section.style, section.seed));
    }
    stats.constructionMs += elapsed(begin);
    const auto triangulation = Clock::now();
    Mesh mesh;
    mesh.strips.reserve(slices.size() * (section.elevated ? 1 : 4));
    for (size_t i = 1; i < slices.size(); ++i) {
        const auto& a = slices[i - 1];
        const auto& b = slices[i];
        auto band = [&](double aTop, double bTop, double aBottom, double bBottom, Layer layer) {
            if (aTop < aBottom || bTop < bBottom) {
                append(mesh, {{a.x, aTop}, {b.x, bTop}, {b.x, bBottom}, {a.x, aBottom}, layer});
            }
        };
        if (section.elevated) {
            band(a.top, b.top, a.bottom, b.bottom, Layer::Rock);
            continue;
        }
        band(a.top, b.top, a.ceiling, b.ceiling, Layer::Rock);
        band(a.ceiling, b.ceiling, a.seamTop, b.seamTop, a.hollow);
        band(a.seamTop, b.seamTop, a.seamBottom, b.seamBottom, Layer::Rock);
        band(a.seamBottom, b.seamBottom, a.floor, b.floor, a.hollow);
        band(a.floor, b.floor, a.bottom, b.bottom, Layer::Rock);
    }
    stats.meshMs += elapsed(triangulation);
    return mesh;
}
Mesh geology::buildButtress(const ColumnInput& input) {
    Mesh mesh;
    // Shear the ends of each curved buttress onto the actual walking profiles. Include each
    // receiver corner in its final footprint so a change of slope leaves no suspended flat lip.
    const auto& head = input.crown;
    const auto& foot = input.foot;
    const auto radius = input.radius, base = input.footRadius, lean = input.lean;
    const int steps = static_cast<int>(std::clamp(std::ceil((foot.y - head.y) / .10), 12., 512.));
    for (int limb = 0; limb < (input.fork ? 2 : 1); ++limb) {
        auto edges = [&](double t) {
            const double bend = std::sin(t * 3.14159265);
            double center = std::lerp(head.x, foot.x, smooth(t)) + lean * bend * (.58 + .62 * t) +
                            lean * .29 * std::sin(6.2831853 * t) * bend;
            double half = .25 * radius + .09 * radius * bend + .74 * radius * std::pow(1 - t, 4) +
                          base * std::pow(t, 3);
            if (limb == 1) {
                center += lean * 1.20 * (1 - smooth(t / .76));
                half *= .51 + .24 * t;
            }
            return std::pair{center - half * (1 + .17 * bend), center + half * (1 - .15 * bend)};
        };
        std::vector<double> fractions{0, 1};
        auto contactCorners = [&](const organic::Ring& profile, double t) {
            const auto [left, right] = edges(t);
            for (auto p : profile) {
                if (p.x > left && p.x < right) {
                    fractions.push_back((p.x - left) / (right - left));
                }
            }
        };
        contactCorners(input.upper, 0.);
        contactCorners(input.lower, 1.);
        std::sort(fractions.begin(), fractions.end());
        fractions.erase(std::unique(fractions.begin(), fractions.end()), fractions.end());
        std::vector<WorldPoint> previous(fractions.size()), current(fractions.size());
        for (int i = 0; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps;
            const auto [left, right] = edges(t);
            for (size_t j = 0; j < fractions.size(); ++j) {
                const double x = std::lerp(left, right, fractions[j]);
                const double crown = profileHeight(input.upper, x) + .018 - head.y;
                const double root = profileHeight(input.lower, x) + .018 - foot.y;
                current[j] = {x, std::lerp(head.y, foot.y, t) + crown * std::pow(1 - t, 4) +
                                     root * std::pow(t, 3)};
                if (i && j) {
                    append(mesh, {previous[j - 1], previous[j], current[j], current[j - 1], Layer::Support});
                }
            }
            previous.swap(current);
        }
    }
    return mesh;
}
} // namespace riot::terrain
