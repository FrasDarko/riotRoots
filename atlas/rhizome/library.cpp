#include "atlas/rhizome/library.hpp"
#include "atlas/rhizome/levelScene.hpp"
#include "atlas/rhizome/probe.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/rhizome/buildingShape.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <set>

namespace atlas::rhizome {
namespace math = prkos::math;
using math::Vec2;
using rz::Closed;
using rz::Label;
using rz::none;
using rz::Point3;
using rz::Role;
using rz::ShapeBuilder;
namespace {
constexpr const char* greenhouseFile = "levels/examples/greenhouse.json";
constexpr const char* greenhouseRoom = "tall-house";

std::string textOf(const prkos::Id& id) {
    return {id.begin(), id.end()};
}
/// A rectangle from its corner along u and v; u x v points out of it.
std::uint32_t face(ShapeBuilder& b, Vec3 origin, Vec3 u, Vec3 v, double w, double h, const Label& label) {
    return b.plane({origin, u, v}, {{{0, 0}, {w, 0}, {w, h}, {0, h}}}, label);
}
constexpr Vec3 right{1, 0, 0}, left{-1, 0, 0}, up{0, -1, 0}, down{0, 1, 0}, back{0, 0, 1}, front{0, 0, -1};

/// A part of a cylinder along z from 0 to `depth`: from the angle `from` to `to`, where 0 lies under its axis
/// when it is hollow and over it when it is not, and a right angle on its right side.
rz::SweepPlan arc(Vec3 axis, double r, double depth, double from, double to, bool hollow) {
    rz::SweepPlan plan;
    plan.smooth = true;
    for (const double z : {depth, 0.}) { // this way round its normal points out
        plan.stations.push_back({Point3::of(axis + back * z),
                                 Point3::of(right),
                                 Point3::of(down),
                                 {float(r), float(r), float(r)},
                                 0});
    }
    constexpr int steps = 8;
    const double step = (to - from) / steps, slope = 4 * std::tan(step / 4);
    const double sign = hollow ? 1 : -1;
    for (int k = 0; k <= steps; ++k) {
        const double s = std::sin(from + k * step), c = std::cos(from + k * step);
        plan.knots.push_back({{float(s), 0, 0},
                              {float(sign * c), 0, 0},
                              {float(c * slope), 0, 0},
                              {float(-sign * s * slope), 0, 0}});
    }
    return plan;
}
/// A round bar along x; its radius goes from r0 to r1.
rz::SweepPlan bar(double length, int stations, double r0, double r1) {
    rz::SweepPlan plan;
    plan.tube = plan.smooth = true;
    for (int k = 0; k < stations; ++k) {
        const double share = double(k) / (stations - 1);
        const auto r = float(std::lerp(r0, r1, share));
        plan.stations.push_back(
            {Point3::of(right * (length * share)), Point3::of(down), Point3::of(back), {r, r, r}, 0});
    }
    constexpr int knots = 16;
    constexpr double step = 2 * std::numbers::pi / knots;
    const double slope = 4 * std::tan(step / 4);
    for (int k = 0; k < knots; ++k) {
        const double s = std::sin(-k * step), c = std::cos(-k * step);
        plan.knots.push_back(
            {{float(c), 0, 0}, {float(s), 0, 0}, {float(s * slope), 0, 0}, {float(-c * slope), 0, 0}});
    }
    return plan;
}
/// Two rooms 4 m wide with a partition between them, 3 m high and deep. In the opening a flap can hang from a
/// strip under the lintel, down to a strip on the floor.
std::shared_ptr<const rz::Shape> house(bool narrow) {
    ShapeBuilder b;
    const auto called = [](Role role, std::uint32_t number = 0) { return Label{role, u"house", 0, number}; };
    constexpr double tall = 3, deep = 3, lintel = 2.2, middle = 4.15;
    std::vector<std::uint32_t> rest;
    rest.push_back(face(b, {0, 0, deep}, up, front, tall, deep, called(Role::Wall)));
    rest.push_back(face(b, {8.3, 0, 0}, up, back, tall, deep, called(Role::Wall, 1)));
    rest.push_back(face(b, {0, -tall, deep}, right, front, 4, deep, called(Role::Ceiling)));
    rest.push_back(face(b, {4.3, -tall, deep}, right, front, 4, deep, called(Role::Ceiling, 1)));
    rest.push_back(face(b, {4, -lintel, 0}, up, back, tall - lintel, deep, called(Role::Wall, 2)));
    rest.push_back(face(b, {4.3, -lintel, deep}, up, front, tall - lintel, deep, called(Role::Wall, 3)));
    const auto strip = [&](double y, std::uint32_t number) {
        return std::array{face(b, {middle, y, 1}, up, back, .05, 1, called(Role::Panel, number)),
                          face(b, {middle, y, 2}, up, front, .05, 1, called(Role::Panel, number + 1))};
    };
    const auto hinge = strip(-lintel + .05, 0);
    std::uint32_t underA{}, underB{};
    if (narrow) { // the halves of the lintel meet nowhere but at the hinge
        underA = b.plane({{4, -lintel, deep}, right, front},
                         {{{0, 0}, {.1, 0}, {.1, 1}, {.15, 1}, {.15, 2}, {.1, 2}, {.1, 3}, {0, 3}}},
                         called(Role::Ceiling, 2));
        underB = b.plane({{middle, -lintel, deep}, right, front},
                         {{{.05, 0}, {.15, 0}, {.15, 3}, {.05, 3}, {.05, 2}, {0, 2}, {0, 1}, {.05, 1}}},
                         called(Role::Ceiling, 3));
        b.join(underA, 3, hinge[0], 1);
        b.join(underB, 5, hinge[1], 1);
        rest.push_back(face(b, {0, 0, 0}, right, back, 4, deep, called(Role::Floor)));
        rest.push_back(face(b, {4.3, 0, 0}, right, back, 4, deep, called(Role::Floor, 1)));
    } else {
        underA =
            b.plane({{4, -lintel, deep}, right, front},
                    {{{0, 0}, {.15, 0}, {.15, 1}, {.15, 2}, {.15, 3}, {0, 3}}}, called(Role::Ceiling, 2));
        underB = b.plane({{middle, -lintel, deep}, right, front},
                         {{{0, 0}, {.15, 0}, {.15, 3}, {0, 3}, {0, 2}, {0, 1}}}, called(Role::Ceiling, 3));
        b.join(underA, 2, hinge[0], 1);
        b.join(underB, 4, hinge[1], 1);
        const auto floorA = b.plane({{0, 0, 0}, right, back},
                                    {{{0, 0}, {middle, 0}, {middle, 1}, {middle, 2}, {middle, 3}, {0, 3}}},
                                    called(Role::Floor));
        const auto floorB =
            b.plane({{middle, 0, 0}, right, back},
                    {{{0, 0}, {middle, 0}, {middle, 3}, {0, 3}, {0, 2}, {0, 1}}}, called(Role::Floor, 1));
        const auto sill = strip(0, 2);
        b.join(floorA, 2, sill[0], 3);
        b.join(floorB, 4, sill[1], 3);
        b.join(sill[0], 0, sill[1], 2);
        b.join(sill[0], 2, sill[1], 0);
        rest.push_back(floorA);
        rest.push_back(floorB);
        rest.push_back(b.plane({{0, 0, deep}, right, up},
                               {{{0, 0},
                                 {middle, 0},
                                 {8.3, 0},
                                 {8.3, tall},
                                 {4.3, tall},
                                 {4.3, lintel},
                                 {middle, lintel},
                                 {4, lintel},
                                 {4, tall},
                                 {0, tall}}},
                               called(Role::Rear)));
    }
    b.join(hinge[0], 0, hinge[1], 2);
    b.join(hinge[0], 2, hinge[1], 0);
    rest.push_back(underA);
    rest.push_back(underB);
    b.joinCoincident(5e-4, rest);
    return b.finish();
}
/// Both sides of a leaf that hangs from (0, 0), 2.1 m long.
std::shared_ptr<const rz::Shape> flap() {
    ShapeBuilder b;
    const auto a = face(b, {0, 2.1, 1}, up, back, 2.1, 1, {Role::Panel, u"flap", 0, 0});
    const auto c = face(b, {0, 2.1, 2}, up, front, 2.1, 1, {Role::Panel, u"flap", 0, 1});
    b.join(a, 0, c, 2);
    b.join(a, 2, c, 0);
    return b.finish();
}
/// Floor, rear wall and ceiling of a corridor, open at both ends.
std::shared_ptr<const rz::Shape> piece(double length) {
    ShapeBuilder b;
    face(b, {0, 0, 0}, right, back, length, 3, {Role::Floor, u"piece"});
    face(b, {0, 0, 3}, right, up, length, 3, {Role::Rear, u"piece"});
    face(b, {0, -3, 3}, right, front, length, 3, {Role::Ceiling, u"piece"});
    b.joinCoincident();
    return b.finish();
}
} // namespace

std::span<const std::string_view> Library::ids() {
    static constexpr std::array<std::string_view, 7> all{"S0", "S1", "S2", "S2-narrow", "S3", "S4", "S5"};
    return all;
}

Library::Library(std::filesystem::path assets)
    : assets_(std::move(assets)), presets_(loadPresets(assets_ / "rhizome" / "presets.json")) {}

void Library::examine(std::shared_ptr<const Scene> current) {
    const std::lock_guard guard(lock_);
    if (current) {
        auto scene = std::make_shared<Scene>(*current);
        scene->anchors.clear();
        scene->missing.clear();
        const auto window = std::ranges::find_if(scene->things, [&](const Scene::Thing& thing) {
            const auto& patches = scene->surfaces.shape(thing.instance).patches;
            return std::ranges::any_of(patches, [](const auto& p) { return p.role == Role::Joint; });
        });
        if (window != scene->things.end()) {
            findAnchors(*scene, window->name);
        }
        current_ = std::move(scene);
    } else {
        current_.reset();
    }
}

std::shared_ptr<Scene> Library::make(std::string_view id) const {
    const std::lock_guard guard(lock_);
    if (id == "S1" && current_) {
        return std::make_shared<Scene>(*current_);
    }
    auto found = made_.find(id);
    if (found == made_.end()) {
        std::shared_ptr<Scene> scene;
        if (id == "S0") {
            scene = known();
        } else if (id == "S1") {
            scene = real();
        } else if (id == "S2" || id == "S2-narrow") {
            scene = rooms();
            if (id == "S2-narrow") {
                scene = std::make_shared<Scene>();
                scene->add({"house", house(true)});
                scene->add({"flap", flap()}, {{4.15, -2.15, 0}, 0});
                scene->anchors["west"] = {*scene->near({2, 0, 1.5}), right, "the floor of the first room"};
                scene->anchors["east"] = {*scene->near({6, 0, 1.5}), left, "the floor of the second"};
            }
        } else if (id == "S3") {
            scene = corridor();
        } else if (id == "S4") {
            scene = broken();
        } else if (id == "S5") {
            scene = endless();
        } else {
            throw CannotRun("there is no scene " + std::string(id));
        }
        scene->id = id;
        found = made_.emplace(std::string(id), std::move(scene)).first;
    }
    return std::make_shared<Scene>(*found->second);
}

std::shared_ptr<Scene> Library::known() const {
    auto scene = std::make_shared<Scene>();
    scene->title = "Known by formula";
    double y = 0;
    const auto put = [&](const char* name, ShapeBuilder& b, Vec3 anchor, Vec3 towards, const char* what) {
        const rz::Placement where{{0, y, 0}, 0};
        const auto it = scene->add({name, b.finish()}, where);
        const auto at = rz::projectAny(scene->surfaces.shape(it), anchor, .02);
        if (!at.found) {
            scene->missing.push_back(name);
        } else {
            scene->anchors[name] = {{it, at.patch, at.cursor, at.uv}, towards, what};
        }
        y += 60;
    };
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, up, 30, 12, {Role::Rear, u"wall"});
        put("wall", b, {3, -6, 0}, right, "a wall, 30 m by 12");
    }
    {
        ShapeBuilder b;
        b.plane({{0, 0, 0}, right, up},
                {{{0, 0}, {10, 0}, {10, 6}, {0, 6}}, {{4, 2}, {4, 4}, {6, 4}, {6, 2}}},
                {Role::Rear, u"holed"}, Closed::Glass);
        put("holed", b, {1, -3, 0}, right, "a wall with a hole of 2 m by 2");
    }
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, back, 6, 3, {Role::Floor, u"room"});
        face(b, {6, 0, 0}, up, back, 5, 3, {Role::Wall, u"room"});
        face(b, {6, -5, 0}, left, back, 6, 3, {Role::Ceiling, u"room"});
        b.joinCoincident();
        put("room", b, {5, 0, 1.5}, right, "a floor, a wall and a ceiling");
    }
    {
        ShapeBuilder b;
        const Label label{Role::Outside, u"block"};
        const auto named = [&](std::uint32_t n) { return Label{label.role, label.owner, 0, n}; };
        face(b, {0, -3, 0}, right, back, 3, 3, named(0));
        face(b, {3, 0, 3}, up, front, 3, 3, named(1));
        face(b, {0, 0, 0}, up, back, 3, 3, named(2));
        face(b, {0, 0, 0}, right, up, 3, 3, named(3));
        face(b, {3, 0, 3}, left, up, 3, 3, named(4));
        face(b, {0, 0, 3}, right, front, 3, 3, named(5));
        b.joinCoincident();
        put("block", b, {1, -3, 1.5}, right, "a cube of 3 m");
    }
    constexpr double r = .3, quarter = std::numbers::pi / 2;
    {
        // Low enough that one long step goes over all of it.
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, back, 4 - r, 3, {Role::Floor, u"cove"});
        b.sweep(arc({4 - r, -r, 0}, r, 3, 0, quarter, true), {Role::Wall, u"cove", 0, 1});
        face(b, {4, -r, 0}, up, back, 1, 3, {Role::Wall, u"cove"});
        b.sweep(arc({4 - r, -1 - r, 0}, r, 3, quarter, 2 * quarter, true), {Role::Wall, u"cove", 0, 2});
        face(b, {4 - r, -1 - 2 * r, 0}, left, back, 4 - r, 3, {Role::Ceiling, u"cove"});
        b.joinCoincident();
        put("cove", b, {3, 0, 1.5}, right, "a floor, a wall and a ceiling with coves of .3 m between them");
    }
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, back, 4 - r, 3, {Role::Outside, u"nose"});
        b.sweep(arc({4 - r, r, 0}, r, 3, 0, quarter, false), {Role::Outside, u"nose", 0, 1});
        face(b, {4, r, 0}, down, back, 1, 3, {Role::Outside, u"nose", 0, 2});
        b.sweep(arc({4 - r, 1 + r, 0}, r, 3, quarter, 2 * quarter, false), {Role::Outside, u"nose", 0, 3});
        face(b, {4 - r, 1 + 2 * r, 0}, left, back, 4 - r, 3, {Role::Outside, u"nose", 0, 4});
        b.joinCoincident();
        put("nose", b, {3, 0, 1.5}, right, "the end of a slab with edges rounded by .3 m");
    }
    {
        ShapeBuilder b;
        b.sweep(bar(30, 91, .06, .06), {Role::Rib, u"bar"});
        put("bar", b, {5, .06, 0}, right, "a round bar, 6 cm in radius");
    }
    {
        ShapeBuilder b;
        b.sweep(bar(12, 61, .04, .09), {Role::Rib, u"cone"});
        put("cone", b, {1, .044, 0}, right, "a bar that grows from 4 to 9 cm in radius");
    }
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, up, 80, 60, {Role::Rear, u"wide"});
        y += 20;
        put("wide", b, {40, -30, 0}, up, "a wall, 80 m by 60");
    }
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, up, 4, .35, {Role::Panel, u"blind"});
        put("blind", b, {.5, -.17, 0}, right, "a strip that ends");
    }
    return scene;
}

