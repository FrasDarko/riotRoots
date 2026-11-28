#include "riot/rockComposition.hpp"
#include "compositionShape.hpp"
#include "contourChecks.hpp"
#include "riot/levelDocument.hpp"
#include "terrainJson.hpp"
#include <limits>
#include <nlohmann/json.hpp>
#include <set>

namespace riot::terrain {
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
organic::Path ordered(organic::Path path) {
    requireStudy(detail::validProfile(path.points), "Use a finite monotone metric route");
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
    for (const auto& [id, path] : walks) {
        routes.emplace(id, ordered(*path));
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
            if (previous && previous->seed == input.seed && oldParts.contains(id) &&
                *oldParts.at(id) == *part && sameWalk(part->receiver) &&
                std::all_of(part->walks.begin(), part->walks.end(), sameWalk)) {
                next.emplace(id, published.at(id));
                continue;
            }
            std::vector<organic::Path> caps;
            for (const auto& walk : part->walks) {
                caps.push_back(routes.at(walk));
            }
            try {
                auto surface = detail::compositionShape(*part, caps, routes.at(part->receiver), input.seed);
                next.emplace(id, std::make_shared<RockSurface>(std::move(surface)));
            } catch (const std::invalid_argument& e) {
                throw std::invalid_argument(idText(id) + ": " + e.what());
            }
            changed.insert(id);
        }
        requireStudy(next.size() > count, "Cyclic geological support chain");
    }
    for (auto i = next.begin(); i != next.end(); ++i) {
        if (changed.contains(i->first) || !previous || previous->reservations != input.reservations) {
            for (const auto& space : input.reservations) {
                if (detail::blocksSpace(*i->second, space)) {
                    throw std::invalid_argument(idText(i->first) + " obstructs " + idText(space.id));
                }
            }
        }
        for (auto j = std::next(i); j != next.end(); ++j) {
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
                throw std::invalid_argument("Unverified contact between " + idText(i->first) + " and " +
                                            idText(j->first));
            }
        }
    }
    auto snapshot = input;
    previous = std::move(snapshot);
    published.swap(next);
    return changed.size();
}
} // namespace riot::terrain
