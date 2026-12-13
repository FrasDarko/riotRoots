#include "riot/procgen/legacyTerrain/bearings.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/core/id.hpp"
#include <array>
#include <cmath>
namespace riot::legacyTerrain::detail {
bool BearingContext::Neighbour::operator==(const Neighbour& other) const {
    return owner == other.owner && root == other.root && left == other.left && right == other.right &&
           samples == other.samples && !trunk.owner_before(other.trunk) && !other.trunk.owner_before(trunk);
}
BearingContext bearingContext(const Profile& route, const std::vector<Profile>& profiles,
                              const std::map<organic::Id, Decision>& grounded,
                              const std::map<organic::Id, std::shared_ptr<const Mesh>>& supports, Style style,
                              std::uint32_t seed) {
    BearingContext result{style, seed, route.points, route.points.size(), {}, {}};
    result.neighbours.reserve(route.neighbours.size());
    // Eight metres of lateral reach plus the root flare, bent centreline and bracketing samples
    // fit inside this comparison halo. Distant edits to a long receiving bank do not invalidate it.
    for (auto index : route.neighbours) {
        const auto& neighbour = profiles[index];
        const auto& owner = neighbour.route->id;
        const auto samples = interval(neighbour.points, route.left - 12., route.right + 12.);
        const auto host = supports.find(owner);
        result.neighbours.push_back({owner, grounded.at(owner).root, neighbour.left, neighbour.right,
                                     samples.size(),
                                     host == supports.end() ? std::weak_ptr<const Mesh>{} : host->second});
        result.coordinates.insert(result.coordinates.end(), samples.begin(), samples.end());
    }
    for (const auto* space : route.nearReservations) {
        result.obstacles.push_back(space->bounds);
    }
    return result;
}

bool inSupport(const Mesh& mesh, WorldPoint point) {
    if (point.x < mesh.bounds.left || point.x > mesh.bounds.right || point.y < mesh.bounds.top ||
        point.y > mesh.bounds.bottom) {
        return false;
    }
    for (const auto& strip : mesh.strips) {
        if (point.y >= std::min({strip.a.y, strip.b.y, strip.c.y, strip.d.y}) &&
            point.y <= std::max({strip.a.y, strip.b.y, strip.c.y, strip.d.y}) &&
            insidePolygon(point, std::array{strip.a, strip.b, strip.c, strip.d})) {
            return true;
        }
    }
    return false;
}
namespace {
struct Candidate {
    size_t parent;
    WorldPoint head, foot;
    double score;
    bool junction;
};
} // namespace
std::optional<SeatedBearing> seatBearing(const Profile& route, const std::vector<Profile>& profiles,
                                         const std::map<organic::Id, Decision>& grounded,
                                         const std::map<organic::Id, std::shared_ptr<const Mesh>>& supports,
                                         Style style, double jitter, Variation study, const Bearing* previous,
                                         const geology::ColumnInput* cachedShape,
                                         std::shared_ptr<const Mesh> cachedMesh, std::string* rejection) {
    const double width = route.right - route.left;
    const double radius = std::min(width * .25, .84 + .65 * jitter);
    const double aim = previous ? (previous->crown.x < (route.left + route.right) * .5 ? .83 : .17)
                                : (width > 8 ? .16 + .09 * jitter : .28 + .45 * jitter);
    const double target = std::lerp(route.left, route.right, aim);
    std::vector<Candidate> candidates;
    for (size_t index : route.neighbours) {
        const auto& parent = profiles[index];
        if (grounded.at(parent.route->id).root.empty()) {
            continue;
        }
        auto propose = [&](double x, WorldPoint foot, bool junction) {
            const WorldPoint head{x, profileHeight(route.points, x) + .018};
            const double rise = foot.y - head.y, offset = std::abs(x - foot.x);
            if (rise < .18 || offset > std::min(8., .92 * rise + .5) ||
                (previous && std::abs(previous->crown.x - x) < width * .44)) {
                return;
            }
            // Prefer a nearby receiver and widely separated crowns. In branching facies, reaching an
            // existing trunk is cheaper than extending another pillar all the way to the same bed.
            double cost = .38 * rise + .65 * offset + std::abs(x - target);
            if (junction && (style == Style::Branched || style == Style::Mixed)) {
                cost -= 3.8;
            }
            candidates.push_back({index, head, foot, cost, junction});
        };
        const auto margin = std::min(.23 * (parent.right - parent.left), 1.22);
        for (double desired :
             {target, std::lerp(route.left, route.right, .24), std::lerp(route.left, route.right, .76)}) {
            const double skew = (jitter > .5 ? 1. : -1.) * (.65 + 2.35 * std::abs(jitter - .5));
            const double footX = std::clamp(desired + skew, parent.left + margin, parent.right - margin);
            const double x = std::clamp(.72 * desired + .28 * footX, route.left + radius * 1.04,
                                        route.right - radius * 1.04);
            propose(x, {footX, profileHeight(parent.points, footX) + .018}, false);
        }
        // Sample real existing quads for a lateral junction. Their centroids lie inside the host.
        // No secondary mesh duplicates the lower part of this trunk.
        const auto host = supports.find(parent.route->id);
        if (host != supports.end() && !host->second->strips.empty()) {
            const auto& strips = host->second->strips;
            for (const auto fraction : {.45, .68}) {
                const auto& s = strips[size_t(fraction * strips.size())];
                const WorldPoint foot{(s.a.x + s.b.x + s.c.x + s.d.x) * .25,
                                      (s.a.y + s.b.y + s.c.y + s.d.y) * .25};
                const double x = std::clamp(foot.x + (target - foot.x) * .58, route.left + radius * 1.04,
                                            route.right - radius * 1.04);
                propose(x, foot, true);
            }
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const auto& a, const auto& b) { return a.score < b.score; });
    const char* cause = candidates.empty() ? "No lower grounded receiver is within the lateral reach."
                                           : "The receiving rock is too narrow for a contact footprint.";
    const organic::Reservation* blocking = nullptr;
    for (const auto& c : candidates) {
        const auto& parent = profiles[c.parent];
        const auto id = parent.route->id;
        const auto upper = interval(route.points, c.head.x - radius * 1.04, c.head.x + radius * 1.04);
        double base = std::min({1.28, .46 + .16 * std::sqrt(c.foot.y - c.head.y), c.foot.x - parent.left,
                                parent.right - c.foot.x}) *
                      .92;
        organic::Ring lower;
        if (c.junction) {
            // Embed the tip in an already grounded trunk. The marked interior witness is rechecked
            // at publication. A small flared overlap makes an actual fused joint at this elevation.
            base = .25 * radius + std::min(radius * .27, .28);
            lower = {{c.foot.x - base - .1, c.foot.y - .018}, {c.foot.x + base + .1, c.foot.y - .018}};
        } else {
            const auto row = interval(parent.points, c.foot.x - base - .3, c.foot.x + base + .3);
            lower.assign(row.begin(), row.end());
        }
        const double rootRadius = base - .25 * radius;
        if (rootRadius <= .02) {
            continue;
        }
        // The buttress builder adds one quarter of the crown radius to the foot half-width.
        geology::ColumnInput shape{c.head,
                                   c.foot,
                                   radius,
                                   rootRadius,
                                   (jitter - .5) * std::min(2.4, (c.foot.y - c.head.y) * .38),
                                   false,
                                   {upper.begin(), upper.end()},
                                   std::move(lower),
                                   true,
                                   study == Variation::Refined,
                                   c.junction,
                                   study};
        auto mesh = cachedShape && *cachedShape == shape
                        ? cachedMesh
                        : std::make_shared<const Mesh>(geology::buildButtress(shape));
        Bearing contact{
            id, grounded.at(id).root, {c.head.x, c.head.y + .004}, {c.foot.x, c.foot.y - .004}, c.junction};
        if (!inSupport(*mesh, contact.crown) || !inSupport(*mesh, contact.foot) ||
            (c.junction && !inSupport(*supports.at(id), contact.foot))) {
            cause = "A trial contact falls outside the generated rock.";
            continue;
        }
        const auto box =
            std::find_if(route.nearReservations.begin(), route.nearReservations.end(),
                         [&](const auto* reservation) { return obstructs(*mesh, reservation->bounds); });
        if (box != route.nearReservations.end()) {
            blocking = *box;
            continue;
        }
        if (!protectsOtherRoutes(*mesh, route, c.junction ? route : parent, profiles)) {
            cause = "A trial buttress would obstruct another authored route.";
            continue;
        }
        return SeatedBearing{std::move(contact), std::move(shape), std::move(mesh)};
    }
    if (rejection) {
        *rejection = blocking
                         ? "No clear bearing; a trial intersects reservation " + idText(blocking->id) + "."
                         : cause;
    }
    return {};
}
} // namespace riot::legacyTerrain::detail