const Library::Cast& Library::greenhouse() const {
    if (!cast_) {
        auto cast = std::make_unique<Cast>();
        try {
            cast->document = prkos::LevelDocument::load(assets_ / greenhouseFile);
        } catch (const std::exception& e) {
            throw CannotRun(std::string("the greenhouse can not be read: ") + e.what());
        }
        const auto& document = cast->document;
        if (document.terrain) {
            cast->terrain = prkos::generateTerrain(*document.terrain, prkos::TerrainDetail::Full, nullptr,
                                                   document.perspective, document.contentBounds());
        }
        cast->buildings = prkos::castBuildings(document, cast->terrain);
        cast_ = std::move(cast);
    }
    return *cast_;
}
std::shared_ptr<Scene> Library::real() const {
    const auto& cast = greenhouse();
    auto scene = std::make_shared<Scene>();
    scene->title = "The greenhouse";
    scene->level = greenhouseFile;
    scene->rise = cast.document.perspective.rise;
    for (const auto& building : cast.buildings) {
        if (!building.rooms.empty()) {
            scene->add({textOf(building.rooms.front()), rz::shapeOf(building, cast.document.buildingStyle),
                        building.platforms});
        }
    }
    findAnchors(*scene, greenhouseRoom);
    return scene;
}
std::shared_ptr<const Reference> Library::reference(std::string_view building) const {
    const std::lock_guard guard(lock_);
    if (current_) {
        return {}; // the level's own cast is not kept
    }
    if (const auto found = references_.find(building); found != references_.end()) {
        return found->second;
    }
    const auto& cast = greenhouse();
    for (const auto& one : cast.buildings) {
        if (!one.rooms.empty() && textOf(one.rooms.front()) == building) {
            return references_
                .emplace(std::string(building), std::make_shared<Reference>(one, cast.document.buildingStyle,
                                                                            cast.document.perspective))
                .first->second;
        }
    }
    return {};
}
Library::Recast Library::recast(std::uint32_t seed, bool glazed) const {
    auto document = prkos::LevelDocument::load(assets_ / greenhouseFile);
    std::erase_if(document.buildingRooms, [](const auto& room) { return textOf(room.id) != greenhouseRoom; });
    document.buildingPlatforms.clear();
    document.buildingTunnels.clear();
    for (auto& room : document.buildingRooms) {
        for (auto& window : room.windows) {
            window.seed = seed;
            window.glazed = window.glazed || glazed;
        }
    }
    auto built = prkos::castBuildings(document, nullptr);
    if (built.empty()) {
        throw CannotRun("the greenhouse has no room " + std::string(greenhouseRoom));
    }
    Recast out;
    out.reference = std::make_shared<Reference>(built.front(), document.buildingStyle, document.perspective);
    out.shape = {greenhouseRoom, rz::shapeOf(built.front(), document.buildingStyle)};
    out.building = std::move(built.front());
    out.rise = document.perspective.rise;
    return out;
}
const prkos::buildings::Building* Library::cast(std::string_view building) const {
    const std::lock_guard guard(lock_);
    if (current_) {
        return nullptr;
    }
    for (const auto& one : greenhouse().buildings) {
        if (!one.rooms.empty() && textOf(one.rooms.front()) == building) {
            return &one;
        }
    }
    return nullptr;
}

