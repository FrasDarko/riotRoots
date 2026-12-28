#include "atlas/rhizome/scene.hpp"
#include <algorithm>
#include <set>

namespace atlas::rhizome {
rz::Instance Scene::add(NamedShape shape, const rz::Placement& where) {
    const auto instance = surfaces.add(std::move(shape.shape), where);
    things.push_back({std::move(shape.name), instance});
    return instance;
}
rz::Instance Scene::find(std::string_view name) const {
    const auto found = std::ranges::find(things, name, &Thing::name);
    return found == things.end() ? rz::Instance{} : found->instance;
}
std::string Scene::nameOf(rz::Instance instance) const {
    const auto found = std::ranges::find(things, instance, &Thing::instance);
    return found == things.end() ? "?" : found->name;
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
