// Lamps cast into buildings (prkos/procgen/lightFixtures).
//
//     light_fixture_tests reference <reference-plans.json>   the plans of the reference, to a thousandth
//     light_fixture_tests ranges                              every number of mounts, balloons and contacts
//     light_fixture_tests obstacles                           ways round what is blocked, and no way
//     light_fixture_tests recipes                             what a lamp may be, and who holds which balloon
//     light_fixture_tests rooms                               where mounts stand in a real room, and where
//     not light_fixture_tests surfaces                            what is cast, and that nothing else changes
#include "prkos/procgen/buildings/extrusion.hpp"
#include "prkos/procgen/lightFixtures/casting.hpp"
#include "prkos/procgen/lightFixtures/sockets.hpp"
#include "testing/require.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::lightFixtures;
using nlohmann::json;
using prkos::WorldPoint;
using prkos::testing::require;

constexpr double tolerance = .001;

/// A mount of the reference: 0 ceiling, 1 right wall, 2 floor, 3 left wall; how far along, in per cent.
PlanMount mountAt(int side, double percent, double width, double height) {
    const double x = width * percent / 100, y = height * percent / 100;
    switch (side) {
    case 0:
        return {{x, 0}, {0, 1}};
    case 1:
        return {{width, y}, {-1, 0}};
    case 2:
        return {{x, height}, {0, -1}};
    default:
        return {{0, y}, {1, 0}};
    }
}
PlanInput inputOf(const json& given) {
    PlanInput input;
    input.seed = given.at("seed").get<std::uint32_t>();
    const auto number = [&](const char* key) { return given.at(key).get<double>(); };
    input.shape = {.size = number("size"),
                   .shape = number("shape"),
                   .variation = number("variation"),
                   .length = number("length"),
                   .spread = number("spread"),
                   .bend = number("bend"),
                   .forkAt = number("forkAt"),
                   .thick = number("thick"),
                   .wrap = number("wrap"),
                   .gravity = number("gravity")};
    for (const auto& mount : given.at("mounts")) {
        input.mounts.push_back(
            mountAt(mount[0].get<int>(), mount[1].get<double>(), input.width, input.height));
    }
    const std::size_t mounts = input.mounts.size(), count = given.at("n").get<std::size_t>();
    const auto &counts = given.at("counts"), &links = given.at("links"), &moves = given.at("moves");
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t contacts = i < counts.size() ? counts[i].get<std::size_t>()
                                     : count == 1      ? mounts
                                                       : std::min<std::size_t>(2, mounts);
        PlanBalloon& balloon = input.balloons.emplace_back();
        for (std::size_t j = 0; j < contacts; ++j) {
            PlanContact contact{(i + j) % mounts, {}};
            if (i < links.size() && j < links[i].size()) {
                contact.mount = links[i][j].get<std::size_t>();
            }
            if (const auto key = std::to_string(i) + "-" + std::to_string(j); moves.contains(key)) {
                contact.move = {moves[key][0].get<double>(), moves[key][1].get<double>()};
            }
            balloon.contacts.push_back(contact);
        }
    }
    return input;
}
void same(WorldPoint got, const json& wanted, const std::string& what) {
    require(std::abs(got.x - wanted[0].get<double>()) <= tolerance &&
                std::abs(got.y - wanted[1].get<double>()) <= tolerance,
            what + " lies elsewhere");
}

