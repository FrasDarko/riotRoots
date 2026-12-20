// engine.sokrat.*: the decisions SOKRAT takes while a level plays, without a window or a GPU.
//
//     sokrat_tests <rule>
#include "prkos/sokrat/coverage.hpp"
#include "prkos/sokrat/foresight.hpp"
#include "prkos/sokrat/lightSteps.hpp"
#include "prkos/sokrat/quality.hpp"
#include "prkos/sokrat/samples.hpp"
#include "prkos/sokrat/scaleSteps.hpp"
#include "prkos/sokrat/viewPath.hpp"
#include "prkos/sokrat/workPlan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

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

void scaleSteps() {
    ScaleSteps steps;
    double scale = 160, used = steps.follow(scale);
    require(used == 160 && steps.follow(160) == 160, "A view at rest does not get its own scale");
    const auto rest = [&steps](double at) {
        for (int i = 0; i < 8; i++) {
            steps.follow(at);
        }
        return steps.follow(at);
    };
    // 4.7 doublings out and in again, over 180 frames each
    std::vector<double> out, in;
    const auto zoom = [&](double factor, std::vector<double>& taken) {
        for (int i = 0; i < 180; i++) {
            scale *= factor;
            const double now = steps.follow(scale);
            require(now <= scale * 1.0051, "While it zooms the scale is finer than the screen's");
            require(now * std::numbers::sqrt2 * 1.16 > scale, "While it zooms the scale gets too coarse");
            if (now != used) {
                taken.push_back(now);
            }
            used = now;
        }
    };
    zoom(std::exp2(-4.7 / 180), out);
    require(rest(scale) == scale, "Once it rests the view does not get its own scale");
    used = scale;
    zoom(std::exp2(4.7 / 180), in);
    require(out.size() >= 9 && out.size() <= 11 && in.size() >= 8 && in.size() <= 11,
            "Zooming does not take two steps to a doubling");
    for (size_t i = 1; i + 1 < in.size(); i++) {
        require(std::ranges::find(out, in[i]) != out.end(), "There and back the steps are not the same");
    }
    require(rest(scale) == scale, "Back at rest the view does not get its own scale");
    // swinging about a step: it is taken once
    used = 0;
    int changes = 0;
    for (int i = 0; i < 400; i++) {
        const double now = steps.follow(64 * (1 + .03 * std::sin(i * .4)));
        changes += now != used;
        used = now;
    }
    require(changes <= 3, "A view that swings about a step changes its scale again and again");
    // the end of an easing: a step, its own scale once it only drifts, and that of its rest; no more
    changes = 0;
    for (double left = 1e-3; left > 1e-15; left *= .94) {
        const double now = steps.follow(100 * (1 + left));
        changes += now != used;
        used = now;
        // (after eight such frames)
        require(std::abs(now - 100) < .6 || left > 5.5e-4, "A view that only drifts gets a coarser scale");
    }
    require(changes <= 3 && rest(100) == 100, "The end of an easing changes the scale again and again");
}

constexpr double viewStep = 1. / 120;
/// How a view moves from one step to the next, as ViewPath::begin takes it.
PathView rateOf(const PathView& before, const PathView& now) {
    return {(now.x - before.x) / viewStep, (now.y - before.y) / viewStep,
            std::log(now.width / before.width) / viewStep};
}
/// How fast it looks: widths of the view crossed a second, and doublings of the width.
double looks(const PathView& view, const PathView& rate) {
    return std::hypot(rate.x, rate.y) / view.width + std::abs(rate.width) / std::numbers::ln2;
}
bool holds(const PathView& view, const PathView& place) {
    return std::abs(place.x - view.x) <= view.width / 2 && std::abs(place.y - view.y) * 1.6 <= view.width / 2;
}
/// Goes the way to its end. @return The widest it became; every step follows from the one before.
double follow(ViewPath& path, PathView view, PathView rate, const PathView& to) {
    double widest = view.width;
    while (path.underWay()) {
        const PathView foretold = path.after(viewStep, to);
        path.advance(viewStep);
        const PathView next = path.now(to), then = rateOf(view, next);
        require(std::abs(next.x - foretold.x) + std::abs(next.width - foretold.width) < 1e-6 * next.width,
                "The view is not where it was foretold to be");
        const PathView change{then.x - rate.x, then.y - rate.y, then.width - rate.width};
        // (turning back in full flight changes it by 1.4; a view that forgot its speed there, by 10)
        require(looks(next, change) < 2, "The view jerks: its speed changes from one step to the next");
        widest = std::max(widest, next.width);
        view = next;
        rate = then;
    }
    require(looks(view, rate) < .05, "The view does not come to rest");
    require(view.x == to.x && view.y == to.y && view.width == to.width, "The view misses its goal");
    return widest;
}

