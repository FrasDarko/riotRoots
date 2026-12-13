#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
namespace riot::legacyTerrain {
namespace {
using namespace geology;
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point begin) {
    return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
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
Section erodedBank(double x, double top, double depth, double start, double end, Style style,
                   std::uint32_t seed, Variation variation) {
    const double bottom = top + depth, edge = std::min(x - start, end - x);
    // Choose a bounded geological bay between two abutments on this authored line. Even kilometre
    // banks use only local stations; short banks retain solid terminal shoulders.
    const double width = end - start;
    const auto bays = std::max<std::int64_t>(1, static_cast<std::int64_t>(width / 25.));
    const double bayWidth = width / bays;
    const auto bay = std::clamp<std::int64_t>(static_cast<std::int64_t>((x - start) / bayWidth), 0, bays - 1);
    auto station = [&](std::int64_t i) {
        const double jitter = i == 0 || i == bays ? 0. : .42 * (unit(seed, i, 74) - .5);
        return start + (i + jitter) * bayWidth;
    };
    const auto cell = x < station(bay) ? bay - 1 : (bay + 1 < bays && x > station(bay + 1) ? bay + 1 : bay);
    const double u = std::clamp((x - station(cell)) / (station(cell + 1) - station(cell)), 0., 1.);
    const double facies = unit(seed, cell, 75);
    const double left = .055 + .21 * unit(seed, cell, 76);
    const double right = .77 + .19 * unit(seed, cell, 77);
    const double opening = std::clamp((u - left) / (right - left), 0., 1.);
    const double leftFlare = .20 + .22 * unit(seed, cell, 85);
    const double rightFlare = .19 + .25 * unit(seed, cell, 86);
    const double shoulder = std::min(smooth(opening / leftFlare), smooth((1 - opening) / rightFlare));
    const double ledge = .48 + .04 * std::min(bayWidth, 28.) + .46 * noise(x, 3.8, seed, 78);
    // A short lateral undercut intersects the exposed cliff face. Its lip projects from one
    // bonded side; the lower toe can emerge again at depth. Neither edge adds a walking line.
    const double cut = std::min(.055 * bayWidth, 1.1 + 1.75 * noise(x, 12., seed, 83));
    if (variation >= Variation::Adaptive && edge < cut && width > 5.) {
        const double mouth = 1 - smooth(edge / cut);
        const double upper = top + std::min(depth, 1.25 + .15 * depth * (1 - mouth));
        // At a refined cliff only the lip reaches the exact endpoint. The wall behind it
        // slopes into deep rock, with a resistant bench interrupting the vertical cut.
        const double cutDepth =
            variation == Variation::Refined
                ? std::lerp(std::min(depth, 7. + 3. * facies), depth, smooth((mouth - .52) / .48))
                : depth;
        const double lower =
            upper + std::max(0., cutDepth - (upper - top)) * mouth * (.61 + .18 * noise(x, 7., seed, 84));
        return {x, top, upper, upper, upper, lower, bottom, Layer::Through};
    }
    // Short headlands have room for a buttressed lip, but do not contain a full ravine crossing.
    const double spanThreshold = variation >= Variation::Adaptive ? 13.5 + 1.2 * facies : 6.;
    const bool bridge =
        width > spanThreshold && (style == Style::NaturalBridges || (style == Style::Mixed && facies < .36));
    if (bridge) {
        // The erosion channel exits at the bottom. The same rock strip continuously thickens into
        // both abutments, with a thinner, bowed soffit over its clear middle. No basal strip survives.
        const double arch = std::pow(std::sin(3.141592653589793 * opening), .38);
        const double deck = std::min(depth, ledge + (1 - arch) * std::min(4., .18 * bayWidth));
        const double sole = top + std::lerp(depth, deck, shoulder);
        return {x, top, sole, sole, sole, sole, sole, Layer::Through};
    }
    if (style == Style::Compact || style == Style::NaturalBridges || width < 4.) {
        return {x, top, bottom, bottom, bottom, bottom, bottom, Layer::Rock};
    }
    // A cavern retains a substantial lower bed. Unequal roof/floor shelves follow different
    // metric wavelengths. A slanted internal ligament can turn back into a wall at either end.
    const double throat = std::min(smooth(opening / .15), smooth((1 - opening) / .24));
    const double notch = noise(x, 3.4, seed, 79);
    const double shelf = noise(x + 2.4, 7.2, seed, 88);
    const double ceiling =
        top + std::min(depth, ledge + .067 * std::min(depth, variation == Variation::Refined ? 24. : depth) +
                                  1.35 * notch + 1.15 * smooth((shelf - .3) * 1.9));
    // In deep land the erodible bed has its own finite thickness. Deepening bedrock must
    // not excavate an equally tall opening. A resistant bench breaks up the chamber floor.
    const double available = std::max(0., depth - (ceiling - top));
    const double erodible = variation == Variation::Refined
                                ? std::min(available, 7. + 5.5 * shelf + 1.6 * smooth((notch - .35) * 3.))
                                : available;
    const double height = erodible * (.38 + .34 * noise(x, 8.3, seed, 80)) * throat;
    const double floor = ceiling + height;
    const bool branched = style == Style::Branched || (style == Style::Mixed && facies > .62);
    const double ligament = smooth((opening - .13 - facies * .18) / .57);
    const double rib = branched ? std::min(.19, .07 + .09 * notch) : 0.;
    // An internal arch springs from the chamber floor at both shoulders. The curved rib
    // has a high, off-centre crown and independent air above and below it; its surface is visual.
    const bool arch = (style == Style::Mixed && facies >= .36 && facies <= .62) ||
                      (style == Style::Branched && facies < .52);
    if (arch) {
        const double archStation = std::clamp(opening + .16 * std::sin(3.141592653589793 * opening), 0., 1.);
        const double crown = std::pow(std::sin(3.141592653589793 * archStation), .72);
        const double center = 1 - .79 * crown;
        const double half = .065 + .115 * (1 - crown) + .035 * notch;
        return {x,
                top,
                ceiling,
                ceiling + height * std::max(0., center - half),
                ceiling + height * std::min(1., center + half),
                floor,
                bottom,
                Layer::Through};
    }
    const double seamTop = ceiling + (branched ? std::max(0., ligament - rib) : 0.) * height;
    const double seamBottom = ceiling + (branched ? std::min(1., ligament + rib) : 0.) * height;
    return {x,          top,   ceiling, seamTop,
            seamBottom, floor, bottom,  !branched && facies > .45 ? Layer::Recess : Layer::Through};
}
Section slice(std::span<const WorldPoint> profile, std::span<const organic::Bounds> spaces,
              std::span<const organic::Ring> lowerProfiles, double x, double start, double end, double crownX,
              bool elevated, Style style, std::uint32_t seed, Variation variation,
              const std::optional<std::pair<double, double>>& arch) {
    const double top = profileHeight(profile, x);
    const double edge = std::min(x - start, end - x);
    // Nearby lower ground thickens a shoulder under a hill. These probes bound the profile dependency
    // to six metres on either side, irrespective of the length of the route or the viewport size.
    const double base = elevated
                            ? top
                            : std::max({top, profileHeight(profile, x - 6), profileHeight(profile, x + 6),
                                        profileHeight(profile, x - 3), profileHeight(profile, x + 3)});
    // The advanced bank replaces the shallow erosion rule entirely. Avoid hashing and
    // evaluating the historical taper at every station just to overwrite its result.
    double depth = 0.;
    if (!elevated && variation < Variation::Deep) {
        depth = (base - top + 3.35 + .65 * noise(x, 7.8, seed, 1) + .30 * noise(x, 1.7, seed, 2)) *
                (.26 + .74 * std::pow(smooth(edge / (.95 + 1.35 * noise(x, 3, seed, 3))), .62));
    }
    if (variation >= Variation::OpenBeds) {
        depth = windThickness(x, top, base, start, end, crownX, elevated, style, seed, variation);
    } else if (elevated) {
        // The shelf thickens beside its actual buttress, then tapers toward the free lips. A displaced
        // second shoulder avoids a symmetric mushroom even on an exactly horizontal authored top.
        const double knuckle = 1 - smooth(std::abs(x - crownX) / (1.15 + .7 * noise(x, 3.5, seed, 26)));
        depth = (.23 + .44 * noise(x, 2.4, seed, 4) + .16 * noise(x, .75, seed, 7) + .64 * knuckle) *
                (.19 + .81 * smooth(edge / (.45 + .75 * noise(x, 2., seed, 8))));
    }
    const bool advanced = variation >= Variation::Deep;
    if (!elevated && variation == Variation::DoubleDepth) {
        depth *= 2;
    }
    if (!elevated && advanced && variation < Variation::OpenBeds) {
        // Broad basins and cliffs run below the playable horizon. This is a finite local depth in metres:
        // terrain on the far side of a chasm and the inspection camera do not establish a common datum.
        const double width = end - start;
        const double relief = base - top;
        const double basin = noise(x, 17., seed, 72);
        depth = 8.5 + std::min(13., width * .35) + 2.1 * relief + 3.4 * basin;
        if (variation >= Variation::Adaptive) {
            const double cliff = smooth(edge / (1.4 + 2.5 * basin));
            depth = (8.0 + std::min(14., width * .32) + 2.7 * relief + 6.8 * basin) * (.66 + .34 * cliff) +
                    .65 * noise(x, 4., seed, 73);
        }
    }
    if (variation == Variation::Refined) {
        if (elevated) {
            // Extend the haunch down one side of the bearing. Free tips keep their thin profile.
            const double reach = 1.0 + 1.6 * noise(crownX, 4., seed, 93);
            const double shoulder = smooth(1. - std::abs(x - crownX) / reach);
            depth += shoulder * (.16 + .37 * noise(x, 2.1, seed, 94));
        } else {
            // The irregular deep stratum extends beneath the local cliff, including its ends.
            // Thickness is independent of the erodible layer, the display and other land owners.
            const double bed = 14. + std::min(19., (end - start) * .38) + 5.5 * noise(x, 12., seed, 91);
            depth += bed * (.63 + .37 * smooth(edge / (2.1 + 2.8 * noise(x, 17., seed, 72))));
        }
    }
    if (arch) {
        // Two measured spring points shape the soffit. Inside the span the elliptical
        // opening rises quickly from the shoulders and eases into the thin central deck.
        // The outer shoulders feather back into the existing bed before clearance clipping.
        const auto [left, right] = *arch;
        const double span = right - left;
        const double u = std::clamp((x - left) / span, 0., 1.);
        const double tilt = u + .13 * u * (1. - u);
        const double rise = 1. - std::sqrt(std::max(0., 4. * tilt * (1. - tilt)));
        const double outside = std::max({left - x, x - right, 0.});
        depth += std::min(3.85, .22 * span) * rise * (1. - smooth(outside / 1.6)) *
                 smooth(std::min(x - start, end - x) / .9);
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
    if (variation >= Variation::Refined && elevated) {
        // A solid shelf has just one occupied interval. Its full thickness also controls
        // decorative depth; there is no interior chamber ceiling to compute or sample.
        return {x, top, bottom, bottom, bottom, bottom, bottom, Layer::Rock};
    }
    if (variation >= Variation::OpenBeds) {
        return {x, top, bottom, bottom, bottom, bottom, bottom, Layer::Rock};
    }
    if (advanced && !elevated) {
        return erodedBank(x, top, depth, start, end, style, seed, variation);
    }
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
    // Deep mass adds no vertical tessellation. Broad controlled strata need fewer horizontal stations.
    const double step = section.variation >= Variation::Deep && !section.elevated ? .14 : .06;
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
    for (const auto& upper : section.overhead) {
        for (auto p : upper) {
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
                               section.end, section.crownX, section.elevated, section.style, section.seed,
                               section.variation, section.arch));
    }
    stats.constructionMs += elapsed(begin);
    if (section.variation >= Variation::OpenBeds && !section.elevated) {
        // Remove material from the permitted exterior envelope as one bounded pass.
        // One timer per section keeps profiling off the inner station loop.
        const auto erosionStart = Clock::now();
        for (auto& bank : slices) {
            bank = windSection(bank.x, bank.top, bank.bottom - bank.top, section.start, section.end,
                               section.style, section.seed, section.variation);
        }
        stats.erosionMs += elapsed(erosionStart);
    }
    const auto triangulation = Clock::now();
    Mesh mesh;
    mesh.windCarved = section.variation >= Variation::OpenBeds;
    const bool mostlySolid = section.variation >= Variation::Deep &&
                             (section.style == Style::Compact || section.style == Style::NaturalBridges);
    mesh.strips.reserve(slices.size() * (section.elevated || mostlySolid ? 1 : 4));
    for (size_t i = 1; i < slices.size(); ++i) {
        const auto& a = slices[i - 1];
        const auto& b = slices[i];
        auto band = [&](double aTop, double bTop, double aBottom, double bBottom, Layer layer) {
            if (aTop < aBottom || bTop < bBottom) {
                append(mesh, {{a.x, aTop}, {b.x, bTop}, {b.x, bBottom}, {a.x, aBottom}, layer});
            }
        };
        if (section.elevated || (a.ceiling == a.bottom && b.ceiling == b.bottom)) {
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
    if (section.variation >= Variation::Refined) {
        const auto depthStart = Clock::now();
        mesh.surface.reserve(slices.size());
        for (const auto& s : slices) {
            // Deck thickness measures how much material lies below this very station. This keeps
            // the middle of a span narrow even when its two abutments carry broad deposits.
            const double roof = s.ceiling - s.top;
            const double edge = std::min(s.x - section.start, section.end - s.x);
            const double slope = std::abs(profileHeight(section.profile, s.x + .32) -
                                          profileHeight(section.profile, s.x - .32)) /
                                 .64;
            const double deposit = noise(s.x, 3.6, section.seed, 95);
            const double width =
                (.22 + .83 * smooth(roof / 5.5)) * (.27 + .73 * smooth(edge / 1.35)) / (1. + .65 * slope);
            double rear = width * (.20 + .56 * deposit + .12 * noise(s.x, .93, section.seed, 96));
            double front = std::min(roof * .58, width * (.12 + .39 * noise(s.x, 2.35, section.seed, 97)));
            double soilCover = 1.;
            if (mesh.windCarved) {
                // Exposed caprock barely turns over its lip. Low-slope pockets on thicker,
                // sheltered beds retain sediment. Both distances remain in real metres.
                const double pocket = smooth((deposit - .25) * 1.85);
                const double bench = smooth(roof / (section.elevated ? 1.6 : 2.8));
                const double exposure = smooth(edge / (section.elevated ? .84 : 1.50));
                const double shelter = (1. - std::min(.89, slope * .82)) * exposure;
                soilCover = smooth((.70 * pocket + .44 * bench - .42) * 1.70) * shelter;
                const double wear = noise(s.x, 1.24, section.seed, 132);
                rear = exposure * (.032 + .125 * bench + .38 * soilCover + .05 * wear);
                front = std::min(.51 * roof,
                                 exposure * (.035 + .16 * bench + .27 * soilCover * (.45 + .55 * wear)));
            }
            for (const auto& box : section.spaces) {
                if (box.bottom <= s.top) {
                    const double distance = std::max({0., box.left - s.x, s.x - box.right});
                    const double cap = std::min(rear, s.top - box.bottom);
                    // Feather outward from each protected edge. Inside the reservation its
                    // exact cap applies; a hard transition here looks like a cut in a road.
                    rear = std::lerp(cap, rear, smooth(distance));
                }
            }
            for (const auto& upper : section.overhead) {
                const double distance = std::max({0., upper.front().x - s.x, s.x - upper.back().x});
                const double clearance = s.top - profileHeight(upper, s.x);
                if (distance < 1. && clearance >= 0.) {
                    const double cap = std::min(rear, std::max(0., clearance - .05));
                    rear = std::lerp(cap, rear, smooth(distance));
                }
            }
            mesh.surface.push_back({{s.x, s.top}, rear, front, soilCover});
            mesh.bounds.top = std::min(mesh.bounds.top, s.top - rear);
        }
        stats.depthMs += elapsed(depthStart);
    }
    return mesh;
}
Mesh geology::buildButtress(const ColumnInput& input) {
    Mesh mesh;
    mesh.windCarved = input.study >= Variation::OpenBeds;
    // Shear the ends of each curved buttress onto the actual walking profiles. Include each
    // receiver corner in its final footprint so a change of slope leaves no suspended flat lip.
    const auto& head = input.crown;
    const auto& foot = input.foot;
    const auto radius = input.radius, base = input.footRadius, lean = input.lean;
    const int steps = static_cast<int>(std::clamp(std::ceil((foot.y - head.y) / .10), 12., 512.));
    for (int limb = 0; limb < (input.fork ? 2 : 1); ++limb) {
        auto edges = [&](double t) {
            if (input.study >= Variation::OpenBeds) {
                return windStem(input, t);
            }
            const double bend = std::sin(t * 3.14159265);
            double center = std::lerp(head.x, foot.x, smooth(t)) + lean * bend * (.58 + .62 * t) +
                            lean * .29 * std::sin(6.2831853 * t) * bend;
            double half = .25 * radius + .09 * radius * bend + .74 * radius * std::pow(1 - t, 4) +
                          base * std::pow(t, 3);
            if (input.adaptive) {
                // Compress the neck toward the higher contact and open a broad fan at the receiver.
                center += .44 * radius * bend * (1 - 2 * t);
                half += radius * bend * (.16 + .39 * t);
            }
            if (input.refined) {
                // Shift the shaft progressively into the terminal tangent. At a shared joint the
                // last cross section narrows inside the receiving trunk, removing a projecting toe.
                center += (foot.x - head.x) * .10 * bend * (1. - 2. * t);
                half *= 1. + .18 * bend * std::cos(t * 4.2);
                if (input.junction) {
                    half *= 1. - .87 * smooth((t - .68) / .32);
                }
            }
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
} // namespace riot::legacyTerrain
