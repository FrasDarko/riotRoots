// Lamps cast into buildings (prkos/procgen/lightFixtures).
//
//     light_fixture_tests reference <reference-plans.json>   the plans of the reference, to a thousandth
//     light_fixture_tests ranges                              every number of mounts, balloons and contacts
//     light_fixture_tests obstacles                           ways round what is blocked, and no way
#include "prkos/procgen/lightFixtures/plan.hpp"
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
            same(plan.crossings[k], wanted["intersections"][k], name + ", a crossing");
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
} // namespace

int main(int argc, char** argv) {
    const std::map<std::string, std::function<void()>> parts{
        {"reference", [&] { reference(argc > 2 ? argv[2] : ""); }},
        {"ranges", ranges},
        {"obstacles", obstacles}};
    const auto part = parts.find(argc > 1 ? argv[1] : "");
    if (part == parts.end()) {
        std::fputs("Usage: light_fixture_tests reference <file>|ranges|obstacles\n", stderr);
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