std::shared_ptr<Scene> Library::rooms() const {
    auto scene = std::make_shared<Scene>();
    scene->title = "Two rooms with a flap between them";
    scene->add({"house", house(false)});
    scene->add({"flap", flap()}, {{4.15, -2.15, 0}, 0});
    // And two as the generator casts them, with the passage it proposes.
    std::vector<prkos::buildings::Room> plan(2);
    plan[0].id = u"west";
    plan[0].bounds = {.left = 0, .right = 8, .top = -5, .bottom = 0};
    plan[1].id = u"east";
    plan[1].bounds = {.left = 8, .right = 16, .top = -5, .bottom = 0};
    const auto built = prkos::buildings::generate(plan, {});
    if (!built.empty()) {
        scene->add({"cast rooms", rz::shapeOf(built.front(), {})}, {{40, 0, 0}, 0});
    }
    const auto name = [&](const char* anchor, Vec3 at, Vec3 towards, const char* what) {
        if (const auto found = scene->near(at, .3)) {
            scene->anchors[anchor] = {*found, towards, what};
        } else {
            scene->missing.push_back(anchor);
        }
    };
    name("west", {2, 0, 1.5}, right, "the floor of the first room");
    name("east", {6, 0, 1.5}, left, "the floor of the second");
    name("lintel", {4.05, -2.2, .5}, up, "under the lintel");
    name("cast west", {44, 0, 1.9}, right, "the floor of the first cast room");
    name("cast east", {52, 0, 1.9}, left, "the floor of the second cast room");
    return scene;
}
std::shared_ptr<Scene> Library::corridor() const {
    auto scene = std::make_shared<Scene>();
    scene->title = "Two pieces of a corridor";
    const auto shape = piece(6);
    const auto west = scene->add({"west", shape}), east = scene->add({"east", shape}, {{6, 0, 0}, 0});
    scene->anchors["west"] = {{west, 0, 0, {2, 1.5}}, right, "the floor of the first piece"};
    scene->anchors["east"] = {{east, 0, 0, {4, 1.5}}, left, "the floor of the second"};
    return scene;
}
std::shared_ptr<Scene> Library::broken() const {
    auto scene = std::make_shared<Scene>();
    scene->title = "What must not work";
    double y = 0;
    const auto put = [&](const char* name, ShapeBuilder& b) {
        const auto it = scene->add({name, b.finish()}, {{0, y, 0}, 0});
        y += 40;
        return it;
    };
    {
        ShapeBuilder b;
        face(b, {0, 0, 0}, right, up, 4, 3, {Role::Panel, u"near"});
        const auto it = put("near", b);
        scene->anchors["near"] = {{it, 0, 0, {1, 1.5}}, right, "a panel 3 cm before another"};
        ShapeBuilder c;
        face(c, {0, 0, 0}, right, up, 4, 3, {Role::Panel, u"behind"});
        const auto behind = scene->add({"behind", c.finish()}, {{0, 0, .03}, 0});
        scene->anchors["behind"] = {{behind, 0, 0, {1, 1.5}}, right, "the one behind it"};
    }
    {
        ShapeBuilder b;
        b.sweep(bar(6, 41, .002, .002), {Role::Rib, u"hair"});
        const auto it = put("hair", b);
        scene->anchors["hair"] = {{it, 0, 0, {5, 2}}, right, "a rib 4 mm thick"};
    }
    {
        ShapeBuilder b;
        b.sweep(bar(6, 41, .06, 0), {Role::Rib, u"point"});
        const auto it = put("point", b);
        scene->anchors["point"] = {{it, 0, 0, {5, 2}}, right, "a bar that runs out to nothing"};
    }
    {
        ShapeBuilder b;
        b.mesh({{{0, 0, 0}, {1, 0, 0}, {1, -1, 0}, {0, -1, 0}, {2, 0, 0}, {2, -1, 0}, {1, -1, 0}},
                {{0, 1, 2}, {0, 2, 3}, {1, 4, 5}, {1, 5, 2}, {2, 2, 6}}},
               {Role::Panel, u"torn"});
        const auto it = put("torn", b);
        scene->anchors["torn"] = {{it, 0, 0, {.3, .3}}, right, "a mesh with a triangle of no area"};
    }
    {
        ShapeBuilder b;
        const auto a = face(b, {0, 0, 0}, right, up, 2, 2, {Role::Panel, u"mispaired"});
        const auto c = face(b, {2.05, 0, 0}, right, up, 2, 2, {Role::Panel, u"mispaired", 0, 1});
        b.join(a, 1, c, 3);
        const auto it = put("mispaired", b);
        scene->anchors["mispaired"] = {{it, 0, 0, {1, 1}}, right, "joined to what lies 5 cm away"};
    }
    {
        // Three sides, 1 cm each, that lead round into each other.
        ShapeBuilder b;
        constexpr double w = .01;
        const double h = w * std::sqrt(3.) / 2;
        const std::array<Vec3, 3> corner{Vec3{0, 0, 0}, Vec3{0, 0, w}, Vec3{0, -h, w / 2}};
        for (std::uint32_t k = 0; k < 3; ++k) {
            const auto a = corner[k], c = corner[(k + 1) % 3];
            const auto along = math::normalized(c - a);
            // u x v out of the prism: along x its normal must turn away from the third corner.
            const auto other = corner[(k + 2) % 3] - a;
            const auto out = math::cross(right, along);
            if (math::dot(out, other) < 0) {
                b.plane({a, right, along}, {{{0, 0}, {3, 0}, {3, w}, {0, w}}}, {Role::Panel, u"loop", 0, k});
            } else {
                b.plane({a, along, right}, {{{0, 0}, {w, 0}, {w, 3}, {0, 3}}}, {Role::Panel, u"loop", 0, k});
            }
        }
        b.joinCoincident();
        const auto it = put("loop", b);
        const auto at = rz::projectAny(scene->surfaces.shape(it), {1.5, 0, w / 2}, .01);
        scene->anchors["loop"] = {{it, at.patch, at.cursor, at.uv}, back, "a prism 1 cm across"};
    }
    return scene;
}
std::shared_ptr<Scene> Library::endless() const {
    auto scene = std::make_shared<Scene>();
    scene->title = "A long row";
    const auto shape = piece(6);
    for (int k = 0; k < 60; ++k) {
        const auto it = scene->add({"piece " + std::to_string(k), shape}, {{6. * k, 0, 0}, 0});
        if (k == 0) {
            scene->anchors["row"] = {{it, 1, 0, {1, 1.5}}, right, "the rear wall of the first piece"};
        }
    }
    ShapeBuilder b;
    b.sweep(bar(1200, 1201, .06, .06), {Role::Rib, u"bar"});
    const auto it = scene->add({"bar", b.finish()}, {{0, 60, 0}, 0});
    scene->anchors["bar"] = {{it, 0, 0, {5, 2}}, right, "a bar 1.2 km long"};
    return scene;
}