void viewPath() {
    const PathView still{}, here{112, 20, 8};
    { // places in view together: no zoom; the further, the longer
        double before = 0;
        for (const double away : {0., .5, 2., 4., 6.}) {
            ViewPath path;
            const PathView there{here.x + away, here.y - away / 4, 8};
            path.begin(here, still, there);
            const PathView first = path.now(there);
            require(first.x == here.x && first.y == here.y && std::abs(first.width - 8) < 1e-9,
                    "A way does not begin where the view is");
            require(path.duration() >= before && path.duration() < .7, "A short way takes long");
            before = path.duration();
            require(follow(path, here, still, there) < 8 + 1e-9, "The view zooms out to a place it shows");
        }
    }
    { // far away: both in view halfway, no wider than it takes, and the same way back
        for (const auto& [dx, dy] : {std::pair{178., 4.}, {-40., 12.}, {3., 60.}, {12., 0.}}) {
            const PathView there{here.x + dx, here.y + dy, 8};
            ViewPath path;
            path.begin(here, still, there);
            const PathView middle = path.after(path.duration() / 2, there);
            require(holds(middle, here) && holds(middle, there),
                    "The view does not hold both places halfway");
            const double takes = path.duration(), needs = std::max(std::abs(dx), std::abs(dy) * 1.6);
            require(follow(path, here, still, there) < 1.2 * needs,
                    "The view zooms out further than it has to");
            path.begin(there, still, here);
            require(path.duration() == takes, "The way back takes another time");
            follow(path, there, still, here);
        }
    }
    { // however far: never wider than allowed, never longer, and it arrives
        ViewPath path;
        const PathView there{here.x + 50000, here.y, 8};
        path.begin(here, still, there);
        require(path.duration() == ViewPathTuning{}.longest, "A way takes longer than the longest");
        while (path.underWay()) {
            path.advance(viewStep);
            require(path.now(there).width <= ViewPathTuning{}.widest, "The view gets wider than allowed");
        }
        require(path.now(there).x == there.x, "A very long way does not arrive");
    }
    { // a change of mind at any moment: no jerk, and the view hardly runs on
        const PathView there{290, 24, 8};
        for (double moment = .05; moment < 1.6; moment += .05) {
            ViewPath path;
            path.begin(here, still, there);
            PathView before = here, view = here;
            while (path.duration() - path.remaining() < moment) {
                path.advance(viewStep);
                before = view;
                view = path.now(there);
            }
            const PathView rate = rateOf(before, view);
            path.begin(view, rate, here);
            require(path.remaining() <= ViewPathTuning{}.longest,
                    "The way back takes longer than the longest");
            for (double s = 0; s < path.duration(); s += viewStep) {
                const PathView at = path.after(s, here);
                require(at.x - view.x < .25 * view.width && at.x >= here.x - .01 * at.width,
                        "The view runs on after a change of mind");
            }
            follow(path, view, rate, here);
        }
    }
    { // again and again, at any moment: always a view, and never outside of where the places are
        std::mt19937 random(8);
        const std::array places{here, PathView{290, 24, 8}, PathView{115, 21, 8}, PathView{200, 60, 12}};
        ViewPath path;
        PathView before = here, view = here, to = here;
        for (int change = 0; change < 400; change++) {
            to = places[random() % places.size()];
            path.begin(view, rateOf(before, view), to);
            for (int step = int(random() % 60); step >= 0; step--) {
                path.advance(viewStep);
                before = view;
                view = path.now(to);
                require(view.width >= 7.5 && view.width <= 400 && view.x > 100 && view.x < 305 &&
                            view.y > 5 && view.y < 75,
                        "Changing again and again leads the view astray");
            }
        }
        follow(path, view, rateOf(before, view), to);
    }
    { // the place moves on: it is met there, as fast as it goes
        ViewPath path;
        PathView to{290, 24, 8}, before = here, view = here;
        path.begin(here, still, to);
        while (path.underWay()) {
            to.y += 10 * viewStep;
            path.advance(viewStep);
            before = view;
            view = path.now(to);
        }
        require(view.y == to.y && std::abs(rateOf(before, view).y - 10) < .5,
                "The view does not meet a place that moves");
    }
}

