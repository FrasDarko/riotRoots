#include "riot/procgen/legacyTerrain/geologicalLayout.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <algorithm>
#include <cmath>

namespace riot::legacyTerrain::layout {
namespace {
// Authored IDs remain publication keys. A coarse spatial seed keeps the interpretation of
// the same strokes independent of creation order and stable through small local edits.
std::uint32_t grainSeed(const Walk& walk, std::uint32_t world) {
    const auto p = walk.cap->points.front();
    auto seed = walk.seed.value_or(world);
    if (walk.morphology.interpretation) {
        seed = localSeed(seed, {std::int64_t(walk.morphology.interpretation)});
    }
    return localSeed(seed, {std::int64_t(std::floor(p.x / 3.)), std::int64_t(std::floor(p.y / 3.))});
}
bool crosses(const organic::Reservation& space, Span extent, const Path& cap, const Path& receiver) {
    const auto interval = overlap(extent, {space.bounds.left, space.bounds.right});
    return interval.width() > 0. && space.bounds.bottom > height(cap, interval.middle()) &&
           space.bounds.top < height(receiver, interval.middle());
}
// The cleft stays open from the two authored lips down to the fork. A separate bearing
// wins for a broad ravine, strongly staggered elevations, or explicitly reserved air.
double forkDepth(const Walk& a, const Walk& b, double rise, double grain,
                 const std::vector<organic::Reservation>& spaces) {
    const auto left = a.cap->points.back(), right = b.cap->points.front();
    const double gap = right.x - left.x;
    const double head = std::min(footprint(*a.cap).width(), footprint(*b.cap).width());
    const double depth = std::min(.49 * rise, (.88 + .32 * grain + .30 * (a.morphology.elegance - .7)) * gap);
    // A hairline seam is still a gameplay gap. Only join below it when the
    // natural fork leaves at least a standing character's depth between the lips.
    if (a.separate || b.separate || depth < 1.75 ||
        gap > (.60 + .28 * grain +
               1.05 * (std::min(a.morphology.connectionFreedom, b.morphology.connectionFreedom) - .5) +
               .60 * (std::min(a.morphology.complexity, b.morphology.complexity) - .6)) *
                  head ||
        std::abs(left.y - right.y) > .48 * head || rise < .64 * (gap + head) ||
        std::ranges::any_of(spaces, [&](const auto& s) {
            return crosses(s, {left.x, right.x}, *a.cap, *a.receiver);
        })) {
        return 0.;
    }
    return depth;
}
// A broad uninterrupted chamber can carry a surviving pier. Split its mouth only where
// the pier has depth and sits clear of reserved travel. Each bay retains a different span.
void shapeBridge(RockPart& part, const Path& cap, const Path& receiver, double grain,
                 const std::vector<organic::Reservation>& spaces) {
    planMouths(part, cap, receiver, spaces);
    for (auto& mouth : part.mouths) {
        Span span{mouth.leftX, mouth.rightX};
        if (!std::ranges::any_of(spaces, [&](const auto& s) { return crosses(s, span, cap, receiver); })) {
            // Tilt the air boundary with the bedding, retaining the crown height and
            // clearance selected by planMouths wherever a route explicitly reserves air.
            // Spring setbacks retain rock on both sides of a resistant bed.
            const double trim =
                std::max(part.mouths.size() == 1 ? -.15 : 0., .5 - part.morphology.perforation) * .22 *
                span.width();
            span.left = mouth.leftX = std::max(part.leftRootX + .10, span.left + trim);
            span.right = mouth.rightX = std::min(part.rightRootX - .10, span.right - trim);
            const double dip = (height(receiver, span.right) - height(receiver, span.left)) / span.width();
            mouth.bias =
                std::clamp((1.4 * dip + .90 * (grain - .5)) * (2. * part.morphology.asymmetry), -.48, .48);
            const double x = span.middle() + .28 * mouth.bias * span.width();
            mouth.crownY = height(cap, x) + (.16 + .21 * (.5 - part.morphology.perforation)) *
                                                (height(receiver, x) - height(cap, x));
        }
    }
    if (part.mouths.size() != 1) {
        return;
    }
    auto mouth = part.mouths.front();
    const double width = mouth.rightX - mouth.leftX;
    double x = std::lerp(mouth.leftX, mouth.rightX, .37 + .26 * grain);
    const auto stock = [&](double at) { return height(receiver, at) - height(cap, at); };
    // A local rise in the floor leaves a natural web between basins. With more
    // erosion that same web can disappear into a single broad span.
    double shallow = stock(x);
    for (const auto& line : {&cap, &receiver}) {
        for (const auto p : line->points) {
            if (p.x > mouth.leftX + .29 * width && p.x < mouth.rightX - .29 * width && stock(p.x) < shallow) {
                x = p.x;
                shallow = stock(x);
            }
        }
    }
    const double depth = shallow;
    const double web = std::max(.8, .30 * depth);
    // Splitting moves both crowns as well as introducing a web. Preserve the
    // surveyed roof over a protected passage anywhere inside the original bay.
    if (depth < 1.8 || width < (3.95 - 1.25 * grain + 3.2 * (.6 - part.morphology.complexity)) * depth ||
        width < 11. || std::ranges::any_of(spaces, [&](const auto& s) {
            return crosses(s, {mouth.leftX, mouth.rightX}, cap, receiver);
        })) {
        return;
    }
    auto bay = [&](double left, double right, double bias) {
        const double mid = std::midpoint(left, right);
        return ArchMouth{left, right, height(cap, mid) + .21 * (height(receiver, mid) - height(cap, mid)),
                         bias, 0.};
    };
    part.mouths = {bay(mouth.leftX, x - .5 * web, -.26), bay(x + .5 * web, mouth.rightX, .35)};
}
} // namespace
void fitRootedFlank(RockPart& part, const Path& crest, const Path& receiver, Span span,
                    const std::vector<organic::Reservation>& spaces) {
    part.bank = false;
    part.mouths.clear();
    part.cells.clear();
    const double grain = geology::unit(*part.seed, 0, 9);
    const auto seat = overlap(span, footprint(receiver));
    const double width = span.width();
    const double rise =
        height(receiver, footprint(crest).middle()) - height(crest, footprint(crest).middle());
    const double aspect = width / std::max(.15, rise);
    const double grade = (crest.points.back().y - crest.points.front().y) / width;
    const auto free = availableSeat(seat, crest, receiver, spaces);
    const double coverage = std::clamp(free.width() / width, 0., 1.);
    const auto& prefs = part.morphology;
    const double stock = prefs.massiveness - .5;
    const double bearing =
        std::min(free.width() * (.55 + .32 * grain + .24 * stock), (.48 + .33 * grain + .48 * stock) * width);
    // Narrow overlap or tilted bedding pulls the foot toward the attachment side.
    // Long free overhangs retain a heavy shoulder. A tall isolated stem keeps a narrow neck.
    const double offset = (free.middle() - span.middle()) / width;
    const double target = std::clamp(.5 + (.68 * (grain - .5) + 1.25 * offset + .63 * grade) *
                                              (2. * prefs.asymmetry) * (.50 + prefs.connectionFreedom),
                                     .04, .96);
    const double x = std::lerp(free.left + bearing * .5, free.right - bearing * .5, target);
    part.leftRootX = x - bearing * .5;
    part.rightRootX = x + bearing * .5;
    part.neckRatio = std::clamp(.14 + .19 * grain + .13 * std::min(1., aspect) + .16 * (1. - coverage) +
                                    .48 * stock - .18 * (prefs.elegance - .7),
                                .12, .74);
    part.waistDepth = std::clamp(.39 + .32 * grain + .12 * offset + .19 * (prefs.elegance - .7), .23, .80);
}

void composeSiblings(CompositionInput& input, std::span<const Walk* const> children,
                     const std::set<Id>& loaded) {
    for (size_t i = 0; i < children.size(); ++i) {
        const auto& first = *children[i];
        const auto& receiver = *first.receiver;
        Path crest = *first.cap;
        RockPart part;
        part.receiver = receiver.id;
        part.morphology = first.morphology;
        const auto& prefs = part.morphology;
        // The key is supplied by the planner, including escaping of reserved user names.
        part.id = u"rock/" + authoredId(crest.id);
        part.walks = {crest.id};
        part.seed = grainSeed(first, input.seed);
        part.spatialVariation = true;
        part.weathered = true;

        // A shared part inherits all contributing strokes in spatial order.
        // Incremental means preserve an identical preference exactly across a seam.
        auto includePreferences = [&](const Walk& other) {
            const double count = double(part.walks.size() + 1);
            for (const auto axis : morphologyAxes) {
                double& value = part.morphology.*axis.value;
                value += (other.morphology.*axis.value - value) / count;
            }
            if (other.morphology.interpretation != first.morphology.interpretation) {
                part.seed = localSeed(*part.seed, {std::int64_t(other.morphology.interpretation)});
            }
        };
        // Exactly coincident ends describe a continuous crest. Never snap across even a
        // small authored separation. Independent walks remain individually addressable.
        while (!first.separate && i + 1 < children.size() && !children[i + 1]->separate &&
               crest.points.back() == children[i + 1]->cap->points.front()) {
            const auto& next = *children[++i]->cap;
            includePreferences(*children[i]);
            if (children[i]->seed) {
                part.seed = localSeed(*part.seed, {std::int64_t(*children[i]->seed)});
            }
            crest.points.insert(crest.points.end(), next.points.begin() + 1, next.points.end());
            part.walks.push_back(next.id);
            part.saddleDepthsM.push_back(0.);
        }
        double grain = geology::unit(*part.seed, 0, 9);
        auto span = footprint(crest);
        const bool substrate = receiver.id == input.bedrock.id;
        const double rise = height(receiver, span.middle()) - height(crest, span.middle());
        double cleft = 0.;
        if (part.walks.size() == 1 && i + 1 < children.size()) {
            const auto& next = *children[i + 1];
            cleft = forkDepth(first, next, rise, grain, input.reservations);
            if (cleft > 0.) {
                includePreferences(next);
                grain = geology::unit(*part.seed, 0, 9);
                part.walks.push_back(next.cap->id);
                part.saddleDepthsM.push_back(cleft);
                if (next.seed) {
                    part.seed = localSeed(*part.seed, {std::int64_t(*next.seed)});
                    grain = geology::unit(*part.seed, 0, 9);
                }
                span.right = footprint(*next.cap).right;
                ++i;
            }
        }
        const auto seat = overlap(span, footprint(receiver));
        const double width = span.width();
        const double aspect = width / std::max(.15, rise);
        const double grade = (crest.points.back().y - crest.points.front().y) / width;
        const auto elevations = std::ranges::minmax_element(crest.points, {}, &WorldPoint::y);
        const double relief = (elevations.max->y - elevations.min->y) / width;
        const double bedding = (elevations.max->y - elevations.min->y) / std::max(.15, rise);
        const bool carries =
            std::ranges::any_of(part.walks, [&](const auto& id) { return loaded.contains(id); });
        const bool crossing = std::ranges::any_of(
            input.reservations, [&](const auto& s) { return crosses(s, seat, crest, receiver); });
        // A continuous walk with a broad floor underneath can roof a passage even if its
        // ends are level. Short steps and great clear drops favour an offset rooted flank.
        const bool bridge =
            !substrate && seat.width() > .91 * width && width > 6. &&
            (aspect > 2.05 + .8 * grain + 1.45 * (.5 - prefs.perforation) || (crossing && aspect > 1.25));
        // A shallow shelf close to the end of its bearing can continue the cliff face.
        // Keep deep drops, narrow contacts and protected routes open beneath the lip.
        const auto base = footprint(receiver);
        const double endDistance = std::min(span.left - base.left, base.right - span.right);
        const bool cliffShelf = !substrate && !crossing && !first.separate && endDistance < .30 * width &&
                                seat.width() > .90 * width && aspect > 1.12 + .34 * grain;
        part.bank =
            cleft == 0. && (bridge || cliffShelf ||
                            (substrate && (aspect > 1.10 + .48 * grain + .85 * (.5 - prefs.massiveness) ||
                                           (carries && aspect > .64) || (relief > .25 && aspect > .85))));
        if (part.bank) {
            // Independent setbacks sweep exposed haunches into the lower ledge.
            // Leave enough stock at each spring for the inner and outer contours.
            const double retreat =
                std::min((.19 + .12 * (prefs.roundness - .65)) * width,
                         (substrate ? .36 : .28) * (1. + .75 * (prefs.roundness - .65)) * std::max(0., rise));
            const double dip =
                std::clamp(.5 + (1.6 * grade + .47 * grain - .24) * 2. * prefs.asymmetry, .09, .91);
            part.leftRootX = seat.left + retreat * dip;
            part.rightRootX = seat.right - retreat * (1. - dip);
            if (bridge || crossing) {
                shapeBridge(part, crest, receiver, grain, input.reservations);
            }
            // Thick exposed bedding can retain a small family of aligned erosion cells.
            // The orientation follows the crest. A shallow bank is left uninterrupted.
            if (substrate && !crossing && width > 12. && rise > 3. && prefs.perforation > .10 &&
                (bedding > .28 || relief > .12 || grain > .62)) {
                // Stock sets the spacing of related cavities. A resistant bed leaves
                // one large core where more closely spaced erosion can release a second rim.
                const double spacing =
                    std::max(3., rise * (1.45 + 1.55 * grain + 1.7 * (.5 - prefs.perforation)));
                const int cells = width >= 2. * spacing ? 2 : 1;
                for (int j = 0; j < cells; ++j) {
                    const double x = std::lerp(part.leftRootX, part.rightRootX, .22 + .22 * j + .10 * grain);
                    const double top = height(crest, x), stock = height(receiver, x) - top;
                    if (stock > 3.) {
                        part.cells.push_back(
                            {{x, top + stock * (.45 + .09 * j)},
                             std::min((.17 - .055 * j) * width, .71 * stock),
                             (.20 + .08 * grain - .045 * j + .14 * (prefs.perforation - .5)) * stock,
                             std::atan(grade) - .32,
                             .22});
                    }
                }
            }
        } else {
            fitRootedFlank(part, crest, receiver, span, input.reservations);
            const double bearing = part.rightRootX - part.leftRootX;
            const double x = std::midpoint(part.leftRootX, part.rightRootX);
            if (cleft > 0. && rise > 4.5 && bearing > 3.2 && grain + prefs.perforation - .5 > .30) {
                part.cells.push_back(
                    {{x, height(receiver, x) - .25 * rise}, .16 * bearing, .17 * rise, -.52, .14});
            }
        }
        input.parts.push_back(std::move(part));
    }
}
} // namespace riot::legacyTerrain::layout
