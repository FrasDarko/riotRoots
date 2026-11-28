#include "editSession.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
namespace foundry {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
auto findSurface(riot::LevelDocument& doc, const riot::organic::Id& id) {
    auto it = std::find_if(doc.authored.paths.begin(), doc.authored.paths.end(),
                           [&](const auto& path) { return path.id == id; });
    if (it == doc.authored.paths.end()) {
        throw std::invalid_argument("Select an existing surface");
    }
    return it;
}
} // namespace
void EditSession::reserveSnapshot(std::vector<Snapshot>& history) {
    // Reserve before publication for failure atomicity, and grow geometrically so a long editing session
    // does not repeatedly move every older snapshot when adding a single command.
    if (history.size() == history.capacity()) {
        history.reserve(history.capacity() > history.max_size() / 2
                            ? history.max_size()
                            : std::max<size_t>(1, 2 * history.capacity()));
    }
}
void EditSession::edit(const std::function<void(riot::LevelDocument&)>& operation) {
    const auto start = Clock::now();
    auto next = current;
    operation(next);
    // Reserve history capacity before cache publication so a failed allocation cannot split the transaction.
    reserveSnapshot(past);
    modificationMs = elapsed(start);
    latest = cache.update(next);
    past.push_back({std::move(current), revision});
    future.clear();
    current = std::move(next);
    revision = ++sequence;
}
void EditSession::replace(riot::LevelDocument document) {
    latest = cache.update(document);
    modificationMs = 0;
    current = std::move(document);
    past.clear();
    future.clear();
    revision = ++sequence;
    markSaved();
}
riot::organic::Id EditSession::addSurface(riot::organic::Ring points) {
    riot::organic::Id id;
    edit([&](auto& doc) {
        id = doc.allocateId("surface");
        doc.authored.paths.push_back({id, std::move(points)});
    });
    return id;
}
void EditSession::addAnchor(riot::WorldPoint point) {
    edit([&](auto& doc) { doc.authored.anchors.push_back({doc.allocateId("mount"), point}); });
}
void EditSession::reserve(riot::organic::Bounds bounds) {
    edit([&](auto& doc) { doc.authored.reservations.push_back({doc.allocateId("space"), bounds}); });
}
void EditSession::reshape(const riot::organic::Id& id, riot::organic::Ring points) {
    edit([&](auto& doc) { findSurface(doc, id)->points = std::move(points); });
}
void EditSession::translate(const riot::organic::Id& id, riot::WorldPoint delta) {
    edit([&](auto& doc) {
        for (auto& mount : doc.authored.anchors) {
            if (mount.id == id) {
                mount.position.x += delta.x;
                mount.position.y += delta.y;
                return;
            }
        }
        for (auto& space : doc.authored.reservations) {
            if (space.id == id) {
                space.bounds.left += delta.x;
                space.bounds.right += delta.x;
                space.bounds.top += delta.y;
                space.bounds.bottom += delta.y;
                return;
            }
        }
        throw std::invalid_argument("Select an authored mount or reservation");
    });
}
void EditSession::erase(const riot::organic::Id& id) {
    edit([&](auto& doc) {
        const auto matches = [&](const auto& item) { return item.id == id; };
        if (std::erase_if(doc.regions, matches)) {
            return;
        }
        if (std::erase_if(doc.authored.anchors, matches)) {
            return;
        }
        if (std::erase_if(doc.authored.reservations, matches)) {
            doc.reservationLayers.erase(id);
            return;
        }
        doc.authored.paths.erase(findSurface(doc, id));
        doc.settings.erase(id);
    });
}
riot::organic::Id EditSession::addRegion(riot::organic::Bounds bounds) {
    riot::organic::Id id;
    edit([&](auto& doc) {
        if (!doc.hasArchitecture()) {
            throw std::invalid_argument("Region editing requires space 3.2 and industrial architecture 1.3.");
        }
        riot::architecture::Region region;
        region.id = id = doc.allocateId("region");
        region.bounds = bounds;
        doc.regions.push_back(std::move(region));
    });
    return id;
}
void EditSession::updateRegion(riot::architecture::Region region) {
    edit([&](auto& doc) {
        auto it = std::find_if(doc.regions.begin(), doc.regions.end(),
                               [&](const auto& r) { return r.id == region.id; });
        if (it == doc.regions.end()) {
            throw std::invalid_argument("Select an existing functional region.");
        }
        *it = std::move(region);
    });
}
void EditSession::correctField(const riot::organic::Id& field, std::string role) {
    edit([&](auto& doc) {
        if (!doc.hasArchitecture()) {
            throw std::invalid_argument("Unsupported architectural version.");
        }
        if (role.empty()) {
            doc.fieldCorrections.erase(field);
        } else {
            doc.fieldCorrections[field] = std::move(role);
        }
    });
}
void EditSession::setSeed(std::uint32_t seed) {
    edit([&](auto& doc) { doc.authored.seed = seed; });
}
bool EditSession::restore(std::vector<Snapshot>& from, std::vector<Snapshot>& to) {
    if (from.empty()) {
        return false;
    }
    const auto start = Clock::now();
    reserveSnapshot(to);
    modificationMs = elapsed(start);
    latest = cache.update(from.back().document);
    to.push_back({std::move(current), revision});
    current = std::move(from.back().document);
    revision = from.back().revision;
    from.pop_back();
    return true;
}
bool EditSession::undo() {
    return restore(past, future);
}
bool EditSession::redo() {
    return restore(future, past);
}
} // namespace foundry
