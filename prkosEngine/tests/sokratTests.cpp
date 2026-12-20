// engine.sokrat.*: the decisions SOKRAT takes while a level plays, without a window or a GPU.
//
//     sokrat_tests <rule>
#include "prkos/sokrat/coverage.hpp"
#include "prkos/sokrat/foresight.hpp"
#include "prkos/sokrat/lightSteps.hpp"
#include "prkos/sokrat/samples.hpp"
#include "prkos/sokrat/workPlan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::sokrat;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/// The pieces and the rest of a cover are the wanted cells, each once, and each cell is taken by the first
/// source that reaches it.
void checkCover(const Cells& wanted, std::span<const Source> sources, const Cover& cover) {
    std::int64_t sum = 0;
    for (const Piece& piece : cover.pieces) {
        sum += piece.cells.area();
    }
    for (const Cells& rest : cover.rest) {
        sum += rest.area();
    }
    require(sum == wanted.area(), "The parts of a cover do not add up to what was wanted");
    for (int y = wanted.y0; y < wanted.y1; y++) {
        for (int x = wanted.x0; x < wanted.x1; x++) {
            const Cells cell{x, y, x + 1, y + 1};
            int times = 0, by = -1;
            for (const Piece& piece : cover.pieces) {
                if (!piece.cells.meet(cell).empty()) {
                    times++;
                    by = int(piece.id);
                }
            }
            for (const Cells& rest : cover.rest) {
                times += !rest.meet(cell).empty();
            }
            require(times == 1, "A cell is covered " + std::to_string(times) + " times");
            int first = -1;
            for (const Source& source : sources) {
                if (first < 0 && !source.cells.meet(cell).empty()) {
                    first = int(source.id);
                }
            }
            require(by == first, "A cell is not covered by the first source that reaches it");
        }
    }
}
void coverage() {
    Cover cover;
    coverFrom({0, 0, 8, 8}, {}, cover);
    require(cover.pieces.empty() && cover.rest == std::vector<Cells>{{0, 0, 8, 8}},
            "Without a source everything stays uncovered");
    const std::array<Source, 2> whole{{{{-8, -8, 16, 16}, 3}, {{0, 0, 8, 8}, 4}}};
    coverFrom({0, 0, 8, 8}, whole, cover);
    require(cover.rest.empty() && cover.pieces == std::vector<Piece>{{{0, 0, 8, 8}, 3}},
            "The first source that holds all of it covers it alone");
    coverFrom({4, 4, 4, 9}, whole, cover);
    require(cover.rest.empty() && cover.pieces.empty(), "Nothing wanted, nothing covered");
    // negative places, sources that overlap each other, touch the edge or miss it
    std::mt19937 random(7);
    const auto pick = [&](int from, int to) { return std::uniform_int_distribution(from, to)(random); };
    for (int round = 0; round < 400; round++) {
        const int x = pick(-20, 4), y = pick(-20, 4);
        const Cells wanted{x, y, x + pick(1, 12), y + pick(1, 12)};
        std::vector<Source> sources;
        for (int i = 0, n = pick(0, 7); i < n; i++) {
            const int sx = pick(-24, 14), sy = pick(-24, 14);
            sources.push_back({{sx, sy, sx + pick(0, 14), sy + pick(0, 14)}, std::uint32_t(i)});
        }
        coverFrom(wanted, sources, cover);
        checkCover(wanted, sources, cover);
    }
}

void samples() {
    Samples none;
    require(none.percentile(.99) == 0 && none.largest() == 0 && none.shareAbove(1) == 0,
            "No samples, no values");
    Samples s(100);
    for (int i = 130; i >= 1; i--) { // the last 30 come too late
        s.add(i);
    }
    require(s.count() == 100 && s.dropped() == 30, "A full store counts what it drops");
    require(s.percentile(0) == 31 && s.percentile(1) == 130 && s.largest() == 130, "The ends of the samples");
    require(s.percentile(.5) == 80 && s.percentile(.99) == 129, "The nearest rank of a percentile");
    require(std::abs(s.shareAbove(120) - .1) < 1e-12, "The share above a limit");
}