void reference(const std::string& file) {
    std::ifstream stream(file);
    const json cases = json::parse(stream);
    std::size_t contacts = 0;
    for (const auto& each : cases) {
        const auto name = each.at("id").get<std::string>();
        const auto& wanted = each.at("expected");
        const LampPlan plan = planLamp(inputOf(each.at("input")));
        require(plan.problems.empty(), name + " can be built");
        require(plan.glass.size() == wanted.at("glass").size(), name + ": balloons");
        for (std::size_t i = 0; i < plan.glass.size(); ++i) {
            const Glass& glass = plan.glass[i];
            const auto& other = wanted["glass"][i];
            const auto what = name + ", balloon " + std::to_string(i);
            same(glass.center, other.at("center"), what);
            for (std::size_t k = 0; k < rimPoints; ++k) {
                same(glass.rim[k], other.at("rim")[k], what + ", its rim");
            }
            require(glass.contacts.size() == other.at("contacts").size(), what + ": contacts");
            for (std::size_t j = 0; j < glass.contacts.size(); ++j) {
                const auto& contact = other["contacts"][j];
                require(glass.contacts[j].mount == contact.at("source").get<std::size_t>() &&
                            glass.contacts[j].index == contact.at("index").get<std::size_t>(),
                        what + ": who holds it where");
                same(glass.contacts[j].point, contact.at("point"), what + ", a contact");
                same(glass.contacts[j].normal, contact.at("normal"), what + ", a contact's normal");
                ++contacts;
            }
        }
        require(plan.branches.size() == wanted.at("edges").size(), name + ": branches");
        for (std::size_t k = 0; k < plan.branches.size(); ++k) {
            const Branch& branch = plan.branches[k];
            const auto& other = wanted["edges"][k];
            const auto what = name + ", branch " + std::to_string(k);
            require(branch.mount == other.at("source").get<std::size_t>() &&
                        branch.rerouted == other.at("rerouted").get<bool>() &&
                        branch.tip.has_value() != other.at("tip").is_null() &&
                        (!branch.tip || *branch.tip == other["tip"].get<std::size_t>()),
                    what + ": from where to where");
            require(branch.points.size() == other.at("points").size() &&
                        branch.radii.size() == branch.points.size(),
                    what + ": points");
            for (std::size_t p = 0; p < branch.points.size(); ++p) {
                same(branch.points[p], other["points"][p], what);
                require(std::abs(branch.radii[p] - other.at("radii")[p].get<double>()) <= tolerance,
                        what + ": its width");
            }
        }
        require(plan.crossings.size() == wanted.at("intersections").size(), name + ": crossings");
        for (std::size_t k = 0; k < plan.crossings.size(); ++k) {
            same(plan.crossings[k].at, wanted["intersections"][k], name + ", a crossing");
        }
    }
    require(cases.size() == 12 && contacts == 69, "all of the reference is there");
}