std::uint64_t Library::geometryOf(const Scene& scene) {
    std::uint64_t hash = 1469598103934665603ull;
    const auto add = [&](const void* data, std::size_t bytes) {
        const auto* p = static_cast<const unsigned char*>(data);
        for (std::size_t k = 0; k < bytes; ++k) {
            hash = (hash ^ p[k]) * 1099511628211ull;
        }
    };
    for (const auto& thing : scene.things) {
        if (!scene.surfaces.valid(thing.instance)) {
            continue;
        }
        const auto& shape = scene.surfaces.shape(thing.instance);
        for (const auto& patch : shape.patches) {
            add(&patch.key, sizeof patch.key);
            add(&patch.low, sizeof patch.low);
            add(&patch.high, sizeof patch.high);
            add(&patch.borders, sizeof patch.borders);
        }
        for (const auto& border : shape.borders) {
            add(&border.twin, sizeof border.twin);
        }
    }
    return hash;
}

void findAnchors(Scene& scene, std::string_view building) {
    const auto it = scene.find(building);
    const auto name = [&](const char* anchor, std::optional<rz::SurfaceRef> at, Vec3 towards,
                          const char* what) {
        if (at) {
            scene.anchors[anchor] = {*at, towards, what};
        } else {
            scene.missing.push_back(anchor);
        }
    };
    if (!scene.surfaces.valid(it)) {
        for (const char* p : {"P0", "P1", "P2", "P3", "P4", "P5", "P6", "P7", "P8"}) {
            scene.missing.push_back(p);
        }
        return;
    }
    const auto& shape = scene.surfaces.shape(it);
    const auto& where = scene.surfaces.placement(it);
    const auto middleOf = [&](std::uint32_t p) {
        return (shape.patches[p].low.wide() + shape.patches[p].high.wide()) * .5;
    };
    const auto nextTo = [&](std::uint32_t p) {
        std::set<std::uint32_t> out;
        for (auto b = shape.patches[p].border; b < shape.patches[p].border + shape.patches[p].borders; ++b) {
            if (shape.borders[b].twin != none) {
                out.insert(shape.borders[shape.borders[b].twin].patch);
            }
        }
        return out;
    };
    // The middle of the window: that of all its ribs. The joint with a rib below it that lies nearest to it.
    Vec3 low{1e30, 1e30, 1e30}, high{-1e30, -1e30, -1e30};
    std::uint32_t longest = none;
    double length = 0;
    for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
        const auto& patch = shape.patches[p];
        if (patch.role != Role::Rib && patch.role != Role::Frame) {
            continue;
        }
        const auto l = patch.low.wide(), h = patch.high.wide();
        low = {std::min(low.x, l.x), std::min(low.y, l.y), std::min(low.z, l.z)};
        high = {std::max(high.x, h.x), std::max(high.y, h.y), std::max(high.z, h.z)};
        if (patch.role == Role::Rib && math::length(h - l) > length) {
            length = math::length(h - l);
            longest = p;
        }
    }
    const auto middle = (low + high) * .5;
    std::uint32_t joint = none, below = none, toLeft = none, toRight = none;
    double nearest = 1e30;
    for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
        const auto ends = nextTo(p);
        if (shape.patches[p].role != Role::Joint || ends.size() != 3 ||
            !std::ranges::all_of(ends, [&](auto e) { return shape.patches[e].role == Role::Rib; })) {
            continue;
        }
        const auto here = middleOf(p);
        std::uint32_t under = none;
        for (const auto e : ends) {
            const auto way = middleOf(e) - here;
            if (way.y > 2 * std::abs(way.x) && (under == none || way.y > middleOf(under).y - here.y)) {
                under = e;
            }
        }
        const double far = math::length(here - middle);
        if (under != none && far < nearest) {
            nearest = far;
            joint = p;
            below = under;
            toLeft = toRight = none;
            for (const auto e : ends) {
                if (e != under) {
                    auto& side = toLeft == none ? toLeft : toRight;
                    side = e;
                }
            }
            if (middleOf(toLeft).x > middleOf(toRight).x) {
                std::swap(toLeft, toRight);
            }
        }
    }
    const auto on = [&](std::uint32_t rib, double share, double lane) -> std::optional<rz::SurfaceRef> {
        if (rib == none) {
            return {};
        }
        const auto& sweep = shape.sweeps[shape.patches[rib].data];
        return rz::SurfaceRef{it, rib, 0, {sweep.steps() * share, sweep.lanes() * lane}};
    };
    // A lane of the rib that faces the viewer.
    const auto facing = [&](std::uint32_t rib, double share) -> std::optional<rz::SurfaceRef> {
        std::optional<rz::SurfaceRef> best;
        double most = 2;
        for (int k = 0; rib != none && k < 16; ++k) {
            const auto at = on(rib, share, (k + .5) / 16);
            const auto here = evaluate(scene.surfaces, *at);
            if (here.valid && here.normal.z < most) {
                most = here.normal.z;
                best = at;
            }
        }
        return best;
    };
    const auto wayOn = [&](std::uint32_t rib, std::uint32_t to) { // along a rib, to or from the joint
        const auto here = facing(rib, .5);
        if (!here || joint == none) {
            return Vec3{0, -1, 0};
        }
        const auto at = evaluate(scene.surfaces, *here);
        const auto wanted = middleOf(joint) - at.at;
        const auto along = math::normalized(at.du);
        return (math::dot(along, wanted) > 0) == (to == joint) ? along : along * -1.;
    };
    const auto wallAt = [&](Vec3 local, Role role) -> std::optional<rz::SurfaceRef> {
        for (double reach : {.1, .5, 1.5}) {
            const auto found = rz::projectAny(shape, local, reach);
            if (found.found && shape.patches[found.patch].role == role) {
                return rz::SurfaceRef{it, found.patch, found.cursor, found.uv};
            }
        }
        return {};
    };
    (void)where;
    const double face = shape.patches[none == joint ? 0 : joint].low.z;
    if (below != none) {
        // The parapet lies under the frame: go down from the foot of the rib until the rear wall is met.
        const auto foot = shape.patches[below].high.wide();
        std::optional<rz::SurfaceRef> parapet;
        for (double down = .3; !parapet && down < 2; down += .1) {
            parapet = wallAt({foot.x - .55, foot.y + down, low.z}, Role::Rear);
        }
        if (parapet) { // further in than the edge
            const auto here = evaluate(scene.surfaces, *parapet).at;
            if (const auto deeper = wallAt({here.x, here.y + .25, here.z}, Role::Rear)) {
                parapet = deeper;
            }
        }
        name("P0", parapet, {1, -.3, 0}, "the parapet under the middle joint, left of its lower rib");
        name("P1", facing(below, .5), wayOn(below, joint), "the rib under the joint, up");
        const auto& patch = shape.patches[below];
        const bool startsHigh = evaluate(shape, below, 0, {.01, 1}).at.y <
                                evaluate(shape, below, 0, {shape.sweeps[patch.data].steps() - .01, 1}).at.y;
        name("P2", facing(below, startsHigh ? .04 : .96), wayOn(below, joint), "just below the joint");
        name("P3", facing(toLeft, .5), wayOn(toLeft, none), "the left rib, away from the joint");
        name("P4", facing(toRight, .5), wayOn(toRight, none), "the right rib, away from the joint");
    } else {
        for (const char* p : {"P0", "P1", "P2", "P3", "P4"}) {
            scene.missing.push_back(p);
        }
    }
    (void)face;
    std::optional<rz::SurfaceRef> beam, across;
    for (double over = .2; !beam && over < 1.5; over += .05) {
        beam = wallAt({toLeft != none ? middleOf(toLeft).x - .5 : middle.x, low.y - over, low.z}, Role::Rear);
    }
    for (double over = .2; !across && over < 1.5; over += .05) {
        across = wallAt({middle.x + .25 * (high.x - low.x), low.y - over, low.z}, Role::Rear);
    }
    name("P5", beam, {0, -1, 0}, "above the window, over the left arm");
    name("P7", across, {0, -1, 0}, "above the window, on the other side");
    // The right side of the room under its rounded corner.
    std::optional<rz::SurfaceRef> column;
    for (std::uint32_t p = 0; p < shape.patches.size() && !column; ++p) {
        const auto& patch = shape.patches[p];
        if (patch.role == Role::Wall && patch.kind == rz::PatchKind::Sweep && patch.low.x > middle.x &&
            patch.high.y - patch.low.y > 2) {
            const auto found =
                rz::project(shape, p, {patch.high.x, patch.low.y * .55 + patch.high.y * .45, 1.9});
            if (found.found) {
                column = rz::SurfaceRef{it, p, found.cursor, found.uv};
            }
        }
    }
    name("P6", column, {0, -1, 0}, "the right wall under the rounded corner, up");
    name("P8", facing(longest, .3), wayOn(longest, none), "the longest rib, for winding round it");
}
} // namespace atlas::rhizome