/// Whether a view holds a part of some cells after `t` seconds.
bool holds(const MovingView& view, const Cells& c, double t) {
    const auto e = view.after(t).edge;
    return e[0] < c.x1 && e[2] > c.x0 && e[1] < c.y1 && e[3] > c.y0;
}
void foresight() {
    const double never = std::numeric_limits<double>::infinity();
    const MovingView still{{0, 0, 6, 4}, {}};
    require(stayOf(still, {2, 1, 3, 2}).enters == 0 && stayOf(still, {2, 1, 3, 2}).leaves == never,
            "What a resting view holds stays");
    require(!stayOf(still, {6, 0, 7, 1}).ever() && !stayOf(still, {-1, 0, 0, 1}).ever(),
            "Touching an edge is not in view, and a resting view meets nothing new");
    const MovingView falls{{0, 0, 6, 4}, {0, 30, 0, 30}};
    const Stay below = stayOf(falls, {2, 10, 3, 11});
    require(std::abs(below.enters - 6. / 30) < 1e-12 && std::abs(below.leaves - 11. / 30) < 1e-12,
            "A falling view meets what is below when its bottom reaches it, until its top passes it");
    require(!stayOf(falls, {2, -3, 3, -1}).ever() && !stayOf(falls, {8, 10, 9, 11}).ever(),
            "It never meets what is above or beside it");
    const MovingView grows{{0, 0, 8, 4}, {-4, -2, 4, 2}};
    require(std::abs(stayOf(grows, {-3, 0, -2, 1}).enters - .5) < 1e-12 &&
                stayOf(grows, {-3, 0, -2, 1}).leaves == never,
            "A growing view meets what is round it and keeps it");
    // against a walk in small steps, with every edge at a speed of its own
    std::mt19937 random(11);
    const auto pick = [&](double from, double to) {
        return std::uniform_real_distribution(from, to)(random);
    };
    for (int round = 0; round < 300; round++) {
        const double x = pick(-9, 9), y = pick(-9, 9);
        MovingView view{{x, y, x + pick(6, 12), y + pick(6, 12)}, {}};
        const double dx = pick(-20, 20), dy = pick(-20, 20), grow = pick(-2, 4);
        view.speed = {dx - grow, dy - grow, dx + grow, dy + grow};
        const int cx = int(pick(-20, 20)), cy = int(pick(-20, 20));
        const Cells cells{cx, cy, cx + 1 + int(pick(0, 4)), cy + 1 + int(pick(0, 4))};
        const Stay stay = stayOf(view, cells);
        const double step = 1. / 512;
        for (double t = 0; t < 1; t += step) {
            const bool foreseen = t > stay.enters + 1e-9 && t < stay.leaves - 1e-9;
            const bool edge = std::abs(t - stay.enters) < 1e-6 || std::abs(t - stay.leaves) < 1e-6;
            // (at 0 the stay has begun for what is held)
            require(edge || t == 0 || foreseen == holds(view, cells, t),
                    "A stay is not when the view holds the place");
        }
    }
    Stay joined;
    joined.join({});
    require(!joined.ever(), "Nothing joined with nothing");
    joined.join({2, 3});
    joined.join({});
    joined.join({1, 1.5});
    require(joined.enters == 1 && joined.leaves == 3, "Joined stays reach from the first to the last");

    MovingSpeed speed(.1);
    std::array<double, 4> edge{0, 0, 6, 4};
    for (int i = 0; i < 120; i++) { // a second at 12 cells a second to the right, while the view grows
        speed.follow(edge, 1. / 120);
        edge[0] += 11. / 120;
        edge[2] += 13. / 120;
    }
    require(std::abs(speed.speed()[0] - 11) < .01 && std::abs(speed.speed()[2] - 13) < .01 &&
                speed.speed()[1] == 0,
            "The speed of each edge is measured");
    edge[0] += 50;
    edge[2] += 50;
    speed.follow(edge, 1. / 120);
    require(speed.speed() == std::array<double, 4>{}, "A jump says nothing about what comes");
    edge[0] += .1;
    edge[2] += .1;
    speed.follow(edge, 1. / 120);
    require(speed.speed()[0] > 0, "After a jump the speed is measured again");
    speed.follow(edge, 2);
    require(speed.speed()[0] == 0, "Nor does a pause");
}

