#include "riot/constructionIslands.hpp"
#include "riot/localSeed.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <nlohmann/json.hpp>
#include <stdexcept>
namespace riot {
namespace {
using namespace organic;
using Clock = std::chrono::steady_clock;
double milliseconds(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
const SurfaceSettings& settingsFor(const LevelDocument& document, const Id& id) {
    static const SurfaceSettings defaults{};
    auto it = document.settings.find(id);
    return it == document.settings.end() ? defaults : it->second;
}
bool outsideProfileBudget(const Ring& points) {
    const auto [low, high] =
        std::minmax_element(points.begin(), points.end(), [](auto a, auto b) { return a.y < b.y; });
    return points.size() > 256 || points.back().x - points.front().x > 100 || high->y - low->y > 100;
}
Ring rounded(const Path& path, double radius) {
    if (radius == 0 || outsideProfileBudget(path.points)) {
        return path.points;
    }
    const auto points = mergeCollinear(path.points);
    Ring result{points.front()};
    auto add = [&](WorldPoint q) {
        if (q.x > result.back().x) {
            result.push_back(q);
        }
    };
    // Equal horizontal trims make x(t) linear. Choose chord count for at most 8 mm vertical error.
    for (size_t i = 1; i + 1 < points.size(); ++i) {
        const auto a = points[i - 1], v = points[i], b = points[i + 1];
        const double r = std::min({radius, (v.x - a.x) / 2, (b.x - v.x) / 2});
        const double y0 = v.y - r * (v.y - a.y) / (v.x - a.x), y2 = v.y + r * (b.y - v.y) / (b.x - v.x);
        add({v.x - r, y0});
        const int count = std::max(2, int(std::ceil(std::sqrt(std::abs(y0 - 2 * v.y + y2) / (4 * .008)))));
        for (int j = 1; j <= count; ++j) {
            double t = double(j) / count, u = 1 - t;
            add({v.x + (2 * t - 1) * r, u * u * y0 + 2 * u * t * v.y + t * t * y2});
        }
    }
    add(points.back());
    return result;
}
struct Group {
    double left, right;
    bool rear;
    std::vector<size_t> members;
};
std::vector<Group> groupsFor(const LevelDocument& document) {
    std::vector<Group> strokes;
    for (size_t i = 0; i < document.authored.paths.size(); ++i) {
        const auto& path = document.authored.paths[i];
        // The reference uses 8 m per side, covering a 5 m candidate reach and the splayed casting.
        strokes.push_back(
            {path.points.front().x - 8, path.points.back().x + 8, settingsFor(document, path.id).rear, {i}});
    }
    std::sort(strokes.begin(), strokes.end(), [](const Group& a, const Group& b) {
        return std::tie(a.rear, a.left) < std::tie(b.rear, b.left);
    });
    std::vector<Group> groups;
    for (auto& stroke : strokes) {
        if (groups.empty() || stroke.rear != groups.back().rear || stroke.left > groups.back().right) {
            groups.push_back(std::move(stroke));
        } else {
            auto& last = groups.back();
            last.right = std::max(last.right, stroke.right);
            last.members.push_back(stroke.members.front());
        }
    }
    return groups;
}
void addBedMounts(const FoundationBed& bed, std::span<const std::pair<double, double>> spans,
                  std::set<Id>& used, std::vector<Mount>& mounts) {
    // Only authored bearing beds qualify. Sample their stable lattice where a deck could use a mount.
    const double width = bed.right - bed.left;
    if (width < 5) {
        return;
    }
    const int count = int(std::ceil((width - 5) / 8)) + 1;
    const double step = count == 1 ? 1 : (width - 5) / (count - 1),
                 start = count == 1 ? (bed.left + bed.right) / 2 : bed.left + 2.5;
    for (const auto& [left, right] : spans) {
        // Clamp in binary64 before converting the index: a bed just over 5 m wide can have a tiny step.
        const int first = int(std::clamp(std::ceil((left - start) / step), 0., double(count)));
        const int last =
            int(std::clamp(std::floor((right - start) / step), -1., double(std::min(count - 1, first + 80))));
        for (int i = first; i <= last; ++i) {
            const auto id = compositeId({u"dosjed", bed.id, std::int64_t(i)});
            if (used.insert(id).second) {
                mounts.push_back({id, {start + i * step, bed.top}});
            }
        }
    }
}
std::vector<Mount> physicalMounts(const LevelDocument& doc, bool includeRegions = false) {
    auto mounts = doc.authored.anchors;
    mounts.insert(mounts.end(), doc.moduleMounts().begin(), doc.moduleMounts().end());
    if (doc.beds.empty()) {
        return mounts;
    }

    // A serialized owner anywhere in the level can already occupy a proposed station ID.
    // Derive the site lattice once in reference traversal order, then filter it by island reach.
    std::set<Id> used;
    for (const auto& m : mounts) {
        used.insert(m.id);
    }
    for (const auto& path : doc.authored.paths) {
        used.insert(path.id);
    }
    for (const auto& reservation : doc.authored.reservations) {
        used.insert(reservation.id);
    }
    // The reference survey sorts confirmed beds by UTF-16 owner before assigning candidate order.
    std::vector<const FoundationBed*> beds;
    for (const auto& bed : doc.beds) {
        beds.push_back(&bed);
    }
    std::sort(beds.begin(), beds.end(), [](auto a, auto b) { return a->id < b->id; });
    std::vector<std::pair<double, double>> spans;
    for (const auto& path : doc.authored.paths) {
        if (path.points.back().x - path.points.front().x <= 100)
            spans.emplace_back(path.points.front().x - 5, path.points.back().x + 5);
    }
    if (includeRegions)
        for (const auto& region : doc.regions)
            spans.emplace_back(region.bounds.left - .5, region.bounds.right + .5);
    for (const auto* bed : beds) {
        addBedMounts(*bed, spans, used, mounts);
    }
    return mounts;
}
ConstructionIslands::Assembly dependencies(const LevelDocument& doc, Group& group,
                                           std::span<const Mount> mounts) {
    ConstructionIslands::Assembly entry;
    auto& input = entry.input;
    input.seed = doc.authored.seed;
    std::map<Id, std::uint32_t> overrides;
    std::sort(group.members.begin(), group.members.end());
    for (auto index : group.members) {
        const auto& path = doc.authored.paths[index];
        const auto& settings = settingsFor(doc, path.id);
        input.paths.push_back({path.id, rounded(path, settings.roundingM)});
        if (!settings.requiredAnchor.empty()) {
            entry.required[path.id] = settings.requiredAnchor;
        }
        auto seed = settings.variant;
        if (!seed && settings.seed &&
            *settings.seed != localSeed(input.seed, {path.id, u"terrain"}) % 1000000) {
            seed = settings.seed;
        }
        if (seed) {
            overrides[path.id] = *seed;
        }
    }
    if (!overrides.empty()) {
        Id key = u"[";
        for (const auto& [id, seed] : overrides) {
            if (key.size() > 1) {
                key += u',';
            }
            key += compositeId({id, std::int64_t(seed)});
        }
        key += u']';
        input.seed = localSeed(input.seed, {key});
    }
    auto accept = [&](const Mount& mount) {
        if (mount.position.x < group.left || mount.position.x > group.right) {
            return;
        }
        if (std::any_of(input.paths.begin(), input.paths.end(), [&](const auto& path) {
                return mount.position.x >= path.points.front().x - 5 &&
                       mount.position.x <= path.points.back().x + 5;
            })) {
            input.anchors.push_back(mount);
        }
    };
    for (const auto& mount : mounts) {
        accept(mount);
    }
    for (const auto& r : doc.authored.reservations) {
        auto layer = doc.reservationLayers.find(r.id);
        if (layer != doc.reservationLayers.end() && layer->second != "gameplay" &&
            !(group.rear && (layer->second == "background" || layer->second == "background-architecture"))) {
            continue;
        }
        if (r.bounds.right >= group.left && r.bounds.left <= group.right) {
            input.reservations.push_back(r);
        }
    }
    return entry;
}
Structure build(const ConstructionIslands::Assembly& entry, UpdateStats& stats) {
    auto input = entry.input;
    std::map<Id, std::string> drafts;
    const bool over = input.paths.size() > 80 || input.reservations.size() > 80 || input.anchors.size() > 80;
    // Rounding may produce a profile outside the protected generator budget. Keep its authored intent.
    std::erase_if(input.paths, [&](const Path& path) {
        if (over) {
            drafts[path.id] = "organic-budget";
            return true;
        }
        if (outsideProfileBudget(path.points) ||
            std::adjacent_find(path.points.begin(), path.points.end(), [](auto a, auto b) {
                return b.x - a.x < minimumPointSpacingM;
            }) != path.points.end()) {
            drafts[path.id] = "organic-range";
            return true;
        }
        return false;
    });
    if (over) {
        input.anchors.clear();
        input.reservations.clear();
    }
    Structure world;
    for (;;) {
        Timings times;
        world = generate(input, &times);
        stats.unionMs += times.unionMs;
        // Removing a path that misses a pinned bearing can change the remaining choices. Retry to closure.
        bool retry = false;
        for (const auto& d : world.decisions) {
            auto pin = entry.required.find(d.pathId);
            if (pin != entry.required.end() &&
                std::find(d.anchors.begin(), d.anchors.end(), pin->second) == d.anchors.end()) {
                drafts[d.pathId] = "missing-anchor";
                retry = true;
            }
        }
        if (!retry) {
            break;
        }
        std::erase_if(input.paths, [&](const auto& p) { return drafts.contains(p.id); });
    }
    for (const auto& path : entry.input.paths) {
        if (drafts.contains(path.id)) {
            world.gameplay.push_back(path);
            world.decisions.push_back({path.id, drafts.at(path.id), {}});
        }
    }
    return world;
}
// Spatially independent room footprints retain separate immutable plans. Include overlapping
// depth planes because a window can look into another built room. Selection and camera never enter a key.
auto organizeSites(const LevelDocument& doc, const std::map<Id, ConstructionIslands::Assembly>& structures,
                   const std::map<Id, architecture::Assembly>& previous, architecture::Timings& timings) {
    std::map<Id, architecture::Assembly> result;
    if (!doc.hasArchitecture() || doc.regions.empty())
        return result;
    const auto mounts = physicalMounts(doc, true);
    std::vector<architecture::Region> sorted = doc.regions;
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return std::tie(a.bounds.left, a.id) < std::tie(b.bounds.left, b.id);
    });
    for (size_t first = 0; first < sorted.size();) {
        size_t end = first + 1;
        const double left = sorted[first].bounds.left - 8;
        double right = sorted[first].bounds.right + 8;
        while (end < sorted.size() && sorted[end].bounds.left - 8 <= right) {
            right = std::max(right, sorted[end].bounds.right + 8);
            ++end;
        }
        architecture::Site site;
        site.seed = doc.authored.seed;
        site.regions.assign(sorted.begin() + first, sorted.begin() + end);
        std::set<Id> owners;
        for (const auto& r : site.regions)
            owners.insert(r.id);
        for (const auto& m : mounts)
            if (m.position.x >= left && m.position.x <= right)
                site.mounts.push_back(m);
        for (const auto& [id, a] : structures) {
            if (settingsFor(doc, id).rear)
                continue;
            for (const auto& p : a.world->gameplay) {
                if (p.points.back().x < left || p.points.front().x > right)
                    continue;
                if (std::any_of(site.regions.begin(), site.regions.end(),
                                [](const auto& r) { return r.snap; })) {
                    site.fitSurfaces.push_back(p);
                }
                auto d = std::find_if(a.world->decisions.begin(), a.world->decisions.end(),
                                      [&](const auto& v) { return v.pathId == p.id; });
                if (d != a.world->decisions.end() && d->rejection.empty()) {
                    site.routes.push_back({p, d->anchors});
                    site.seed = a.input.seed;
                }
            }
        }
        for (const auto& r : doc.authored.reservations) {
            auto layer = doc.reservationLayers.find(r.id);
            if (layer != doc.reservationLayers.end() && layer->second.starts_with("background") &&
                r.bounds.right >= left && r.bounds.left <= right)
                site.barriers.push_back(r);
        }
        for (const auto& [key, role] : doc.fieldCorrections) {
            auto field = nlohmann::json::parse(idText(key), nullptr, false);
            if (!field.is_array() || field.empty() || !field[0].is_string())
                continue;
            auto host = nlohmann::json::parse(field[0].get<std::string>(), nullptr, false);
            if (host.is_array() && !host.empty() && host[0].is_string() &&
                std::any_of(owners.begin(), owners.end(),
                            [&](const Id& id) { return host[0] == idText(id); }))
                site.fields.emplace(key, role);
        }
        const Id id = *owners.begin();
        auto old = previous.find(id);
        if (old != previous.end() && old->second.input == site) {
            result.emplace(id, old->second);
            ++timings.reused;
        } else {
            result.emplace(id, architecture::organize(
                                   std::move(site), old == previous.end() ? nullptr : &old->second, timings));
            ++timings.generated;
        }
        first = end;
    }
    return result;
}
} // namespace
UpdateStats ConstructionIslands::update(const LevelDocument& document) {
    auto start = Clock::now();
    document.validate();
    auto groups = groupsFor(document);
    const auto mounts = physicalMounts(document);
    std::map<organic::Id, Assembly> next;
    UpdateStats stats;
    for (auto& group : groups) {
        auto entry = dependencies(document, group, mounts);
        const auto id = entry.input.paths.front().id;
        const auto old = entries.find(id);
        if (old != entries.end() && old->second.input == entry.input &&
            old->second.required == entry.required) {
            entry.world = old->second.world;
            ++stats.reused;
        } else {
            const auto generationStart = Clock::now();
            entry.world = std::make_shared<organic::Structure>(build(entry, stats));
            stats.generationMs += milliseconds(generationStart);
            ++stats.generated;
        }
        next.emplace(id, std::move(entry));
    }
    stats.dependencyMs = milliseconds(start) - stats.generationMs;
    auto nextSites = organizeSites(document, next, sites, stats.architecture);
    // Occupancy is a union across sites. One long route may pass through several independent volumes.
    std::set<Id> occupied;
    for (const auto& [key, site] : nextSites)
        occupied.insert(site.plan->occupiedRoutes.begin(), site.plan->occupiedRoutes.end());
    std::vector<architecture::Decision> exposed;
    if (document.hasArchitecture())
        for (const auto& [key, a] : next)
            if (!settingsFor(document, key).rear) {
                for (const auto& path : a.world->gameplay)
                    if (!occupied.contains(path.id) && std::find(a.world->built.begin(), a.world->built.end(),
                                                                 path.id) != a.world->built.end()) {
                        auto [hi, lo] = std::minmax_element(path.points.begin(), path.points.end(),
                                                            [](auto p, auto q) { return p.y < q.y; });
                        exposed.push_back(
                            {path.id,
                             "open-sky",
                             {path.points.front().x, path.points.back().x, hi->y - 1.75, lo->y}});
                    }
            }
    open.swap(exposed);
    sites.swap(nextSites);
    entries.swap(next);
    stats.generationMs -= stats.unionMs;
    return stats;
}
} // namespace riot
