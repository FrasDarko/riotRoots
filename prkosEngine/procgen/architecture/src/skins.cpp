#include "prkos/procgen/architecture/architectureSkins.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace prkos {
using organic::Id;
void ArchitectureSkins::assign(SkinScope scope, const Id& owner, const std::string& name) {
    if (name.size() > 96 || (scope != SkinScope::Document && owner.empty())) {
        throw std::invalid_argument("Invalid architectural skin assignment");
    }
    if (scope == SkinScope::Document) {
        document = name;
        return;
    }
    auto& entries = scope == SkinScope::Building ? buildings : scope == SkinScope::Room ? rooms : elements;
    if (name.empty()) {
        entries.erase(owner);
    } else {
        entries[owner] = name;
    }
}
std::string_view ArchitectureSkins::local(SkinScope scope, const Id& owner) const {
    if (scope == SkinScope::Document) {
        return document;
    }
    const auto& entries = scope == SkinScope::Building ? buildings
                          : scope == SkinScope::Room   ? rooms
                                                       : elements;
    const auto it = entries.find(owner);
    return it == entries.end() ? std::string_view{} : it->second;
}
std::string ArchitectureSkins::resolve(const Id& building, const Id& room, const Id& element) const {
    for (auto name : {local(SkinScope::Element, element), local(SkinScope::Room, room),
                      local(SkinScope::Building, building), std::string_view(document)}) {
        if (!name.empty()) {
            return std::string(name);
        }
    }
    return "foundry-steel";
}
std::map<Id, Id> buildingOwners(const architecture::Plan& site,
                                std::span<const architecture::Region> authored) {
    std::map<Id, std::set<Id>> neighbors;
    for (const auto& room : site.buildings) {
        if (!room.shell.empty()) {
            neighbors.try_emplace(room.owner);
        }
    }
    auto connect = [&](const Id& a, const Id& b) {
        if (a != b && neighbors.contains(a) && neighbors.contains(b)) {
            neighbors.at(a).insert(b);
            neighbors.at(b).insert(a);
        }
    };
    // Use recorded shared wall, shaft and parent relationships. Render bounds also include
    // outward metal and footings and cannot establish adjacency.
    for (const auto& room : site.buildings) {
        for (const auto& p : room.shell) {
            connect(room.owner, p.peer);
        }
        for (const auto& o : room.openings) {
            connect(room.owner, o.peer);
        }
    }
    for (const auto& space : site.spaces) {
        connect(space.owner, space.parent);
    }
    std::map<Id, Id> groups;
    auto gather = [&](const Id& first) {
        if (!neighbors.contains(first) || groups.contains(first)) {
            return;
        }
        std::vector<Id> pending{first};
        while (!pending.empty()) {
            auto owner = std::move(pending.back());
            pending.pop_back();
            if (groups.emplace(owner, first).second) {
                for (const auto& peer : neighbors.at(owner)) {
                    pending.push_back(peer);
                }
            }
        }
    };
    for (const auto& region : authored) {
        gather(region.id);
    }
    // Generated rooms (such as passages dug through rock) not joined to an authored room.
    for (const auto& [owner, peers] : neighbors) {
        gather(owner);
    }
    return groups;
}
} // namespace prkos
