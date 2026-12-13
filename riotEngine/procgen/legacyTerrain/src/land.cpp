#include "riot/procgen/legacyTerrain/bearings.hpp"
#include "riot/procgen/legacyTerrain/profile.hpp"
#include "riot/core/id.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/procgen/legacyTerrain/terrain.hpp"
#include "terrainJson.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numeric>
#include <set>
namespace riot::legacyTerrain {
namespace detail {
using Clock = std::chrono::steady_clock;
using organic::Bounds;
using organic::Id;
double elapsed(Clock::time_point from) {
    return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
}
void require(bool valid, const char* reason) {
    if (!valid) {
        throw std::invalid_argument(reason);
    }
}
std::span<const WorldPoint> interval(const std::vector<WorldPoint>& points, double left, double right) {
    // Include one bracketing vertex on each side. Long profiles pay a binary search instead
    // of scanning all earlier segments for every section or candidate contact.
    auto first =
        std::lower_bound(points.begin(), points.end(), left, [](auto p, double x) { return p.x < x; });
    auto last =
        std::upper_bound(points.begin(), points.end(), right, [](double x, auto p) { return x < p.x; });
    if (first != points.begin()) {
        --first;
    }
    if (last != points.end()) {
        ++last;
    }
    return {first, last};
}
double at(const Profile& route, double x) {
    return profileHeight(route.points, x);
}
std::pair<double, double> heights(const Profile& route, double left, double right) {
    double low = at(route, left), high = at(route, right);
    if (low > high) {
        std::swap(low, high);
    }
    for (auto p : interval(route.points, left, right)) {
        if (p.x > left && p.x < right) {
            low = std::min(low, p.y);
            high = std::max(high, p.y);
        }
    }
    return {low, high};
}
bool overlaps(const Bounds& a, const Bounds& b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}
bool obstructs(const Mesh& column, const Bounds& box) {
    if (!overlaps(column.bounds, box)) {
        return false;
    }
    for (const auto& strip : column.strips) {
        // Sloped contacts tilt the cross rows. A conservative per-quad box also covers both
        // rendered triangles and may reject a near miss before the next candidate is tried.
        const auto& [a, b, c, d, layer] = strip;
        const Bounds bounds{std::min({a.x, b.x, c.x, d.x}), std::max({a.x, b.x, c.x, d.x}),
                            std::min({a.y, b.y, c.y, d.y}), std::max({a.y, b.y, c.y, d.y})};
        if (overlaps(bounds, box)) {
            return true;
        }
    }
    return false;
}
bool protectsOtherRoutes(const Mesh& mesh, const Profile& self, const Profile& parent,
                         const std::vector<Profile>& profiles) {
    for (auto i : self.neighbours) {
        const auto& other = profiles[i];
        if (&other == &parent) {
            continue;
        }
        const double left = std::max(mesh.bounds.left, other.left),
                     right = std::min(mesh.bounds.right, other.right);
        if (left >= right) {
            continue;
        }
        const auto [top, bottom] = heights(other, left, right);
        if (obstructs(mesh, {left, right, top - 1.75, bottom + .04})) {
            return false;
        }
    }
    return true;
}
bool hasLower(const Profile& route, const Profile& other) {
    const double x = std::midpoint(std::max(route.left, other.left), std::min(route.right, other.right));
    return other.left < route.right && route.left < other.right && at(other, x) > at(route, x);
}
} // namespace detail
using namespace detail;
std::string_view name(Variation variation) {
    constexpr std::array labels{"A / N7A",           "B / Double depth", "C / Deep land",
                                "D / Adaptive",      "E / Refined",      "Open beds",
                                "Subtractive scour", "Rock network",     "Wind-carved"};
    return labels.at(static_cast<size_t>(variation));
}
std::string_view name(Style style) {
    constexpr std::array names{"Compact", "Natural Bridges", "Branched", "Cavernous", "Mixed"};
    return names.at(static_cast<size_t>(style));
}
Document Document::load(const std::filesystem::path& file) {
    return terrainDocument(readTerrainJson(file));
}
nlohmann::json detail::readTerrainJson(const std::filesystem::path& file) {
    std::ifstream stream(file);
    if (!stream) {
        throw std::runtime_error("Cannot open terrain document: " + file.string());
    }
    return nlohmann::json::parse(stream);
}
Document detail::terrainDocument(const nlohmann::json& json) {
    using Json = nlohmann::json;
    require(json.at("terrainVersion") == 1, "Unsupported terrain inspection version");
    require(json.at("routes").is_array() &&
                (!json.contains("reservations") || json.at("reservations").is_array()),
            "Terrain routes and reservations must be arrays");
    Document result;
    for (const auto& item : json.at("routes")) {
        const auto role = item.value("role", std::string("auto"));
        require(role == "auto" || role == "ground" || role == "elevated", "Unknown terrain role");
        Route route{idFromText(item.at("id")),
                    role == "ground"     ? Role::Ground
                    : role == "elevated" ? Role::Elevated
                                         : Role::Auto,
                    {}};
        for (const auto& p : item.at("points")) {
            require(p.is_array() && p.size() == 2, "Expected metric XY pair");
            route.points.push_back({p.at(0), p.at(1)});
        }
        result.routes.push_back(std::move(route));
    }
    for (const auto& item : json.value("reservations", Json::array())) {
        const auto& b = item.at("bounds");
        require(b.is_array() && b.size() == 4, "Expected left, top, right, bottom");
        result.reservations.push_back({idFromText(item.at("id")), {b.at(0), b.at(2), b.at(1), b.at(3)}});
    }
    return result;
}

Metrics Land::update(const Document& document, Style style, std::uint32_t seed, Variation variation) {
    Metrics stats;
    auto stage = Clock::now();
    std::set<Id> ids;
    std::map<Id, Decision> nextEvidence;
    std::vector<Profile> profiles;
    auto identify = [&](const Id& id) {
        require(!id.empty() && ids.insert(id).second, "Missing or duplicate terrain owner ID");
    };
    for (const auto& space : document.reservations) {
        identify(space.id);
        const auto b = space.bounds;
        require(isResolvableCoordinate(b.left) && isResolvableCoordinate(b.right) &&
                    isResolvableCoordinate(b.top) && isResolvableCoordinate(b.bottom) && b.left < b.right &&
                    b.top < b.bottom,
                "Invalid metric reservation");
    }
    for (const auto& route : document.routes) {
        identify(route.id);
        auto& decision = nextEvidence[route.id];
        bool increasing = true, decreasing = true;
        for (size_t i = 0; i < route.points.size(); ++i) {
            const auto p = route.points[i];
            require(isResolvableCoordinate(p.x) && isResolvableCoordinate(p.y),
                    "Unresolvable terrain coordinate");
            if (i) {
                increasing &= p.x > route.points[i - 1].x;
                decreasing &= p.x < route.points[i - 1].x;
            }
        }
        if (route.points.size() < 2 || (!increasing && !decreasing)) {
            decision.reason = "An open single-valued walking profile is required; vertical or returning "
                              "lines retain their authored coordinates.";
            continue;
        }
        Profile profile{&route, route.points, 0, 0, 0, {}, {}};
        if (decreasing) {
            std::reverse(profile.points.begin(), profile.points.end());
        }
        profile.left = profile.points.front().x;
        profile.right = profile.points.back().x;
        profile.low = std::max_element(profile.points.begin(), profile.points.end(), [](auto a, auto b) {
                          return a.y < b.y;
                      })->y;
        profiles.push_back(std::move(profile));
    }
    stats.validationMs = elapsed(stage);
    stage = Clock::now();
    std::sort(profiles.begin(), profiles.end(), [](const auto& a, const auto& b) {
        return std::tie(a.left, a.route->id) < std::tie(b.left, b.route->id);
    });
    const bool adaptive = variation >= Variation::Adaptive;
    // An offset foot can reach a receiver across at most six metres of empty horizontal extent.
    const double reach = adaptive ? 6. : 0.;
    std::vector<size_t> pending;
    for (size_t i = 0; i < profiles.size(); ++i) {
        // Sweep actual occupied spans. A million metres of empty land creates no cells or neighbours.
        for (size_t j = i + 1; j < profiles.size() && profiles[j].left < profiles[i].right + reach; ++j) {
            profiles[i].neighbours.push_back(j);
            profiles[j].neighbours.push_back(i);
        }
    }
    for (size_t i = 0; i < profiles.size(); ++i) {
        auto& p = profiles[i];
        auto& decision = nextEvidence.at(p.route->id);
        bool undermined = false;
        for (const auto& reservation : document.reservations) {
            const auto box = reservation.bounds;
            // A trial can lean eight metres and flare at its foot. Keep the small set of potential
            // blockers once per owner, including a box inside a gap between crown and receiver.
            if (adaptive && box.right > p.left - 10. && box.left < p.right + 10.) {
                p.nearReservations.push_back(&reservation);
            }
            if (p.right <= box.left || p.left >= box.right) {
                continue;
            }
            p.spaces.push_back(box);
            const auto [top, bottom] = heights(p, std::max(p.left, box.left), std::min(p.right, box.right));
            if (top < box.bottom && bottom >= box.top) {
                decision.reason = "Protected space intersects the authored walking line.";
                break;
            }
            // If a box could remove every bearing beneath a ground declaration, retain only its intent.
            undermined |=
                box.left <= p.left && box.right >= p.right && box.top >= bottom && box.top < p.low + 3.5;
        }
        if (!decision.reason.empty()) {
            continue;
        }
        const bool elevated =
            p.route->role == Role::Elevated ||
            (p.route->role == Role::Auto && std::any_of(p.neighbours.begin(), p.neighbours.end(),
                                                        [&](size_t j) { return hasLower(p, profiles[j]); }));
        if (elevated) {
            pending.push_back(i);
        } else if (undermined) {
            decision.reason = "Protected space removes the available land bearing.";
        } else {
            decision.parent = decision.root = p.route->id;
        }
    }
    stats.planningMs = elapsed(stage);
    stage = Clock::now();
    std::map<Id, std::shared_ptr<const Mesh>> nextColumns;
    std::map<Id, geology::ColumnInput> nextColumnInputs;
    decltype(bearingContexts) nextContexts;
    decltype(secondary) nextSecondary;
    decltype(secondaryInputs) nextSecondaryInputs;
    std::sort(pending.begin(), pending.end(),
              [&](auto a, auto b) { return profiles[a].low > profiles[b].low; });
    // Resolve lower ledges first. Revisit stalled candidates only when another receiver became grounded.
    std::vector<Id> seatingOrder;
    bool progress = true;
    while (progress && !pending.empty()) {
        progress = false;
        for (auto it = pending.begin(); it != pending.end();) {
            const auto& p = profiles[*it];
            const auto& id = p.route->id;
            auto& decision = nextEvidence.at(id);
            const double jitter = localSeed(seed, {id, std::u16string_view(u"bearing")}) / 4294967296.;
            if (adaptive) {
                auto inputs = bearingContext(p, profiles, nextEvidence, nextColumns, style, seed);
                inputs.study = variation;
                const auto saved = bearingContexts.find(id);
                if (saved != bearingContexts.end() && *saved->second == inputs) {
                    // The same receivers, blocker geometry and available trunks imply the same
                    // ranked contacts. Final material incidence is still tested after building the bodies.
                    decision = evidence.at(id);
                    nextContexts.emplace(id, saved->second);
                    nextColumns.emplace(id, columns.at(id));
                    nextColumnInputs.emplace(id, columnInputs.at(id));
                    ++stats.supportReused;
                    const Key key{id, 1};
                    if (secondary.contains(key)) {
                        nextSecondary.emplace(key, secondary.at(key));
                        nextSecondaryInputs.emplace(key, secondaryInputs.at(key));
                        ++stats.supportReused;
                    }
                    ++stats.bearingPlansReused;
                    seatingOrder.push_back(id);
                    it = pending.erase(it);
                    progress = true;
                    continue;
                }
                const auto first =
                    seatBearing(p, profiles, nextEvidence, nextColumns, style, jitter, variation, nullptr,
                                columnInputs.contains(id) ? &columnInputs.at(id) : nullptr,
                                columns.contains(id) ? columns.at(id) : nullptr, &decision.reason);
                if (!first) {
                    ++it;
                    continue;
                }
                nextContexts.emplace(id, std::make_shared<const BearingContext>(std::move(inputs)));
                const auto& seat = first->connection;
                decision = {seat.receiver, seat.root, seat.crown, seat.foot, {}, {seat}};
                auto count = [&](bool reused) {
                    if (reused) {
                        ++stats.supportReused;
                    } else {
                        ++stats.supportBuilt;
                    }
                };
                count(columns.contains(id) && columns.at(id) == first->mesh);
                nextColumnInputs.emplace(id, first->shape);
                nextColumns.emplace(id, first->mesh);
                if (p.right - p.left >= 7.) {
                    const Key key{id, 1};
                    auto second =
                        seatBearing(p, profiles, nextEvidence, nextColumns, style, jitter, variation, &seat,
                                    secondaryInputs.contains(key) ? &secondaryInputs.at(key) : nullptr,
                                    secondary.contains(key) ? secondary.at(key) : nullptr);
                    if (second) {
                        count(secondary.contains(key) && secondary.at(key) == second->mesh);
                        decision.bearings.push_back(second->connection);
                        nextSecondary.emplace(key, std::move(second->mesh));
                        nextSecondaryInputs.emplace(key, std::move(second->shape));
                    }
                }
                seatingOrder.push_back(id);
                it = pending.erase(it);
                progress = true;
                continue;
            }
            std::vector<std::pair<double, size_t>> candidates;
            for (auto j : p.neighbours) {
                const auto& parent = profiles[j];
                if (nextEvidence.at(parent.route->id).root.empty()) {
                    continue;
                }
                const double x =
                    std::midpoint(std::max(p.left, parent.left), std::min(p.right, parent.right));
                const double drop = at(parent, x) - at(p, x);
                if (drop > 0) {
                    candidates.emplace_back(drop, j);
                }
            }
            std::sort(candidates.begin(), candidates.end());
            for (auto [drop, j] : candidates) {
                const auto& parent = profiles[j];
                const double left = std::max(p.left, parent.left), right = std::min(p.right, parent.right),
                             width = right - left;
                const double mass = style == Style::Compact ? 1.42 : style == Style::Cavernous ? 1.22 : 1.;
                const double radius = std::min(width * .23, mass * (.60 + .64 * jitter)),
                             base = std::min(width * .24, mass * (.44 + .19 * std::sqrt(drop)));
                // Try the full sweep first. A narrow receiver can carry a smaller single lobe
                // without moving its authored edges or giving up its physical bearing.
                for (double articulation : {1., .55, 0.}) {
                    for (double fraction : {.16 + .68 * jitter, .22, .78, .5}) {
                        const double headX = std::lerp(left + radius, right - radius, fraction);
                        const double lean = std::min({width * .15, drop * .28, 1.48}) *
                                            (jitter > .5 ? 1. : -1.) * articulation;
                        const double footX = std::clamp(headX - lean * 2.1, left + base + .26 * radius,
                                                        right - base - .26 * radius);
                        const bool fork =
                            (style == Style::Branched || (style == Style::Mixed && jitter > .4)) &&
                            width > 2.4 && articulation > .9;
                        const double side = fork ? lean * 1.2 : 0.;
                        const double crownLeft = headX + std::min(-radius, side - .52 * radius);
                        const double crownRight = headX + std::max(radius, side + .52 * radius);
                        if (crownLeft < left || crownRight > right) {
                            continue;
                        }
                        const auto range = heights(p, crownLeft, crownRight);
                        const auto upper = interval(p.points, crownLeft, crownRight);
                        const auto lower =
                            interval(parent.points, footX - base - .26 * radius, footX + base + .26 * radius);
                        geology::ColumnInput signature{{headX, at(p, headX) + .018},
                                                       {footX, at(parent, footX) + .018},
                                                       radius,
                                                       base,
                                                       lean,
                                                       fork,
                                                       {upper.begin(), upper.end()},
                                                       {lower.begin(), lower.end()}};
                        if (range.second + .05 >= signature.foot.y ||
                            signature.foot.y <= signature.crown.y + .04) {
                            continue;
                        }
                        const bool reuse = columnInputs.contains(id) && columnInputs.at(id) == signature;
                        auto mesh = reuse ? columns.at(id)
                                          : std::make_shared<const Mesh>(geology::buildButtress(signature));
                        if (mesh->bounds.left < left || mesh->bounds.right > right ||
                            std::any_of(p.spaces.begin(), p.spaces.end(),
                                        [&](const Bounds& s) { return obstructs(*mesh, s); }) ||
                            !protectsOtherRoutes(*mesh, p, parent, profiles)) {
                            continue;
                        }
                        decision = {parent.route->id,
                                    nextEvidence.at(parent.route->id).root,
                                    signature.crown,
                                    signature.foot,
                                    {}};
                        nextColumns.emplace(id, std::move(mesh));
                        nextColumnInputs.emplace(id, signature);
                        if (reuse) {
                            ++stats.supportReused;
                        } else {
                            ++stats.supportBuilt;
                        }
                        break;
                    }
                    if (!decision.root.empty()) {
                        break;
                    }
                }
                if (!decision.root.empty()) {
                    break;
                }
            }
            if (decision.root.empty()) {
                ++it;
            } else {
                seatingOrder.push_back(id);
                it = pending.erase(it);
                progress = true;
            }
        }
    }
    for (auto i : pending) {
        auto& d = nextEvidence.at(profiles[i].route->id);
        if (d.reason.empty()) {
            d.reason = "No clear buttress reaches a grounded receiving line.";
        }
    }
    stats.supportMs = elapsed(stage);
    std::map<Key, std::shared_ptr<const Mesh>> nextBodies;
    std::map<Key, geology::SectionInput> nextSignatures;
    stage = Clock::now();
    for (const auto& p : profiles) {
        const auto& id = p.route->id;
        const auto& decision = nextEvidence.at(id);
        if (decision.root.empty()) {
            continue;
        }
        const bool elevated = decision.parent != id;
        const auto state = localSeed(seed, {std::u16string_view(u"land-v1"), id});
        constexpr double sectionM = 8.;
        for (auto k = static_cast<std::int64_t>(std::floor(p.left / sectionM)); k * sectionM < p.right; ++k) {
            const double left = std::max(p.left, k * sectionM), right = std::min(p.right, (k + 1) * sectionM);
            const auto samples = interval(p.points, left - 6, right + 6);
            // Taper depends on the true endpoint only within its short influence radius.
            geology::SectionInput input{{samples.begin(), samples.end()},
                                        {},
                                        {},
                                        left,
                                        right,
                                        variation >= Variation::Deep ? p.left : std::max(p.left, left - 3),
                                        variation >= Variation::Deep ? p.right : std::min(p.right, right + 3),
                                        elevated ? std::clamp(decision.crown.x, left - 4., right + 4.) : 0.,
                                        elevated,
                                        style,
                                        state,
                                        variation};
            if (variation == Variation::WindCarved && decision.bearings.size() == 2) {
                const auto a = decision.bearings[0].crown.x, b = decision.bearings[1].crown.x;
                if (std::abs(a - b) > 5. && right >= std::min(a, b) - 2. && left <= std::max(a, b) + 2.) {
                    input.arch = std::minmax(a, b);
                }
            }
            const double highPoint =
                std::min_element(samples.begin(), samples.end(), [](auto a, auto b) { return a.y < b.y; })->y;
            // A shelf must keep space above a lower walking line. Only intersecting, potentially
            // lower samples enter this signature. Elevated neighbours above a ground bank have no effect.
            for (auto j : p.neighbours) {
                const auto& other = profiles[j];
                if (other.right < left - 1. || other.left > right + 1.) {
                    continue;
                }
                const auto lowProfile = interval(other.points, left - 1., right + 1.);
                // Only overhead surfaces within a metre can clip the maximum rear envelope.
                // Keep the bracketing samples for sloping routes whose endpoints straddle that zone.
                if (variation >= Variation::Refined &&
                    std::any_of(lowProfile.begin(), lowProfile.end(),
                                [&](auto pt) { return pt.y <= p.low; }) &&
                    std::any_of(lowProfile.begin(), lowProfile.end(),
                                [&](auto pt) { return pt.y >= highPoint - 1.; })) {
                    input.overhead.emplace_back(lowProfile.begin(), lowProfile.end());
                }
                if (std::any_of(lowProfile.begin(), lowProfile.end(),
                                [&](auto point) { return point.y > highPoint; })) {
                    input.lowerProfiles.emplace_back(lowProfile.begin(), lowProfile.end());
                }
            }
            for (auto box : p.spaces) {
                if (box.right >= left - 1 && box.left <= right + 1) {
                    input.spaces.push_back(box);
                }
            }
            const Key key{id, k};
            if (signatures.contains(key) && signatures.at(key) == input) {
                nextBodies.emplace(key, bodies.at(key));
                ++stats.reused;
            } else {
                nextBodies.emplace(key, std::make_shared<const Mesh>(geology::buildSection(input, stats)));
                ++stats.built;
            }
            nextSignatures.emplace(key, std::move(input));
        }
    }
    // Verify both attachment witnesses against the finished triangle strips. Narrow shelves or
    // a reserved underside can remove a nominal contact. Propagate a lost receiver up its chain.
    const auto touches = [&](const Id& owner, WorldPoint contact) {
        const auto cell = static_cast<std::int64_t>(std::floor(contact.x / 8.));
        for (auto k : {cell, cell - 1}) {
            const auto entry = nextBodies.find({owner, k});
            if (entry == nextBodies.end()) {
                continue;
            }
            for (const auto& s : entry->second->strips) {
                if (s.layer != Layer::Rock || contact.x < s.a.x || contact.x > s.b.x) {
                    continue;
                }
                const double t = (contact.x - s.a.x) / (s.b.x - s.a.x);
                if (contact.y >= std::lerp(s.a.y, s.b.y, t) && contact.y <= std::lerp(s.d.y, s.c.y, t)) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto junctionStart = Clock::now();
    auto carries = [&](const Bearing& b) {
        if (nextEvidence.at(b.receiver).root.empty()) {
            return false;
        }
        if (b.junction) {
            const auto host = nextColumns.find(b.receiver);
            return host != nextColumns.end() && inSupport(*host->second, b.foot);
        }
        return touches(b.receiver, b.foot);
    };
    // Seating order is already topological: a receiver must have been seated before any of its
    // dependants. Validate each finished joint once and allow a surviving independent foot to take load.
    for (const auto& owner : seatingOrder) {
        auto& d = nextEvidence.at(owner);
        const Key extra{owner, 1};
        bool primary =
            touches(owner, d.crown) &&
            (d.bearings.empty() ? !nextEvidence.at(d.parent).root.empty() && touches(d.parent, d.foot)
                                : carries(d.bearings.front()));
        if (d.bearings.size() == 2) {
            const auto alternate = d.bearings.back();
            const bool valid = carries(alternate) && touches(owner, alternate.crown);
            if (!primary && valid) {
                d.bearings.front() = alternate;
                nextColumns.at(owner) = nextSecondary.at(extra);
                nextColumnInputs.at(owner) = std::move(nextSecondaryInputs.at(extra));
            }
            if (!primary || !valid) {
                // Rejected or promoted candidates must be reranked on a future revision.
                nextContexts.erase(owner);
                d.bearings.pop_back();
                nextSecondary.erase(extra);
                nextSecondaryInputs.erase(extra);
            }
            primary |= valid;
        }
        if (primary) {
            for (auto& b : d.bearings) {
                b.root = nextEvidence.at(b.receiver).root;
            }
            if (!d.bearings.empty()) {
                const auto& b = d.bearings.front();
                d.parent = b.receiver;
                d.root = b.root;
                d.crown = b.crown;
                d.foot = b.foot;
            }
            continue;
        }
        nextContexts.erase(owner);
        d = {{}, {}, {}, {}, "The completed rock section cannot carry this buttress contact."};
        auto part = nextBodies.lower_bound({owner, std::numeric_limits<std::int64_t>::min()});
        while (part != nextBodies.end() && part->first.first == owner) {
            nextSignatures.erase(part->first);
            part = nextBodies.erase(part);
        }
        nextColumnInputs.erase(owner);
        nextColumns.erase(owner);
    }
    stats.junctionMs = elapsed(junctionStart);
    // Record conservative horizontal components once for height-only edits. Fixed-X edits cannot
    // acquire a new neighbouring owner, even if an unresolved ledge later finds a valid bearing.
    std::map<Id, std::shared_ptr<const Component>> nextComponents;
    std::map<Id, Role> nextRoles;
    for (size_t first = 0; first < profiles.size();) {
        size_t last = first + 1;
        double right = profiles[first].right;
        auto component = std::make_shared<Component>();
        while (last < profiles.size() && profiles[last].left < right + reach) {
            right = std::max(right, profiles[last++].right);
        }
        for (size_t i = first; i < last; ++i) {
            component->owners.push_back(profiles[i].route->id);
            nextComponents.emplace(profiles[i].route->id, component);
        }
        for (const auto& space : document.reservations) {
            if (space.bounds.right > profiles[first].left - reach && space.bounds.left < right + reach) {
                component->reservations.push_back(space);
            }
        }
        first = last;
    }
    for (const auto& route : document.routes) {
        nextRoles.emplace(route.id, route.role);
        if (!nextComponents.contains(route.id)) {
            nextComponents.emplace(route.id, std::make_shared<Component>(Component{{route.id}, {}}));
        }
    }
    std::map<Id, NeutralSurface> nextWalking;
    for (const auto& route : document.routes) {
        nextWalking.emplace(route.id, NeutralSurface{route.points, !nextEvidence.at(route.id).root.empty()});
    }
    roles.swap(nextRoles);
    components.swap(nextComponents);
    currentStyle = style;
    currentVariation = variation;
    currentSeed = seed;
    walking.swap(nextWalking);
    stats.planningMs += std::max(0., elapsed(stage) - stats.meshMs - stats.constructionMs - stats.junctionMs -
                                         stats.depthMs - stats.erosionMs);
    bodies.swap(nextBodies);
    signatures.swap(nextSignatures);
    bearingContexts.swap(nextContexts);
    columns.swap(nextColumns);
    secondary.swap(nextSecondary);
    secondaryInputs.swap(nextSecondaryInputs);
    columnInputs.swap(nextColumnInputs);
    evidence.swap(nextEvidence);
    return stats;
}

Metrics Land::editHeight(const Id& owner, size_t vertex, double heightM) {
    const auto begin = Clock::now();
    require(isResolvableCoordinate(heightM), "Unresolvable terrain height");
    const auto& group = *components.at(owner);
    if (vertex >= walking.at(owner).vertices.size()) {
        throw std::out_of_range("Unknown terrain vertex");
    }
    Land local;
    Document doc;
    doc.reservations = group.reservations;
    auto firstKey = [](const Id& id) { return Key{id, std::numeric_limits<std::int64_t>::min()}; };
    // Stage only this component's signatures and immutable mesh handles. Old results stay readable
    // until its replacement has validated every contact, including indirectly dependent shelves.
    for (const auto& id : group.owners) {
        doc.routes.push_back({id, roles.at(id), walking.at(id).vertices});
        if (id == owner) {
            doc.routes.back().points.at(vertex).y = heightM;
        }
        for (auto it = bodies.lower_bound(firstKey(id)); it != bodies.end() && it->first.first == id; ++it) {
            local.bodies.insert(*it);
            local.signatures.emplace(it->first, signatures.at(it->first));
        }
        if (bearingContexts.contains(id)) {
            local.bearingContexts.emplace(id, bearingContexts.at(id));
            local.evidence.emplace(id, evidence.at(id));
        }
        if (secondary.contains({id, 1})) {
            local.secondary.emplace(Key{id, 1}, secondary.at({id, 1}));
            local.secondaryInputs.emplace(Key{id, 1}, secondaryInputs.at({id, 1}));
        }
        if (columns.contains(id)) {
            local.columns.emplace(id, columns.at(id));
            local.columnInputs.emplace(id, columnInputs.at(id));
        }
    }
    const auto staged = elapsed(begin);
    auto stats = local.update(doc, currentStyle, currentSeed, currentVariation);
    const auto publish = Clock::now();
    for (const auto& id : group.owners) {
        auto first = bodies.lower_bound(firstKey(id)), last = first;
        while (last != bodies.end() && last->first.first == id) {
            signatures.erase(last->first);
            ++last;
        }
        bodies.erase(first, last);
        bearingContexts.erase(id);
        columns.erase(id);
        secondary.erase({id, 1});
        secondaryInputs.erase({id, 1});
        columnInputs.erase(id);
        evidence.erase(id);
        walking.erase(id);
    }
    bodies.merge(local.bodies);
    signatures.merge(local.signatures);
    bearingContexts.merge(local.bearingContexts);
    columns.merge(local.columns);
    secondary.merge(local.secondary);
    secondaryInputs.merge(local.secondaryInputs);
    columnInputs.merge(local.columnInputs);
    evidence.merge(local.evidence);
    walking.merge(local.walking);
    stats.planningMs += staged + elapsed(publish);
    return stats;
}
} // namespace riot::legacyTerrain