/// A machine and a scene: how long its frames take at the settings a governor has chosen, at 60 frames a
/// second or as fast as it can.
struct Machine {
    double pictureMs = 8, shadowsMs = 4; ///< At the best quality.
    double finer = .45;                  ///< What a step coarser leaves of either.
    int castEvery = 2;                   ///< Shadows are cast in every so many frames.
    double noise = .08;
    std::mt19937 random{7};
    size_t frames = 0;

    QualityFrame frame(const QualityGovernor& quality) {
        const bool cast = castEvery > 0 && frames++ % size_t(castEvery) == 0;
        const double ms = pictureMs * std::pow(finer, quality.value(1)) +
                          (cast ? shadowsMs * std::pow(finer, quality.value(0)) : 0);
        // (the standard's distributions differ between libraries: the number is made by hand)
        const double even = double(random()) / 4294967295.;
        const double made = ms * (1 + noise * (2 * even - 1));
        return {.seconds = std::max(made, 1000. / 60) / 1000, .workMs = made, .shadowsCast = cast};
    }
    /// Play for so long. @return What was decided, with what came of it where that is known.
    std::vector<QualityDecision> play(QualityGovernor& quality, double seconds,
                                      const std::function<void(QualityFrame&, double)>& change = {}) {
        std::vector<QualityDecision> all;
        for (double at = 0; at < seconds;) {
            auto f = frame(quality);
            at += f.seconds;
            if (change) {
                change(f, at);
            }
            if (const auto* d = quality.follow(f)) {
                all.push_back(*d);
            }
            if (const auto* d = quality.outcome()) {
                require(!all.empty(), "The outcome of a decision nobody was told of");
                all.back().afterMs = d->afterMs;
            }
            for (size_t i = 0; i < quality.settings().size(); ++i) {
                const auto& s = quality.settings()[i];
                require(quality.value(i) >= s.best && quality.value(i) <= s.least,
                        "A setting went beyond what the player wants or allows");
            }
        }
        return all;
    }
};
QualityGovernor governor(int leastShadows = 1, int leastRock = 1) {
    return {{.targetMs = 1000. / 60},
            {{.name = "shadows", .answers = Strain::Shadows, .least = leastShadows},
             {.name = "rock", .answers = Strain::Picture, .least = leastRock}}};
}