double cross(WorldPoint a, WorldPoint b, WorldPoint c) {
    return (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
}
/// What holds for every plan, usable or not.
void sound(const LampPlan& plan, const PlanInput& input, const std::string& what) {
    require(plan.glass.size() == input.balloons.size(), what + ": every balloon is there");
    std::vector<GlassContact> tips;
    for (std::size_t i = 0; i < plan.glass.size(); ++i) {
        const auto& [center, radius, rim, contacts] = plan.glass[i];
        for (std::size_t k = 0; k < rimPoints; ++k) {
            require(std::isfinite(rim[k].x) && std::isfinite(rim[k].y), what + ": glass is somewhere");
            require(cross(rim[k], rim[(k + 1) % rimPoints], rim[(k + 2) % rimPoints]) >= -1e-6,
                    what + ": glass is round everywhere");
        }
        require(contacts.size() == input.balloons[i].contacts.size(), what + ": every contact is there");
        for (std::size_t j = 0; j < contacts.size(); ++j) {
            require(contacts[j].mount == input.balloons[i].contacts[j].mount, what + ": and held as told");
            tips.push_back(contacts[j]);
        }
    }
    std::vector<bool> reached(tips.size());
    for (const auto& branch : plan.branches) {
        require(branch.points.size() >= 2 && branch.radii.size() == branch.points.size(),
                what + ": a branch has a length");
        require(std::ranges::all_of(branch.radii, [](double r) { return std::isfinite(r) && r > 0; }),
                what + ": and a width");
        if (branch.tip) {
            const auto& tip = tips.at(*branch.tip);
            const auto end = branch.points.back();
            require(!reached[*branch.tip] && branch.mount == tip.mount &&
                        std::hypot(end.x - tip.point.x, end.y - tip.point.y) < 1e-6,
                    what + ": a branch ends at its contact");
            reached[*branch.tip] = true;
        }
    }
    require(std::ranges::all_of(reached, [](bool yes) { return yes; }),
            what + ": no contact hangs in the air");
    require(plan.seats.size() == 2 * tips.size(), what + ": every contact has its seat");
}

void ranges() {
    std::size_t lamps = 0, usable = 0, ordinary = 0, ordinaryUsable = 0;
    double longest = 0, all = 0;
    for (std::size_t mounts = 1; mounts <= mostMounts; ++mounts) {
        for (std::size_t balloons = 1; balloons <= mostBalloons; ++balloons) {
            for (std::size_t contacts = 1; contacts <= mostContacts; ++contacts) {
                for (const double level : {0., 50., 100.}) {
                    // A lamp of half a metre a balloon in a room of 8.6 x 6.2 m, as the casting asks for it.
                    PlanInput input{.width = 690, .height = 500, .seed = std::uint32_t(lamps * 7 + 3)};
                    input.shape = {level, level, level, level, level, level, level, level, level, level};
                    input.longestGlass = 40;
                    input.flare = 0;
                    const std::array<PlanMount, mostMounts> places{
                        mountAt(3, 54, 690, 500), mountAt(0, 50, 690, 500), mountAt(1, 40, 690, 500),
                        mountAt(2, 35, 690, 500)};
                    input.mounts.assign(places.begin(), places.begin() + std::ptrdiff_t(mounts));
                    for (std::size_t i = 0; i < balloons; ++i) {
                        PlanBalloon& balloon = input.balloons.emplace_back();
                        for (std::size_t j = 0; j < contacts; ++j) {
                            balloon.contacts.push_back({(i + j) % mounts, {}});
                        }
                    }
                    const auto what = std::to_string(mounts) + " mounts, " + std::to_string(balloons) +
                                      " balloons, " + std::to_string(contacts) + " contacts at " +
                                      std::to_string(int(level));
                    const auto start = std::chrono::steady_clock::now();
                    const LampPlan plan = planLamp(input);
                    const double took =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                            .count();
                    longest = std::max(longest, took);
                    all += took;
                    sound(plan, input, what);
                    for (const auto& glass : plan.glass) {
                        for (std::size_t k = 0; k < rimPoints / 2; ++k) {
                            const auto a = glass.rim[k], b = glass.rim[k + rimPoints / 2];
                            require(std::hypot(a.x - b.x, a.y - b.y) < 40 + 1e-6,
                                    what + ": as large as told");
                        }
                    }
                    ++lamps;
                    usable += plan.problems.empty();
                    if (level == 50 && contacts <= 3 && balloons <= 6) {
                        ++ordinary;
                        ordinaryUsable += plan.problems.empty();
                    }
                }
            }
        }
    }
    std::printf("%zu lamps, %zu usable; of %zu ordinary ones %zu; %.2f ms the mean, %.2f ms the longest\n",
                lamps, usable, ordinary, ordinaryUsable, all / double(lamps), longest);
    require(ordinaryUsable * 10 >= ordinary * 9, "ordinary lamps can be built");
}

/// Whether a line passes through the inside of a convex ring.
bool passes(const Branch& branch, const prkos::Ring& ring) {
    for (std::size_t k = 1; k < branch.points.size(); ++k) {
        for (int step = 0; step <= 20; ++step) {
            const auto a = branch.points[k - 1], b = branch.points[k];
            const double t = step / 20.;
            if (prkos::insidePolygon({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}, ring)) {
                return true;
            }
        }
    }
    return false;
}

void obstacles() {
    PlanInput input{.width = 690, .height = 500, .seed = 5};
    input.longestGlass = 40;
    input.flare = 0;
    input.mounts = {mountAt(3, 60, 690, 500), mountAt(0, 70, 690, 500)};
    input.balloons = {{{{0, {}}, {1, {}}}}};
    const LampPlan open = planLamp(input);
    require(open.problems.empty(), "a lamp in a free room can be built");
    // A deck between the balloon and the left wall, across the branch's way.
    const auto way = open.branches.front().points[16];
    const prkos::Ring deck{{way.x - 50, way.y - 12},
                           {way.x + 50, way.y - 12},
                           {way.x + 50, way.y + 12},
                           {way.x - 50, way.y + 12}};
    require(passes(open.branches.front(), deck), "the deck lies in the way");
    input.blocked = {deck};
    const LampPlan round = planLamp(input);
    require(round.problems.empty(), "there is a way round a deck");
    require(std::ranges::none_of(round.branches, [&](const auto& b) { return passes(b, deck); }),
            "and every branch keeps clear of it");
    require(std::ranges::any_of(round.branches, &Branch::rerouted), "one of them by another way");
    sound(round, input, "round a deck");

    // A wall across the whole room: no way.
    input.blocked = {{{200, -10}, {230, -10}, {230, 510}, {200, 510}}};
    const LampPlan shut = planLamp(input);
    require(
        std::ranges::any_of(shut.problems, [](const auto& p) { return p.kind == PlanProblem::Kind::NoWay; }),
        "a wall across the room is told of");
    sound(shut, input, "behind a wall");

    // Ten balloons in a cupboard.
    PlanInput cupboard{.width = 90, .height = 90, .seed = 5};
    cupboard.mounts = {mountAt(0, 50, 90, 90)};
    cupboard.balloons.assign(10, {{{0, {}}}});
    cupboard.leastGlass = 20;
    const LampPlan tight = planLamp(cupboard);
    require(!tight.problems.empty(), "too many balloons for a small place are told of");
    sound(tight, cupboard, "in a cupboard");
}
// ---- in a real room

namespace buildings = prkos::buildings;
using prkos::Bounds;
using prkos::Id;

const buildings::Style style;
const prkos::Perspective view;

/// Two rooms side by side, one building.
std::vector<buildings::Room> twoRooms() {
    return {{.id = u"hall", .bounds = {0, 9, -6.5, 0}}, {.id = u"den", .bounds = {9, 15, -6.5, 0}}};
}
/// A lamp of the hall held by one mount.
Lamp heldBy(Side side, double at) {
    Lamp lamp{.id = u"lamp", .room = u"hall", .seed = 8245};
    lamp.mounts = {{u"m1", side, at}};
    lamp.balloons = {{u"b1", {{.id = u"c1"}, {.id = u"c2"}}}};
    lamp.supply = u"m1";
    return lamp;
}
/// One of the hall held by three walls and one of the den with three balloons.
std::vector<Lamp> twoLamps() {
    Lamp hall = heldBy(Side::Left, .45);
    hall.mounts.push_back({u"m2", Side::Ceiling, .45});
    hall.mounts.push_back({u"m3", Side::Floor, .3});
    hall.balloons = {{u"b1", {{.id = u"c1"}, {.id = u"c2"}, {.id = u"c3"}}}};
    Lamp den = heldBy(Side::Ceiling, .4);
    den.id = u"den-lamp";
    den.room = u"den";
    den.mounts.push_back({u"m2", Side::Right, .4});
    den.balloons = {{u"b1", {{.id = u"d1"}, {.id = u"d2"}, {.id = u"d3"}}},
                    {u"b2", {{.id = u"d4"}, {.id = u"d5"}}},
                    {u"b3", {{.id = u"d6"}, {.id = u"d7"}}}};
    return {hall, den};
}
bool has(const CastLamp& lamp, LampProblem::Kind kind, const Id& mount = {}) {
    return std::ranges::any_of(lamp.problems,
                               [&](const auto& p) { return p.kind == kind && p.mount == mount; });
}
/// How far a point is from the nearest cast wall.
double offWall(const buildings::Building& building, WorldPoint p) {
    double least = 1e300;
    for (const auto& part : building.section) {
        for (std::size_t k = 0; k < part.ring.size(); ++k) {
            const WorldPoint a = part.ring[k], b = part.ring[(k + 1) % part.ring.size()];
            const double x = b.x - a.x, y = b.y - a.y;
            const double t =
                std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / std::max(x * x + y * y, 1e-18), 0., 1.);
            least = std::min(least, std::hypot(a.x + x * t - p.x, a.y + y * t - p.y));
        }
    }
    return least;
}

