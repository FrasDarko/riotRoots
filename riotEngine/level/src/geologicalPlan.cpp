#include "riot/level/geologicalPlan.hpp"
#include "riot/procgen/legacyTerrain/bearings.hpp"
#include "riot/procgen/legacyTerrain/compositionShape.hpp"
#include "riot/procgen/legacyTerrain/geologicalLayout.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/level/constructionIslands.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/procgen/legacyTerrain/windErosion.hpp"
#include <cmath>
#include <numeric>

namespace riot::legacyTerrain {
namespace layout {
using organic::Id;
using organic::Path;
// Escape only authored names sharing a generated namespace. Loading a distant route named
// "rock/ledge" or "world-bedrock" must never rename an existing mesh or change its noise.
Id routeKey(const Id& id) {
    return id == u"world-bedrock" || id.starts_with(u"rock/") || id.starts_with(u"walk/") ? u"walk/" + id
                                                                                          : id;
}
Id authoredId(const Id& key) {
    return key.starts_with(u"walk/") ? key.substr(5) : key;
}
// Compare physical profiles first. Allocation order breaks ties only for coincident walks.
bool profileBefore(const Path& a, const Path& b) {
    const auto xy = [](WorldPoint p) { return std::pair{p.x, p.y}; };
    if (a.points == b.points) {
        return a.id < b.id;
    }
    return std::ranges::lexicographical_compare(a.points, b.points, {}, xy, xy);
}
// Check every vertex of both linear profiles in the overlap. A positive midpoint alone
// could choose an intersecting hillside, grounding the load through the wrong face.
void consider(Walk& walk, const Path& other, bool contextual) {
    const auto& cap = *walk.cap;
    const auto span = overlap(footprint(cap), footprint(other));
    if (span.width() < std::min(.35, footprint(cap).width() * .5)) {
        return;
    }
    const auto gap = [&](double x) { return height(other, x) - height(cap, x); };
    const auto below = [&](const Path& path) {
        for (auto p : detail::interval(path.points, span.left, span.right)) {
            if (p.x >= span.left && p.x <= span.right && gap(p.x) < -1e-8) {
                return false;
            }
        }
        return true;
    };
    const double rise = gap(span.middle());
    if (rise < .15 || !below(cap) || !below(other)) {
        return;
    }
    // Prefer the closest lower ledge with useful overlap, even when the cap overhangs its end.
    const double freedom = contextual ? walk.morphology.connectionFreedom : .5;
    if (contextual && span.width() < (.5 - freedom) * .48 * footprint(cap).width()) {
        return;
    }
    const double cost =
        rise + (.45 + .8 * (.5 - freedom)) * std::abs(span.middle() - footprint(cap).middle());
    if (cost < walk.cost || (cost == walk.cost && (contextual ? profileBefore(other, *walk.receiver)
                                                              : other.id < walk.receiver->id))) {
        walk.receiver = &other;
        walk.cost = cost;
    }
}

Span availableSeat(Span span, const Path& cap, const Path& receiver,
                   const std::vector<organic::Reservation>& spaces) {
    // Keep the larger uninterrupted bearing interval. Nearby free tips can overhang
    // protected air, but a toe cannot start inside a transit envelope.
    std::vector<Span> free{span};
    for (const auto& space : spaces) {
        auto b = space.bounds;
        auto cut = overlap(span, {b.left - .18, b.right + .18});
        if (cut.width() <= 0 || b.bottom <= height(cap, cut.middle()) ||
            b.top >= height(receiver, cut.middle())) {
            continue;
        }
        std::vector<Span> next;
        for (auto s : free) {
            if (s.left < cut.left) {
                next.push_back({s.left, std::min(s.right, cut.left)});
            }
            if (s.right > cut.right) {
                next.push_back({std::max(s.left, cut.right), s.right});
            }
        }
        free.swap(next);
    }
    if (free.empty()) {
        return {span.left, span.left};
    }
    return *std::max_element(free.begin(), free.end(), [](auto a, auto b) { return a.width() < b.width(); });
}

void planMouths(RockPart& part, const Path& cap, const Path& receiver,
                const std::vector<organic::Reservation>& spaces) {
    const Span span{part.leftRootX, part.rightRootX};
    // Sample available rock depth on a metric lattice. Prominent lobes separated by
    // shallower bedding become separate apertures. Keep at least one load-bearing web between lobes.
    const int count = std::clamp(int(std::ceil(span.width() / .45)), 16, 384);
    const auto xAt = [&](int i) { return std::lerp(span.left, span.right, double(i) / count); };
    std::vector<double> depth;
    for (int i = 0; i <= count; ++i) {
        const auto x = xAt(i);
        depth.push_back(height(receiver, x) - height(cap, x));
    }
    const double peak = *std::max_element(depth.begin(), depth.end());
    const double threshold = std::max(1.5, .61 * peak);
    for (int i = 1; i < count;) {
        if (depth[i] < threshold) {
            ++i;
            continue;
        }
        const int start = i;
        while (i < count && depth[i] >= threshold) {
            ++i;
        }
        const Span lobe{xAt(start), xAt(i - 1)};
        if (lobe.width() < 3.2) {
            continue;
        }
        const Span spring{lobe.left + .10 * lobe.width(), lobe.right - .10 * lobe.width()};
        const double x = spring.middle();
        double target = x;
        bool passage = false;
        for (const auto& space : spaces) {
            const auto b = space.bounds;
            const double center = std::midpoint(b.left, b.right);
            if (center > spring.left && center < spring.right && b.top < height(receiver, center) &&
                b.bottom > height(cap, center)) {
                target = center;
                passage = true;
                break;
            }
        }
        const double bias = std::clamp((target - x) / (.28 * spring.width()), -.5, .5);
        const double roofX = x + .28 * bias * spring.width();
        const double crown =
            height(cap, roofX) + std::max(.55, .15 * (height(receiver, roofX) - height(cap, roofX)));
        // A long chamber above a low protected passage can retain a hanging rib. A high
        // clearance request needs the full roof height and suppresses that projection.
        bool lowPassage = false;
        for (const auto& space : spaces) {
            const auto b = space.bounds;
            if (target >= b.left && target <= b.right &&
                b.top > crown + .51 * (height(receiver, target) - crown)) {
                lowPassage = true;
            }
        }
        part.mouths.push_back({spring.left, spring.right, crown, bias,
                               passage && lowPassage && spring.width() > 12 ? .38 : 0.});
    }
    // A wide saddle between two chambers can carry a low through-opening while
    // keeping independent webs at both spring lines. Narrow saddles remain solid.
    std::vector<ArchMouth> chain;
    for (const auto& mouth : part.mouths) {
        if (!chain.empty()) {
            const Span saddle{chain.back().rightX, mouth.leftX};
            const double x = saddle.middle(), h = height(receiver, x) - height(cap, x);
            if (h > 2. && saddle.width() > 2.7 * h) {
                const double half = std::min(.32 * saddle.width(), 1.20 * h);
                chain.push_back({x - half, x + half, height(cap, x) + .34 * h, .23, 0.});
            }
        }
        chain.push_back(mouth);
    }
    part.mouths = std::move(chain);
    // Perforate a thick haunch only where measured stock leaves a rim around the cell.
    // A narrow bridge deck or a short shelf receives no decorative hole.
    if (!part.mouths.empty()) {
        const auto& mouth = part.mouths.front();
        const double x = std::lerp(span.left, mouth.leftX, .65);
        const double stock = height(receiver, x) - height(cap, x);
        if (mouth.leftX - span.left > 3.5 && stock > 2.8) {
            part.cells.push_back({{x, height(cap, x) + .50 * stock},
                                  std::min(3.6, .31 * (mouth.leftX - span.left)),
                                  .29 * stock,
                                  -.16,
                                  .22});
        }
    }
}

CompositionInput propose(const LevelDocument& doc, const std::set<Id>& separate = {}) {
    CompositionInput input;
    input.seed = doc.authored.seed;
    input.reservations = doc.authored.reservations;
    // The level editor also supports travel corridors and mechanism space as functional regions.
    // Honour explicitly authored gameplay air. Decorative and rear architectural constraints
    // continue to belong to their own systems.
    for (const auto& region : doc.regions) {
        if (region.layer != "gameplay") {
            continue;
        }
        auto has = [&](std::string_view key) {
            return region.purpose == key ||
                   std::ranges::find(region.constraints, key) != region.constraints.end();
        };
        const bool sky = has("keep-open");
        if (sky || has("route") || has("mechanism") || has("keep-empty")) {
            auto bounds = region.bounds;
            if (sky) {
                bounds.top = std::min(bounds.top, -1e6);
            }
            input.reservations.push_back({region.id, bounds});
        }
    }
    input.walks = doc.authored.paths;
    std::ranges::sort(input.reservations, {}, &organic::Reservation::id);
    for (auto& space : input.reservations) {
        space.id = routeKey(space.id);
    }
    for (auto& walk : input.walks) {
        const auto it = doc.settings.find(walk.id);
        const SurfaceSettings defaults{};
        const auto& settings = it == doc.settings.end() ? defaults : it->second;
        const auto& choice = settings.effectiveMorphology(doc.morphology);
        if (choice && doc.versions.contextualGeology) {
            // Pin both lips. Within this corridor the effective physical crest can
            // arch gently on a straight span or follow a tangent through an authored bend.
            const double slack = 1. - choice->guideAdherence;
            const double width = footprint(walk).width();
            if (slack > 0. && walk.points.size() == 2 && width > 1.) {
                const auto a = walk.points.front(), b = walk.points.back();
                walk.points.insert(
                    walk.points.begin() + 1,
                    {std::midpoint(a.x, b.x), std::midpoint(a.y, b.y) - slack * std::min(.85, .11 * width)});
            }
            const double trim =
                slack * std::max(settings.roundingM, choice->roundness * std::min(6., .32 * width));
            if (trim > 0.) {
                walk.points = roundedSurface(walk.points, trim);
            }
        } else if (settings.roundingM > 0.) {
            walk.points = roundedSurface(walk.points, settings.roundingM);
        }
        walk.id = routeKey(walk.id);
    }
    std::ranges::sort(input.walks, {}, &Path::id);
    // The level selects a geological world stratum; its horizontal extent is the v3
    // metric domain, independent of loaded neighbours, camera or extent of the current edit.
    input.bedrock = {u"world-bedrock", {{-1e6, doc.bedrockY}, {1e6, doc.bedrockY}}};
    std::vector<Walk> walks;
    for (const auto& cap : input.walks) {
        auto it = doc.settings.find(authoredId(cap.id));
        const SurfaceSettings defaults{};
        const auto& settings = it == doc.settings.end() ? defaults : it->second;
        walks.push_back({&cap, &input.bedrock, std::numeric_limits<double>::infinity(),
                         settings.separateStem || separate.contains(cap.id),
                         settings.lockedSeed ? settings.lockedSeed
                                             : (settings.variant ? settings.variant : settings.seed),
                         settings.effectiveMorphology(doc.morphology).value_or(TerrainMorphology{})});
    }
    std::ranges::sort(walks, [&](const Walk& a, const Walk& b) {
        if (!doc.versions.contextualGeology) {
            return std::tie(a.cap->points.front().x, a.cap->id) <
                   std::tie(b.cap->points.front().x, b.cap->id);
        }
        return profileBefore(*a.cap, *b.cap);
    });
    // Sweep horizontal overlaps; disjoint districts never enter each other's receiver search.
    for (size_t i = 0; i < walks.size(); ++i) {
        const auto right = footprint(*walks[i].cap).right;
        for (size_t j = i + 1; j < walks.size() && footprint(*walks[j].cap).left < right; ++j) {
            consider(walks[i], *walks[j].cap, doc.versions.contextualGeology);
            consider(walks[j], *walks[i].cap, doc.versions.contextualGeology);
        }
    }
    std::map<Id, std::vector<const Walk*>> siblings;
    for (const auto& walk : walks) {
        siblings[walk.receiver->id].push_back(&walk);
    }
    if (doc.versions.contextualGeology) {
        std::set<Id> loaded;
        for (const auto& walk : walks) {
            loaded.insert(walk.receiver->id);
        }
        for (const auto& group : siblings) {
            composeSiblings(input, group.second, loaded);
        }
        return input;
    }
    for (const auto& [id, children] : siblings) {
        for (size_t i = 0; i < children.size(); ++i) {
            const auto& first = *children[i];
            const auto& receiver = *first.receiver;
            const auto& cap = *first.cap;
            auto span = footprint(cap);
            RockPart part;
            part.walks = {cap.id};
            part.receiver = id;
            part.id = u"rock/" + authoredId(cap.id);
            part.weathered = true;
            part.seed = first.seed;
            const bool substrate = id == input.bedrock.id;
            const double rise = height(receiver, span.middle()) - height(cap, span.middle());
            if (!substrate && !first.separate && i + 1 < children.size()) {
                const auto& second = *children[i + 1];
                const auto a = cap.points.back(), b = second.cap->points.front();
                const double scale = std::min(span.width(), footprint(*second.cap).width());
                const double gap = b.x - a.x, depth = std::min(.38 * rise, .85 * gap);
                const bool reservedGap = std::ranges::any_of(input.reservations, [&](const auto& space) {
                    const auto r = space.bounds;
                    return r.left < b.x && r.right > a.x && r.bottom > std::max(a.y, b.y) + .12 * depth &&
                           r.top < height(receiver, std::midpoint(a.x, b.x));
                });
                if (!reservedGap && !second.separate && gap > .15 && gap < .72 * scale &&
                    std::abs(a.y - b.y) < .30 * scale && depth > 1.0) {
                    if (second.seed) {
                        part.seed = localSeed(first.seed.value_or(input.seed) ^ *second.seed,
                                              {cap.id, second.cap->id});
                    }
                    part.walks.push_back(second.cap->id);
                    part.saddleDepthsM = {depth};
                    span.right = footprint(*second.cap).right;
                    ++i;
                }
            }
            auto seat = overlap(span, footprint(receiver));
            const double edgeDepth = std::max(height(receiver, span.left) - height(cap, span.left),
                                              height(receiver, span.right) - height(cap, span.right));
            // A route descending to its floor at both ends describes a continuous bed over a void.
            // An elevated blunt end instead retains the independent G2 flank and its free overhang.
            part.bank = part.walks.size() == 1 && (substrate ? span.width() > 1.35 * rise
                                                             : (span.width() > 11 && edgeDepth < .56 * rise &&
                                                                seat.width() > .98 * span.width()));
            if (part.bank) {
                part.leftRootX = seat.left;
                part.rightRootX = seat.right;
                if (substrate) {
                    // Bury the seat slightly inboard. The free end of a surveyed bank can then
                    // recede into the ravine wall without adding rock across the authored gap.
                    const double margin = std::min(.08 * span.width(), .18 * std::max(0., rise));
                    part.leftRootX += margin;
                    part.rightRootX -= margin;
                } else {
                    planMouths(part, cap, receiver, input.reservations);
                }
            } else {
                if (part.walks.size() == 1) {
                    seat = availableSeat(seat, cap, receiver, input.reservations);
                }
                const double width = std::min(.78 * seat.width(), .80 * span.width());
                auto local = localSeed(input.seed, {cap.id, receiver.id});
                const double shift =
                    std::clamp((seat.middle() - span.middle()) / std::max(.1, span.width() * .17), -1., 1.);
                const double center =
                    seat.middle() +
                    (seat.width() - width) * (.37 * shift + .1 * (geology::unit(local, 0, 2) - .5));
                part.leftRootX = center - width / 2;
                part.rightRootX = center + width / 2;
                const double floorY = height(receiver, center);
                if (part.walks.size() > 1) {
                    part.neckRatio = .30;
                    part.waistDepth = .59;
                    // The rounded cleft is open above this station. Erode only the lower shared trunk.
                    part.cells.push_back(
                        {{center, floorY - .27 * rise}, .15 * span.width(), .22 * rise, -.70, .16});
                } else if (!substrate && span.width() > 1.9 * rise && seat.width() < .94 * span.width() &&
                           width > 4.) {
                    // An interrupted bearing under a wide head leaves a cantilever. Preserve its free tip
                    // and let a shallow arch release the broad foot if there is enough load-bearing stock.
                    part.neckRatio = std::clamp(.58 * seat.width() / span.width(), .22, .52);
                    part.waistDepth = .46;
                    part.cells.push_back({{std::lerp(span.middle(), center, .3), floorY - .57 * rise},
                                          .14 * span.width(),
                                          .21 * rise,
                                          -.65,
                                          .18});
                    if (width > 1.6 * rise) {
                        part.mouths.push_back(
                            {center - .25 * width, center + .25 * width, floorY - .28 * rise, .23, 0.});
                    }
                }
            }
            input.parts.push_back(std::move(part));
        }
    }
    return input;
}
} // namespace layout

using namespace layout;
const organic::Ring* GeologicalPlan::walkProfile(const Id& id) const {
    if (!requested) {
        return nullptr;
    }
    const auto key = routeKey(id);
    const auto& walks = requested->walks;
    const auto it = std::ranges::lower_bound(walks, key, {}, &Path::id);
    return it != walks.end() && it->id == key ? &it->points : nullptr;
}

size_t GeologicalPlan::update(const LevelDocument& document) {
    auto proposal = propose(document);
    if (requested && *requested == proposal) {
        return 0;
    }
    auto trial = proposal;
    std::map<Id, std::string> failures;
    std::set<Id> separate;
    size_t rebuilt = 0;
    for (;;) {
        // Prepare all outward-facing evidence before replacing the mesh cache. The successful
        // publication below uses only moves, including when a failed edit leaves the region empty.
        auto visible = trial.parts;
        for (auto& part : visible) {
            for (auto& id : part.walks) {
                if (id.starts_with(u"walk/")) {
                    id = authoredId(id);
                }
            }
            part.onWorldBedrock = part.receiver == u"world-bedrock";
            if (part.receiver.starts_with(u"walk/")) {
                part.receiver = authoredId(part.receiver);
            }
        }
        std::map<Id, std::string> reasons;
        for (const auto& [id, reason] : failures) {
            reasons.emplace(authoredId(id), reason);
        }
        try {
            if (trial.parts.empty()) {
                geometry = {};
            } else {
                rebuilt = geometry.update(trial);
            }
            excavated.clear();
            cavities.clear();
            failedCuts.clear();
            requested = std::move(proposal);
            missing = std::move(reasons);
            accepted = std::move(visible);
            return rebuilt;
        } catch (const detail::RockConflict& conflict) {
            auto offender = std::ranges::find(trial.parts, conflict.owner, &RockPart::id);
            if (!offender->cells.empty()) {
                // A marginal perforation may escape a tapered haunch. The measured primary
                // morphology must still clear every protected volume when retried without it.
                if (document.versions.contextualGeology) {
                    offender->cells.pop_back();
                } else {
                    offender->cells.clear();
                }
                continue;
            }
            if (!offender->bank && !offender->mouths.empty()) {
                offender->mouths.clear();
                continue;
            }
            // A bank or arch can intersect a steep bearing even with both toes on
            // the surveyed line. Try an inset G2 flank before discarding its walk.
            if (offender->spatialVariation && offender->bank && offender->walks.size() == 1) {
                const auto route = [&](const Id& id) -> const Path& {
                    return id == trial.bedrock.id ? trial.bedrock
                                                  : *std::ranges::lower_bound(trial.walks, id, {}, &Path::id);
                };
                const auto& crest = route(offender->walks.front());
                fitRootedFlank(*offender, crest, route(offender->receiver), footprint(crest),
                               trial.reservations);
                continue;
            }
            if (offender->walks.size() > 1) {
                // If a saddle cannot clear an authored corridor, try the two independent G2 stems
                // before rejecting either walk. Each retry permanently separates a new pair.
                separate.insert(offender->walks.begin(), offender->walks.end());
                trial = propose(document, separate);
                failures.clear();
                continue;
            }
            for (const auto& walk : offender->walks) {
                failures[walk] = conflict.what();
            }
            bool removed = true;
            while (removed) {
                removed =
                    std::erase_if(trial.parts, [&](const RockPart& part) {
                        if (!failures.contains(part.walks.front()) && !failures.contains(part.receiver)) {
                            return false;
                        }
                        for (const auto& walk : part.walks) {
                            failures.try_emplace(walk, "Receiver unavailable: " + idText(part.receiver));
                        }
                        return true;
                    }) > 0;
            }
            for (const auto& walk : trial.walks) {
                if (failures.contains(walk.id)) {
                    trial.unresolvedWalks.push_back(walk);
                }
            }
            std::erase_if(trial.walks, [&](const auto& walk) { return failures.contains(walk.id); });
        }
    }
}
} // namespace riot::legacyTerrain