void quality() {
    using Reason = QualityDecision::Reason;
    { // within the target, with an accident now and then: nothing changes
        auto q = governor();
        Machine machine;
        const auto all = machine.play(q, 120, [](QualityFrame& f, double at) {
            if (std::fmod(at, 7) < .5) { // half a second of slow frames
                f.workMs = 40;
            }
            if (std::fmod(at, 11) < .02) {
                f.workMs = 400;
            }
        });
        require(all.empty(), "Slow moments change the quality");
    }
    { // frames that only just do, as with a screen that waits for its picture
        auto q = governor();
        Machine machine{.pictureMs = 1000. / 60, .shadowsMs = 0, .noise = .04};
        require(machine.play(q, 60).empty(), "A machine that holds the target loses quality");
    }
    { // shadows make every other frame late: they are lowered once, it helps, and it stays so
        auto q = governor();
        Machine machine{.pictureMs = 12, .shadowsMs = 12};
        const auto all = machine.play(q, 300);
        require(all.size() == 1 && all[0].reason == Reason::Shadows && all[0].setting == 0 &&
                    all[0].from == 0 && all[0].to == 1 && all[0].beforeMs > 22 && all[0].afterMs > 0 &&
                    all[0].afterMs < 19,
                "Shadows that make frames late are not lowered once and for all");
        require(all[0].atSeconds >= 2 && all[0].atSeconds < 3, "Not decided after two seconds");
        // Less to draw: there is room for them again, and they are raised once.
        machine.pictureMs = 4;
        machine.shadowsMs = 5;
        const auto back = machine.play(q, 300);
        require(back.size() == 1 && back[0].reason == Reason::Reserve && q.value(0) == 0 &&
                    back[0].expectedMs > back[0].beforeMs && back[0].afterMs > back[0].beforeMs &&
                    back[0].afterMs < 1000. / 60,
                "Shadows are not raised once there is room");
    }
    { // room now, but not for what was saved: it is not raised only to be lowered again
        auto q = governor();
        Machine machine{.pictureMs = 4, .shadowsMs = 16};
        require(machine.play(q, 600).size() == 1 && q.value(0) == 1, "A setting swings between two values");
    }
    { // the picture itself is too much
        auto q = governor(1, 0);
        Machine machine{.pictureMs = 25, .shadowsMs = 2, .castEvery = 4};
        require(machine.play(q, 120).empty(), "Shadows are lowered for a picture that is slow without them");
        auto allowed = governor(1, 1);
        const auto all = machine.play(allowed, 120);
        require(all.size() == 1 && all[0].reason == Reason::Picture && all[0].setting == 1 &&
                    allowed.value(1) == 1 && allowed.value(0) == 0,
                "The picture is not lowered where that is allowed, or shadows are with it");
    }
    { // shadows are cast in every frame, but they are not what is slow: tried, taken back, left alone for
      // long
        auto q = governor(1, 0);
        Machine machine{.pictureMs = 25, .shadowsMs = .2, .castEvery = 1};
        const auto all = machine.play(q, 600);
        require(all.size() >= 2 && all.size() <= 8 && all.size() % 2 == 0 && q.value(0) == 0,
                "A step that gains nothing is kept, or tried again and again");
        for (size_t i = 0; i < all.size(); ++i) {
            require(all[i].reason == (i % 2 ? Reason::NoGain : Reason::Shadows),
                    "Not taken back for no gain");
            require(i < 2 || i % 2 || all[i].atSeconds - all[i - 1].atSeconds > 59 * double(i / 2),
                    "Tried again too soon");
        }
        auto allowed = governor(1, 1);
        machine.play(allowed, 30);
        require(allowed.value(0) == 0 && allowed.value(1) == 1,
                "What is slow is not found where shadows hide it");
    }
    { // ten minutes about the limit, the scene now heavier, now lighter: few changes
        auto q = governor();
        Machine machine{.noise = .2};
        const auto all = machine.play(q, 600, [&machine](QualityFrame&, double at) {
            machine.pictureMs = 9 + 3 * std::sin(at / 5);
            machine.shadowsMs = 7 + 2 * std::sin(at / 3);
        });
        require(!all.empty() && all.size() <= 12,
                "The quality changes all the time: " + std::to_string(all.size()));
    }
    { // nothing is decided while nothing is measured, or while the view is on its way
        auto q = governor();
        Machine machine{.pictureMs = 12, .shadowsMs = 12};
        require(machine.play(q, 20, [](QualityFrame& f, double) { f.counts = false; }).empty() &&
                    machine.play(q, 20, [](QualityFrame& f, double) { f.hold = true; }).empty(),
                "The quality changes during a pause or on the way to another place");
        require(machine.play(q, 5).size() == 1, "Nothing is decided after a pause");
        auto often = governor();
        require(machine.play(often, 60, [](QualityFrame& f, double at) { f.counts = std::fmod(at, 2) > .5; })
                    .empty(),
                "What was measured before a pause counts after it");
    }
    { // what the player fixed
        auto q = governor(0, 0);
        Machine machine{.pictureMs = 40, .shadowsMs = 40};
        require(machine.play(q, 60).empty(), "A fixed quality changes");
        bool refused = false;
        try {
            QualityGovernor({}, {{.name = "upside down", .best = 1, .least = 0}});
        } catch (const std::invalid_argument&) {
            refused = true;
        }
        require(refused, "A least quality above the best is taken");
    }
    { // a very slow machine is helped too
        auto q = governor();
        Machine machine{.pictureMs = 80, .shadowsMs = 120};
        require(!machine.play(q, 10).empty(), "Nothing is decided at eight frames a second");
    }
}
} // namespace

int main(int argc, char** argv) {
    const std::map<std::string, void (*)()> rules{{"coverage", coverage},     {"foresight", foresight},
                                                  {"lightSteps", lightSteps}, {"quality", quality},
                                                  {"samples", samples},       {"scaleSteps", scaleSteps},
                                                  {"viewPath", viewPath},     {"workPlan", workPlan}};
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
