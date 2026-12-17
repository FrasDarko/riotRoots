#include "organization.hpp"
#include <set>

namespace prkos::architecture {
namespace {
bool bears(const Route& route, const Id& root) {
    return std::find(route.roots.begin(), route.roots.end(), root) != route.roots.end();
}
void landing(Entrance& contact, const Route& route, const Site& site) {
    const auto tip = contact.right ? route.path.points.front() : route.path.points.back();
    const Route* best = nullptr;
    double gap = .24;
    for (const auto& other : site.routes) {
        const auto& points = other.path.points;
        if (other.path.id == route.path.id || tip.x < points.front().x || tip.x > points.back().x ||
            !bears(other, contact.root)) {
            continue;
        }
        double offset = std::abs(tip.y - heightAt(points, tip.x));
        if (offset < gap || (offset == gap && (!best || other.path.id < best->path.id))) {
            best = &other;
            gap = offset;
        }
    }
    if (!best) {
        return;
    }
    auto l = std::max(best->path.points.front().x, route.path.points.front().x),
         r = std::min(best->path.points.back().x, route.path.points.back().x);
    if (r - l < .25) {
        return;
    }
    // The entire overlap must be a close landing. Checking only its tips could splice a high balcony.
    std::set<double> xs{l, r};
    for (auto p : {best, &route}) {
        for (auto q : p->path.points) {
            if (q.x > l && q.x < r) {
                xs.insert(q.x);
            }
        }
    }
    Ring upper, lower;
    for (double x : xs) {
        double a = heightAt(best->path.points, x), b = heightAt(route.path.points, x);
        if (std::abs(a - b) >= .75) {
            return;
        }
        upper.push_back({x, std::min(a, b)});
        lower.push_back({x, std::max(a, b)});
    }
    contact.receiver = best->path.id;
    contact.upperLap = std::move(upper);
    contact.lowerLap = std::move(lower);
}
} // namespace
void connectBuildings(Plan& plan, const Site& site) {
    for (const auto& route : site.routes) {
        struct Contact {
            Building* building;
            Entrance entrance;
        };
        std::vector<Contact> contacts;
        for (auto& b : plan.buildings) {
            for (bool right : {false, true}) {
                double x = right ? b.roof.back().x : b.roof.front().x;
                if (x <= route.path.points.front().x || x >= route.path.points.back().x) {
                    continue;
                }
                const auto y = heightAt(route.path.points, x);
                if (y <= heightAt(b.roof, x) + 1.75 || y > heightAt(b.floor, x)) {
                    continue;
                }
                const Mount* nearest = nullptr;
                for (const auto& root : b.roots) {
                    if (bears(route, root.id) &&
                        (!nearest || std::abs(root.position.x - x) < std::abs(nearest->position.x - x))) {
                        nearest = &root;
                    }
                }
                if (nearest) {
                    contacts.push_back({&b, {{}, route.path.id, nearest->id, {}, {x, y}, right, {}, {}}});
                }
            }
        }
        std::stable_sort(contacts.begin(), contacts.end(), [](const auto& a, const auto& b) {
            return a.entrance.point.x < b.entrance.point.x;
        });
        for (size_t i = 1; i < contacts.size(); ++i) {
            auto& a = contacts[i - 1];
            auto& b = contacts[i];
            if (a.building == b.building || !a.entrance.right || b.entrance.right) {
                continue;
            }
            // A physical receiver at each end is mandatory. A visually neighboring envelope is insufficient.
            auto key = compositeId({route.path.id, a.building->id, b.building->id});
            for (auto* end : {&a, &b}) {
                end->entrance.connection = key;
                landing(end->entrance, route, site);
                end->building->entrances.push_back(end->entrance);
            }
        }
    }
}
} // namespace prkos::architecture