void rooms() {
    const auto rooms = twoRooms();
    const auto built = buildings::generate(rooms, style);
    const auto cast = [&](const Lamp& lamp) {
        require(lamp.valid(), "the lamp is valid");
        return castLamps({&lamp, 1}, built, style, view).front();
    };
    // Every side, from corner to corner.
    for (const auto side : {Side::Left, Side::Right, Side::Ceiling, Side::Floor}) {
        for (const double at : {0., .05, .5, .95, 1.}) {
            const auto what = "side " + std::to_string(int(side)) + " at " + std::to_string(at);
            const CastLamp lamp = cast(heldBy(side, at));
            if (has(lamp, LampProblem::Kind::OnOpening,
                    u"m1")) { // the way between the two rooms, on the right
                require((side == Side::Right || (side == Side::Floor && at == 1)) && !lamp.surfaces,
                        what + ": only the partition has an opening");
                continue;
            }
            require(lamp.feet.size() == 1 && lamp.feet[0].stands && lamp.surfaces, what + ": stands");
            const auto& [foot, inward, stands] = lamp.feet[0];
            require(offWall(built[0], foot) < 1e-6, what + ": on the cast wall");
            const WorldPoint out[]{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}; // left, right, ceiling, floor
            const auto& wanted = out[std::size_t(side)];
            require(inward.x * wanted.x + inward.y * wanted.y > .6, what + ": looks into the room");
            require(std::ranges::all_of(lamp.plan.branches,
                                        [&](const auto& branch) {
                                            return !branch.root ||
                                                   std::hypot(branch.points.front().x - foot.x,
                                                              branch.points.front().y - foot.y) < .05;
                                        }),
                    what + ": the branches grow out of the foot");
        }
    }
    // Behind the characters and in front of the rear wall, whatever is asked for.
    for (const double before : {leastBeforeWallM, 1., mostBeforeWallM}) {
        for (const double size : {leastGlassM, .5, mostGlassM}) {
            Lamp lamp = heldBy(Side::Ceiling, .3);
            lamp.beforeWallM = before;
            lamp.glassM = size;
            const CastLamp made = cast(lamp);
            require(made.surfaces != nullptr, "it is cast at every size and depth");
            for (const auto* surface : {&made.surfaces->glass, &made.surfaces->metal}) {
                for (const auto& v : *surface) {
                    require(v.depth > view.gameplayDepthM() + .4, "characters pass in front of it");
                    require(v.depth < style.depthM + .02, "and it is in front of the rear wall");
                }
            }
        }
    }
    // Where it cannot be.
    Lamp lost = heldBy(Side::Left, .5);
    lost.room = u"gone";
    const CastLamp nowhere = cast(lost);
    require(has(nowhere, LampProblem::Kind::NoRoom) && !nowhere.building && !nowhere.surfaces,
            "a lamp without its room is told of");
    require(std::ranges::any_of(built[0].openings, [](const auto& cut) { return !cut.opening.closed; }),
            "the two rooms are joined");
    const CastLamp onDoor = cast(heldBy(Side::Right, .9));
    require(has(onDoor, LampProblem::Kind::OnOpening, u"m1") && !onDoor.surfaces && !onDoor.feet[0].stands,
            "a mount on a door is told of and nothing hangs in it");
    auto shallow = style;
    shallow.depthM = 2.5;
    const auto thin = buildings::generate(rooms, shallow);
    const Lamp plain = heldBy(Side::Ceiling, .5);
    require(has(castLamps({&plain, 1}, thin, shallow, view).front(), LampProblem::Kind::NoDepth),
            "a building too shallow for it is told of");
    // A tool finds the place it was pointed at.
    const auto& box = built[0].hollows[0].box;
    for (const auto side : {Side::Left, Side::Right, Side::Ceiling, Side::Floor}) {
        const auto place = placeNear(box, pointOf(box, side, .4));
        require(place.side == side && std::abs(place.at - .4) < 1e-9 && place.farM < 1e-9,
                "a place on a side is found again");
    }
}

