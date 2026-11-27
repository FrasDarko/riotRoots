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
void EditSession::edit(const std::function<void(riot::LevelDocument&)>& operation) {
    const auto start = Clock::now();
    auto next = current;
    operation(next);
    // Reserve history capacity before cache publication so a failed allocation cannot split the transaction.
    past.reserve(past.size() + 1);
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
void EditSession::erase(const riot::organic::Id& id) {
    edit([&](auto& doc) {
        doc.authored.paths.erase(findSurface(doc, id));
        doc.settings.erase(id);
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
    to.reserve(to.size() + 1);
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