void workPlan() {
    const double ever = std::numeric_limits<double>::infinity();
    const auto ids = [](const WorkPlan& plan) {
        std::vector<std::uint32_t> list;
        for (const Planned& p : plan.order) {
            list.push_back(p.id);
        }
        return list;
    };
    const std::array<double, 1> one{0};
    WorkPlan plan;
    planWork({}, one, plan);
    require(plan.order.empty() && plan.hopeless == 0, "No jobs, no plan");
    std::vector<Job> jobs{{.use = Use::View, .needed = .5, .until = ever, .cost = .1, .id = 1},
                          {.use = Use::View, .needed = 0, .until = ever, .cost = .1, .tie = 2, .id = 2},
                          {.use = Use::View, .needed = -3, .until = ever, .cost = .1, .tie = 1, .id = 3},
                          {.use = Use::Base, .needed = 9, .until = ever, .cost = .1, .id = 4},
                          {.use = Use::Around, .needed = 0, .until = ever, .cost = .1, .id = 5}};
    planWork(jobs, one, plan);
    require(ids(plan) == std::vector<std::uint32_t>{4, 3, 2, 1, 5},
            "The base first, then by the time of need, then what decides a tie; what is only around last");
    require(std::abs(plan.order[1].ready - .2) < 1e-12 && std::abs(plan.order[1].lateness() - .2) < 1e-12 &&
                plan.order[3].lateness() < 0,
            "When each will be ready, and how late that is");
    const std::array<double, 2> busy{.3, .05}; // two workers, one of them busy for longer
    planWork(std::span(jobs).first(3), busy, plan);
    require(std::abs(plan.order[0].ready - .15) < 1e-12 && std::abs(plan.order[1].ready - .25) < 1e-12 &&
                std::abs(plan.order[2].ready - .35) < 1e-12,
            "A job goes to the worker that is free first");
    // a fall past eight places, one after the other, on a worker that makes every third in time
    jobs.clear();
    for (std::uint32_t i = 0; i < 8; i++) {
        jobs.push_back({.use = Use::View, .needed = i * .04, .until = i * .04 + .11, .cost = .1, .id = i});
    }
    planWork(jobs, one, plan);
    for (const Planned& p : plan.order) {
        require(p.ready < jobs[p.id].until, "What is made is ready before its use is over");
    }
    require(ids(plan) == std::vector<std::uint32_t>{0, 3, 5} && plan.hopeless == 5,
            "Leaving out what would come too late leaves time for what would not");
    // casters get their share beside a view that never rests, and the order does not depend on the input's
    jobs.clear();
    for (std::uint32_t i = 0; i < 100; i++) {
        jobs.push_back({.use = i % 2 ? Use::Caster : Use::View, .until = ever, .cost = .01, .id = i});
    }
    planWork(jobs, one, plan);
    const auto order = ids(plan);
    require(order.size() == 100, "Nothing is lost");
    for (std::size_t from = 0; from < 50; from += casterEvery) {
        require(std::count_if(order.begin() + from, order.begin() + from + casterEvery,
                              [](std::uint32_t id) { return id % 2 == 1; }) == 1,
                "Casters get one place in so many");
    }
    std::mt19937 random(5);
    for (int round = 0; round < 20; round++) {
        std::ranges::shuffle(jobs, random);
        planWork(jobs, one, plan);
        require(ids(plan) == order, "The order depends on the order of the jobs");
    }
}
} // namespace

/// The way of a light `degrees` round from the left horizon over the top, as a day's sun goes, `z` towards
/// the viewer.
LightWay sunAt(double degrees, double z = .4) {
    const double a = degrees * std::numbers::pi / 180;
    return {{-std::cos(a), -std::sin(a), z}, 200};
}
void lightSteps() {
    // the shadow lies away from the light, as far as the ray needs to come nearer, and no further than it
    // goes
    const auto noon = shadowOffset(sunAt(90), 24);
    require(std::abs(noon[0]) < 1e-9 && std::abs(noon[1] - 24 / .4) < 1e-9,
            "A shadow falls away from the light");
    require(std::abs(shadowOffset(sunAt(90), 1000)[1] - 200) < 1e-9 &&
                std::abs(shadowOffset(sunAt(90, 0), 24)[1] - 200) < 1e-9,
            "A shadow is no longer than the rays go, also in a light level with the screen");

    // through two whole days in small turns: the shadows are never a pixel from their place, and are cast far
    // less often than the light turns
    LightSteps steps({.pixels = 1, .depth = 24, .degrees = 5});
    LightWay cast;
    int casts = 0;
    for (int i = 0; i <= 72000; i++) {
        const LightWay now = sunAt(i * .01);
        if (steps.follow(now, 6)) {
            cast = now;
            casts++;
            require(casts == 1 ? steps.moved() == 0 : steps.moved() >= 1 && steps.moved() < 1.1,
                    "A step is as long as what it waited for");
        }
        const auto a = shadowOffset(cast, 24), b = shadowOffset(now, 24);
        require(std::hypot(a[0] - b[0], a[1] - b[1]) * 6 < 1,
                "A shadow lies further from its place than allowed");
    }
    // 60 units long, 6 pixels a unit: a pixel every 1 / 360 of a radian
    require(std::abs(casts - 4 * std::numbers::pi * 360) < 80, "Steps are taken once a pixel");

    require(!steps.follow(sunAt(720), 6) && !steps.follow(sunAt(0), 6),
            "A pause, or a whole day, changes nothing");
    require(steps.follow(sunAt(200), 6), "A leap is taken at once");
    require(!steps.follow(sunAt(200), 6), "And once only");
    require(!steps.follow(sunAt(200.1), 6) && steps.follow(sunAt(200.1), 12),
            "Seen from closer the same turn shows sooner");
    require(!steps.follow(sunAt(204), .01) && steps.follow(sunAt(206), .01),
            "From far away the light still turns no further than allowed");
    require(steps.follow({sunAt(206).step, 100}, .01), "Rays of another length cast other shadows");

    LightSteps off({.pixels = 0, .depth = 24});
    require(off.follow(sunAt(10), 6) && off.follow(sunAt(10), 6), "Without a limit every frame casts anew");
}

int main(int argc, char** argv) {
    const std::map<std::string, void (*)()> rules{{"coverage", coverage},
                                                  {"foresight", foresight},
                                                  {"lightSteps", lightSteps},
                                                  {"samples", samples},
                                                  {"workPlan", workPlan}};
    try {
        const auto rule = rules.find(argc > 1 ? argv[1] : "");
        require(rule != rules.end(), "usage: sokrat_tests <rule>");
        rule->second();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
