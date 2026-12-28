#include "atlas/rhizome/scene.hpp"
#include <algorithm>
#include <set>

namespace atlas::rhizome {
rz::Instance Scene::add(NamedShape shape, const rz::Placement& where) {
    const auto instance = surfaces.add(std::move(shape.shape), where);
    things.push_back({std::move(shape.name), instance, std::move(shape.platforms), std::move(shape.spaces)});
    return instance;
}
bool Space::holds(Vec3 at) const {
    if (line.empty()) {
        return at.x >= bounds.left && at.x <= bounds.right && at.y >= bounds.top && at.y <= bounds.bottom;
    }
    for (std::size_t k = 0; k + 1 < line.size(); ++k) {
        const prkos::math::Vec2 a{line[k].x, line[k].y}, way{line[k + 1].x - a.x, line[k + 1].y - a.y},
            to{at.x - a.x, at.y - a.y};
        const double share =
            std::clamp(prkos::math::dot(to, way) / std::max(prkos::math::dot(way, way), 1e-12), 0., 1.);
        if (prkos::math::length(to - way * share) <= reachM) {
            return true;
        }
    }
    return false;
}
bool Scene::Thing::ofPlatform(const rz::Region& region) const {
    return std::ranges::find(platforms, region.owner) != platforms.end();
}
rz::Instance Scene::find(std::string_view name) const {
    const auto found = std::ranges::find(things, name, &Thing::name);
    return found == things.end() ? rz::Instance{} : found->instance;
}
std::string Scene::nameOf(rz::Instance instance) const {
    const auto found = std::ranges::find(things, instance, &Thing::instance);
    return found == things.end() ? "?" : found->name;
}
std::string Scene::describe(rz::Instance instance, std::uint32_t patch) const {
    const auto found = std::ranges::find(things, instance, &Thing::instance);
    if (found == things.end() || !surfaces.valid(instance)) {
        return "?";
    }
    const auto& shape = surfaces.shape(instance);
    const auto& region = shape.regions[shape.patches[patch].region];
    std::string what(rz::nameOf(shape.patches[patch].role));
    if (found->ofPlatform(region)) {
        what += " of the platform ";
        for (const auto c : region.owner) {
            what += c < 128 ? char(c) : '?';
        }
        return what + " in " + found->name;
    }
    return what + " of " + found->name;
}
std::string Scene::roomAt(rz::Instance instance, Vec3 at) const {
    const auto thing = std::ranges::find(things, instance, &Thing::instance);
    if (thing == things.end()) {
        return "";
    }
    const auto space = std::ranges::find_if(thing->spaces, [&](const Space& s) { return s.holds(at); });
    return space == thing->spaces.end() ? "" : space->id;
}
std::string Scene::roomAt(const rz::SurfaceRef& at) const {
    const auto here = evaluate(surfaces, at);
    // A little before the surface: a floor lies on the edge of its room.
    for (const double before : {.1, 0., -.1}) {
        if (auto room = roomAt(at.instance, here.at + here.normal * before); !room.empty()) {
            return room;
        }
    }
    const auto& shape = surfaces.shape(at.instance);
    const auto& owner = shape.regions[shape.patches[at.patch].region].owner;
    std::string name;
    for (const auto c : owner) {
        name += c < 128 ? char(c) : '?';
    }
    return name.empty() ? nameOf(at.instance) : name;
}
const Anchor* Scene::anchor(std::string_view name) const {
    const auto found = anchors.find(name);
    return found == anchors.end() ? nullptr : &found->second;
}
std::optional<rz::SurfaceRef> Scene::near(Vec3 at, double reachM, std::string_view name) const {
    std::optional<rz::SurfaceRef> best;
    double nearest = reachM;
    for (const auto& thing : things) {
        if (!surfaces.valid(thing.instance) || (!name.empty() && thing.name != name)) {
            continue;
        }
        const auto found = rz::projectAny(surfaces.shape(thing.instance),
                                          surfaces.placement(thing.instance).toLocal(at), nearest);
        if (found.found && found.distanceM <= nearest) {
            nearest = found.distanceM;
            best = rz::SurfaceRef{thing.instance, found.patch, found.cursor, found.uv};
        }
    }
    return best;
}
rz::Evaluation Scene::inLevel(const rz::SurfaceRef& at) const {
    auto here = evaluate(surfaces, at);
    if (here.valid) {
        const auto& where = surfaces.placement(at.instance);
        here.at = where.toLevel(here.at);
        here.normal = where.turned(here.normal);
        here.du = where.turned(here.du);
        here.dv = where.turned(here.dv);
    }
    return here;
}
std::size_t Scene::bytes() const {
    std::set<const rz::Shape*> counted;
    std::size_t sum = 0;
    for (const auto& thing : things) {
        if (surfaces.valid(thing.instance) && counted.insert(&surfaces.shape(thing.instance)).second) {
            sum += surfaces.shape(thing.instance).report.bytes;
        }
    }
    return sum;
}
} // namespace atlas::rhizome