void surfaces() {
    const auto rooms = twoRooms();
    auto built = buildings::generate(rooms, style);
    const auto bare = built;
    const auto bareMesh = buildings::extrude(built, style, view);
    auto lamps = twoLamps();
    const auto cast = castLamps(lamps, built, style, view);
    for (const auto& lamp : cast) {
        require(lamp.problems.empty(), "nothing is wrong with the two lamps");
        require(!lamp.glows.empty(), "they give light");
        require(!lamp.surfaces->wall.empty() && !lamp.surfaces->metal.empty() &&
                    !lamp.surfaces->glass.empty(),
                "each has a boss in the wall, metal and glass");
        for (const auto* surface : {&lamp.surfaces->wall, &lamp.surfaces->metal, &lamp.surfaces->glass}) {
            require(surface->size() % 3 == 0, "triangles");
            for (const auto& v : *surface) {
                const double size = std::hypot(v.normal[0], v.normal[1], v.normal[2]);
                require(std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.depth) &&
                            std::abs(size - 1) < 1e-3,
                        "finite corners with normals of length one");
            }
        }
        for (const auto& v : lamp.surfaces->wall) {
            require(offWall(built[*lamp.building], {v.x, v.y}) < .25, "a boss stays at its wall");
        }
    }
    require(cast[0].surfaces->glass.size() * 3 == cast[1].surfaces->glass.size(), "a body for every balloon");

    // The same again, and only what changed anew.
    const auto again = castLamps(lamps, built, style, view);
    require(*again[0].surfaces == *cast[0].surfaces && *again[1].surfaces == *cast[1].surfaces,
            "the same lamps give the same surfaces");
    lamps[0].light = {.on = false, .power = 0, .colour = {10, 20, 30}, .strength = 4};
    lamps[0].metal.colour = {1, 2, 3};
    lamps[0].glass.roughness = 1;
    lamps[0].supply = u"m3";
    lamps[1].seed = 7;
    const auto changed = castLamps(lamps, built, style, view, cast);
    require(changed[0].surfaces == cast[0].surfaces, "its looks, its light and its supply make nothing anew");
    require(!(*changed[1].surfaces == *cast[1].surfaces), "another seed makes another lamp");
    // Another lamp beside it, or one less, changes none.
    const auto alone = castLamps(std::span(lamps).last(1), built, style, view, changed);
    require(alone[0].surfaces == changed[1].surfaces, "a lamp does not depend on the lamps beside it");

    // For the eye only.
    hang(cast, built);
    require(built[0].fittings.size() == 2, "both hang in the one building");
    auto without = built;
    without[0].fittings.clear();
    require(without == bare, "everything else about the building stays as it was");
    const auto mesh = buildings::extrude(built, style, view);
    std::size_t metal = 0, glass = 0;
    std::vector<buildings::MeshVertex> rest;
    for (const auto& v : mesh.vertices) {
        metal += v.stuff == buildings::Stuff::Metal;
        glass += v.stuff == buildings::Stuff::Glass;
        require(v.stuff == buildings::Stuff::Cast || v.fitting < 2, "a lamp's triangles know their lamp");
        if (v.stuff == buildings::Stuff::Cast) {
            rest.push_back(v);
        }
    }
    require(metal > 0 && glass > 0, "the building is drawn with them");
    // The cast without the bosses is the bare building's, in its order.
    std::size_t k = 0;
    for (const auto& v : rest) {
        k += k < bareMesh.vertices.size() && v == bareMesh.vertices[k];
    }
    require(k == bareMesh.vertices.size(), "every triangle of the building is still there, in its order");
    hang({}, built);
    require(built[0].fittings.empty() && buildings::extrude(built, style, view).vertices == bareMesh.vertices,
            "taken down they leave nothing behind");
}

