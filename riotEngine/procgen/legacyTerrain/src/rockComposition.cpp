#include "riot/procgen/legacyTerrain/rockComposition.hpp"
#include "riot/procgen/legacyTerrain/bearings.hpp"
#include "riot/procgen/legacyTerrain/compositionShape.hpp"
#include "riot/procgen/legacyTerrain/contourChecks.hpp"
#include "riot/core/id.hpp"
#include "terrainJson.hpp"
#include <limits>
#include <nlohmann/json.hpp>
#include <set>

namespace riot::legacyTerrain {
namespace {
using organic::Id;
void requireStudy(bool valid, const char* reason) {
    if (!valid) {
        throw std::invalid_argument(reason);
    }
}
template <class T> auto indexOwners(const std::vector<T>& owners) {
    std::map<Id, const T*> index;
    for (const auto& owner : owners) {
        requireStudy(!owner.id.empty() && index.emplace(owner.id, &owner).second,
                     "Missing or duplicate study owner");
    }
    return index;
}
organic::Path ordered(organic::Path path, bool sampled = false) {
    requireStudy(detail::validProfile(path.points, sampled), "Use a finite monotone metric route");
    if (path.points.back().x < path.points.front().x) {
        std::reverse(path.points.begin(), path.points.end());
    }
    return path;
}
} // namespace
CompositionInput CompositionInput::load(const std::filesystem::path& path,
                                        std::array<double, 3>* reviewView) {
    const auto json = detail::readTerrainJson(path);
    requireStudy(json.at("compositionVersion") == 1, "Unsupported geological composition version");
    const auto& seed = json.at("seed");
    requireStudy(seed.is_number_unsigned() &&
                     seed.get<std::uint64_t>() <= std::numeric_limits<std::uint32_t>::max(),
                 "Invalid composition seed");
    CompositionInput input;
    input.seed = seed;
    auto doc = detail::terrainDocument(json);
    const auto datum = idFromText(json.at("bedrock"));
    for (auto& route : doc.routes) {
        if (route.id == datum) {
            requireStudy(input.bedrock.id.empty() && route.role == Role::Ground,
                         "Identify one grounded bedrock datum");
            input.bedrock = {route.id, std::move(route.points)};
        } else {
            input.walks.push_back({route.id, std::move(route.points)});
        }
    }
    input.reservations = std::move(doc.reservations);
    for (const auto& entry : json.at("parts")) {
        RockPart part;
        part.id = idFromText(entry.at("id"));
        part.receiver = idFromText(entry.at("receiver"));
        const auto& root = entry.at("root");
        requireStudy(root.is_array() && root.size() == 2, "Expected a metric root interval");
        part.leftRootX = root.at(0);
        part.rightRootX = root.at(1);
        const auto kind = entry.at("kind");
        requireStudy(kind == "bank" || kind == "stem", "Unknown rock part kind");
        part.bank = kind == "bank";
        part.neckRatio = entry.value("neckRatio", 0.);
        part.waistDepth = entry.value("waistDepth", 0.);
        for (const auto& id : entry.at("walks")) {
            part.walks.push_back(idFromText(id));
        }
        part.saddleDepthsM = entry.value("saddleDepthsM", std::vector<double>{});
        for (const auto& v : entry.value("mouths", nlohmann::json::array())) {
            part.mouths.push_back({v.at("leftX"), v.at("rightX"), v.at("crownY"), v.value("bias", 0.),
                                   v.value("spurDepth", 0.)});
        }
        for (const auto& v : entry.value("cells", nlohmann::json::array())) {
            const auto& center = v.at("center");
            part.cells.push_back({{center.at(0), center.at(1)},
                                  v.at("widthM"),
                                  v.at("heightM"),
                                  v.at("angleRad"),
                                  v.value("skew", 0.)});
        }
        input.parts.push_back(std::move(part));
    }
    if (reviewView) {
        *reviewView = json.at("reviewView").get<std::array<double, 3>>();
        requireStudy(isResolvableCoordinate((*reviewView)[0]) && isResolvableCoordinate((*reviewView)[1]) &&
                         isResolvableCoordinate((*reviewView)[2]) && (*reviewView)[2] > 0,
                     "Invalid review camera");
    }
    return input;
}

size_t RockComposition::update(const CompositionInput& input) {
    if (previous && *previous == input) {
        return 0;
    }
    const auto parts = indexOwners(input.parts);
    const auto walks = indexOwners(input.walks);
    requireStudy(!parts.empty() && !input.bedrock.id.empty() && !walks.contains(input.bedrock.id),
                 "Identify parts and a unique bedrock datum");
    std::map<Id, organic::Path> routes{{input.bedrock.id, ordered(input.bedrock)}};
    const bool sampled = std::ranges::all_of(input.parts, &RockPart::weathered);
    for (const auto& [id, path] : walks) {
        routes.emplace(id, ordered(*path, sampled));
    }
    std::map<Id, Id> carrier;
    for (const auto& [id, part] : parts) {
        requireStudy(!routes.contains(id) && routes.contains(part->receiver) && !part->walks.empty(),
                     "Unknown receiver or ambiguous mass owner");
        for (const auto& walk : part->walks) {
            requireStudy(walks.contains(walk) && carrier.emplace(walk, id).second,
                         "Each walk needs a unique rock owner");
        }
    }
    requireStudy(carrier.size() == walks.size(), "An authored walk has no geological owner");
    for (const auto& [id, space] : indexOwners(input.reservations)) {
        const auto [l, r, t, b] = space->bounds;
        requireStudy(!routes.contains(id) && !parts.contains(id) && isResolvableCoordinate(l) &&
                         isResolvableCoordinate(r) && isResolvableCoordinate(t) &&
                         isResolvableCoordinate(b) && l < r && t < b,
                     "Invalid or ambiguous protected space");
    }
    const auto oldParts = previous ? indexOwners(previous->parts) : decltype(parts){};
    const auto oldWalks = previous ? indexOwners(previous->walks) : decltype(walks){};
    auto sameWalk = [&](const Id& id) {
        if (id == input.bedrock.id) {
            return previous && previous->bedrock == input.bedrock;
        }
        return oldWalks.contains(id) && *oldWalks.at(id) == *walks.at(id);
    };
    auto sameReceiver = [&](const RockPart& part) {
        if (sameWalk(part.receiver)) {
            return true;
        }
        if (!oldWalks.contains(part.receiver) || !published.contains(part.id)) {
            return false;
        }
        // A receiver change beyond both bracketing vertices cannot alter contact tangents or clearance.
        const auto b = published.at(part.id)->bounds;
        const auto& before = oldWalks.at(part.receiver)->points;
        const auto& after = walks.at(part.receiver)->points;
        if (before.front().x > before.back().x || after.front().x > after.back().x) {
            return false;
        }
        return std::ranges::equal(detail::interval(before, b.left, b.right),
                                  detail::interval(after, b.left, b.right));
    };
    std::map<Id, Id> priorCarrier;
    for (const auto& [id, old] : oldParts) {
        for (const auto& walk : old->walks) {
            priorCarrier.emplace(walk, id);
        }
    }
    const bool sameCarriers = priorCarrier == carrier && previous && previous->bedrock.id == input.bedrock.id;
    Surfaces next;
    std::set<Id> changed;
    // Publish only after every chain reaches bedrock and all clearances pass.
    // A changed parent mesh can keep carrying an unchanged child on the same authored walk.
    while (next.size() != parts.size()) {
        const auto count = next.size();
        for (const auto& [id, part] : parts) {
            if (next.contains(id) ||
                (part->receiver != input.bedrock.id && !next.contains(carrier.at(part->receiver)))) {
                continue;
            }
            // The contour uses the owner's effective seed. A local variant can keep
            // its mesh across a world reseed when its shape and bearings still match.
            if (previous && (part->seed.has_value() || previous->seed == input.seed) &&
                oldParts.contains(id) && *oldParts.at(id) == *part && sameReceiver(*part) &&
                std::all_of(part->walks.begin(), part->walks.end(), sameWalk)) {
                next.emplace(id, published.at(id));
                continue;
            }
            std::vector<organic::Path> caps;
            for (const auto& walk : part->walks) {
                caps.push_back(routes.at(walk));
            }
            try {
                auto surface = detail::compositionShape(*part, caps, routes.at(part->receiver),
                                                        part->seed.value_or(input.seed));
                next.emplace(id, std::make_shared<RockSurface>(std::move(surface)));
            } catch (const std::invalid_argument& e) {
                throw detail::RockConflict(id, idText(id) + ": " + e.what());
            }
            changed.insert(id);
        }
        if (next.size() == count) {
            const auto blocked =
                std::ranges::find_if(parts, [&](const auto& entry) { return !next.contains(entry.first); });
            throw detail::RockConflict(blocked->first, "Cyclic geological support chain");
        }
    }
    // A sweep across the real mesh footprints excludes disjoint regions before contact tests.
    // Stable owner ordering resolves ties on coincident bounds, including after streamed region insertion.
    using Entry = Surfaces::const_iterator;
    std::vector<Entry> orderedSurfaces;
    for (auto it = next.cbegin(); it != next.cend(); ++it) {
        orderedSurfaces.push_back(it);
    }
    std::ranges::sort(orderedSurfaces, [](Entry a, Entry b) {
        return std::tie(a->second->bounds.left, a->first) < std::tie(b->second->bounds.left, b->first);
    });
    for (size_t index = 0; index < orderedSurfaces.size(); ++index) {
        const auto i = orderedSurfaces[index];
        if (changed.contains(i->first) || !previous || previous->reservations != input.reservations) {
            for (const auto& space : input.reservations) {
                if (detail::blocksSpace(*i->second, space)) {
                    throw detail::RockConflict(i->first, idText(i->first) + " obstructs " + idText(space.id));
                }
            }
        }
        if (changed.contains(i->first) || !previous || previous->unresolvedWalks != input.unresolvedWalks) {
            for (const auto& walk : input.unresolvedWalks) {
                if (detail::blocksWalk(*i->second, walk)) {
                    throw detail::RockConflict(i->first,
                                               "Rock would obstruct uncarried walk " + idText(walk.id));
                }
            }
        }
        for (size_t k = index + 1; k < orderedSurfaces.size(); ++k) {
            const auto j = orderedSurfaces[k];
            if (j->second->bounds.left > i->second->bounds.right) {
                break;
            }
            // Recheck contacts when ownership changes even if the receiving line kept its coordinates.
            if (!changed.contains(i->first) && !changed.contains(j->first) && sameCarriers) {
                continue;
            }
            auto parentId = [&](const RockPart* p) {
                return p->receiver == input.bedrock.id ? Id{} : carrier.at(p->receiver);
            };
            const auto a = parts.at(i->first), b = parts.at(j->first);
            const auto child = parentId(a) == j->first ? a : parentId(b) == i->first ? b : nullptr;
            if (detail::conflicts(*i->second, *j->second, child,
                                  child ? &routes.at(child->receiver) : nullptr)) {
                throw detail::RockConflict(child ? child->id : j->first, "Unverified contact between " +
                                                                             idText(i->first) + " and " +
                                                                             idText(j->first));
            }
        }
    }
    auto snapshot = input;
    previous = std::move(snapshot);
    published.swap(next);
    return changed.size();
}
} // namespace riot::legacyTerrain