void sockets() {
    const auto rooms = twoRooms();
    const auto built = buildings::generate(rooms, style);
    const auto cast = [&](const Lamp& lamp) { return castLamps({&lamp, 1}, built, style, view).front(); };
    const auto named = [&](const Lamp& lamp) {
        std::map<std::string, Socket> all;
        for (const auto& socket : socketsOf(lamp, cast(lamp))) {
            require(std::abs(std::hypot(socket.normal.x, socket.normal.y) - 1) < 1e-6 &&
                        std::abs(socket.normal.x * socket.tangent.x + socket.normal.y * socket.tangent.y) <
                            1e-6,
                    socket.key + ": its directions");
            require(all.emplace(socket.key, socket).second, socket.key + ": a name for one place only");
        }
        return all;
    };
    // Every mount, contact and fork of a lamp, and where branches of two mounts meet.
    std::size_t meetings = 0;
    for (std::uint32_t seed = 1; seed <= 12; ++seed) {
        for (Lamp lamp : twoLamps()) {
            lamp.seed = seed;
            lamp.glassM = mostGlassM; // so large that branches of its mounts come in each other's way
            const CastLamp made = cast(lamp);
            const auto all = named(lamp);
            const auto forks =
                std::ranges::count_if(made.plan.branches, [](const auto& b) { return !b.tip; });
            std::size_t contacts = 0;
            for (const auto& balloon : lamp.balloons) {
                contacts += balloon.contacts.size();
            }
            require(all.size() ==
                        lamp.mounts.size() + contacts + std::size_t(forks) + made.plan.crossings.size(),
                    "every place has a socket");
            meetings += made.plan.crossings.size();
            for (const auto& [key, socket] : all) {
                require(!key.ends_with('>') && key.find(">&") == std::string::npos,
                        key + ": a branch is named by what it holds");
                require(socket.depthM == made.depthM, key + ": in the lamp's plane, behind the characters");
            }
        }
    }
    require(meetings > 0, "branches of two mounts met somewhere");

    // The order of the mounts means nothing to a name, nor does a balloon that was added.
    Lamp lamp = twoLamps()[1];
    for (std::size_t b = 0; b < lamp.balloons.size();
         ++b) { // held by hand, so that the order changes nothing
        for (std::size_t c = 0; c < lamp.balloons[b].contacts.size(); ++c) {
            lamp.balloons[b].contacts[c].mount = lamp.mounts[mountOf(lamp, b, c)].id;
        }
    }
    const auto before = named(lamp);
    Lamp turned = lamp;
    std::swap(turned.mounts[0], turned.mounts[1]);
    const auto after = named(turned);
    for (const char* key : {"mount/m1", "mount/m2"}) {
        require(before.contains(key) && after.contains(key) && before.at(key).at == after.at(key).at,
                std::string(key) + ": the same place in another order");
    }
    for (const auto& balloon : lamp.balloons) {
        for (const auto& contact : balloon.contacts) {
            require(after.contains("contact/" + prkos::idText(contact.id)), "every contact keeps its name");
        }
    }
    lamp.room = u"gone";
    require(named(lamp).empty(), "a lamp that is not cast has no places");

    // The supply: in the wall behind its mount, wherever that is.
    for (const auto side : {Side::Left, Side::Ceiling, Side::Floor, Side::Right}) {
        const Lamp held = heldBy(side, .4);
        const CastLamp made = cast(held);
        const auto port = powerPortOf(held, made, built, rooms[0]);
        require(port && port->resolved && port->id == "lamp/power_input" && port->host == u"hall" &&
                    port->mount == u"m1" && port->surface == side,
                "a lamp takes its power in behind its mount");
        const WorldPoint at{rooms[0].bounds.left + port->hostLocalM.x,
                            rooms[0].bounds.top + port->hostLocalM.y};
        require(offWall(built[0], at) > .05 && port->wallM > .1, "well inside the wall");
        const auto foot = made.feet[0];
        require(port->intoSolid.x * foot.inward.x + port->intoSolid.y * foot.inward.y < -.999,
                "away from the room");
        // Solid there: on the left of an even number of edges it would be air.
        bool solid = false;
        for (const auto& part : built[0].section) {
            solid ^= prkos::insidePolygon(at, part.ring);
        }
        require(solid, "where the wall is solid");
        // It moves with its room.
        auto moved = rooms;
        for (auto& room : moved) {
            room.bounds = {room.bounds.left + 40, room.bounds.right + 40, room.bounds.top,
                           room.bounds.bottom};
        }
        const auto there = buildings::generate(moved, style);
        const auto same =
            powerPortOf(held, castLamps({&held, 1}, there, style, view).front(), there, moved[0]);
        require(same && std::abs(same->hostLocalM.x - port->hostLocalM.x) < 1e-6 &&
                    std::abs(same->hostLocalM.y - port->hostLocalM.y) < 1e-6,
                "it stays where it is in its room");
    }
    Lamp two = twoLamps()[0];
    two.supply = u"m2";
    std::swap(two.mounts[0], two.mounts[1]);
    require(powerPortOf(two, cast(two), built, rooms[0])->mount == u"m2",
            "the supply stays with its mount in another order");
    const Lamp onDoor = heldBy(Side::Right, .9);
    require(!powerPortOf(onDoor, cast(onDoor), built, rooms[0]), "no wall, no supply");
}

void recipes() {
    Lamp lamp = twoLamps()[1];
    require(lamp.valid(), "a lamp of three balloons");
    require(mountOf(lamp, 0, 0) == 0 && mountOf(lamp, 0, 1) == 1 && mountOf(lamp, 1, 0) == 1 &&
                mountOf(lamp, 1, 1) == 0,
            "contacts take their mounts in turn");
    lamp.balloons[1].contacts[0].mount = u"m1";
    lamp.supply = u"m2";
    std::swap(lamp.mounts[0], lamp.mounts[1]);
    require(lamp.valid() && lamp.mounts[mountOf(lamp, 1, 0)].id == u"m1" && lamp.supply == u"m2",
            "what a hand decided stays with its mount when their order changes");
    const auto refused = [&](auto change, const char* what) {
        Lamp wrong = lamp;
        change(wrong);
        require(!wrong.valid(), what);
    };
    refused([](Lamp& l) { l.mounts.clear(); }, "no mount");
    refused([](Lamp& l) { l.mounts.assign(5, l.mounts[0]); }, "five mounts");
    refused([](Lamp& l) { l.mounts.erase(l.mounts.begin()); }, "a mount that holds the supply is gone");
    refused([](Lamp& l) { l.mounts[0].id = u"other"; }, "a contact names a mount that is gone");
    refused([](Lamp& l) { l.balloons[0].contacts.clear(); }, "a balloon nobody holds");
    refused([](Lamp& l) { l.balloons[0].contacts[0].id = l.balloons[1].contacts[0].id; }, "one name twice");
    refused([](Lamp& l) { l.mounts[0].at = std::nan(""); }, "a place that is no number");
    refused([](Lamp& l) { l.light.power = 1.01; }, "more than full power");
    refused([](Lamp& l) { l.shape.thick = -1; }, "a shape outside its range");
}
} // namespace

int main(int argc, char** argv) {
    const std::map<std::string, std::function<void()>> parts{
        {"reference", [&] { reference(argc > 2 ? argv[2] : ""); }},
        {"ranges", ranges},
        {"obstacles", obstacles},
        {"recipes", recipes},
        {"rooms", rooms},
        {"surfaces", surfaces},
        {"sockets", sockets}};
    const auto part = parts.find(argc > 1 ? argv[1] : "");
    if (part == parts.end()) {
        std::fputs(
            "Usage: light_fixture_tests reference <file>|ranges|obstacles|recipes|rooms|surfaces|sockets\n",
            stderr);
        return 2;
    }
    try {
        part->second();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
