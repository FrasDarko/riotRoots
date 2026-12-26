// Movement baselines: fixed input sequences played by the real session, and how the character stood at every
// fixed step. Two recordings of the same build are equal bit for bit; a recording kept in
// fixtures/movement/<set> tells whether a change has moved anything it was not meant to move.
// Usage: movement_baseline record|compare|to-slopes <folder> [scenario ...] | twice | strikes | aims | list
//   to-slopes  as compare, but up to where she comes to a slope: she goes over them by other rules than when
//              fixtures/movement/before and mechanics were recorded (engine.platformer.hills has the rules,
//              fixtures/movement/slopes the same scenarios since)
//   strikes    the scenarios with swings move her as they do without them; only her facing is held by a swing
//   aims       the down key moves her nowhere: she does not crouch. (She did when the recordings were made:
//   they
//              are compared up to there)
#include "play/playState.hpp"
#include "play/session.hpp"
#include "prkos/input/controls.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace seedAndSprocket;
using prkos::math::Vec2;

namespace {
constexpr double tick = 1. / 120;
constexpr double floorY = 600;

// Flat ground, a tall wall, a shaft 4.4 m wide, a ledge 8 m up, a steep hill and a low ceiling.
play::Course ground() {
    play::Course c;
    c.name = "movement baseline";
    c.polygons = {{{0, floorY}, {3200, floorY}, {3200, 700}, {0, 700}},
                  {{0, 0}, {20, 0}, {20, floorY}, {0, floorY}},
                  {{900, 100}, {940, 100}, {940, floorY}, {900, floorY}},
                  {{1050, 100}, {1090, 100}, {1090, 480}, {1050, 480}},
                  {{1400, 400}, {1700, 400}, {1700, 430}, {1400, 430}},
                  {{1950, floorY}, {2090, 400}, {2200, 400}, {2340, floorY}},
                  {{2600, 520}, {2900, 520}, {2900, 545}, {2600, 545}}};
    return c;
}

struct Press {
    const char* key;
    double at, seconds;
};
struct Scenario {
    const char* name;
    Vec2 start;
    double seconds;
    std::vector<Press> presses;
    bool crawler = false;
};

const std::vector<Scenario>& scenarios() {
    static const std::vector<Scenario> all = {
        {"run-and-stop",
         {60, 599},
         3.2,
         {{"right", .2, 1.2}, {"left", 1.8, .5}, {"walk", 2.4, .6}, {"right", 2.4, .6}}},
        {"short-and-full-jump", {60, 599}, 3.4, {{"jump", .2, .05}, {"right", 1.2, 1.8}, {"jump", 1.6, .4}}},
        {"double-jump", {60, 599}, 2.8, {{"right", .1, 2.2}, {"jump", .5, .3}, {"jump", .95, .3}}},
        {"wall-slide", {700, 599}, 2.6, {{"right", .1, 2.2}, {"jump", .5, .4}, {"jump", 1.0, .2}}},
        {"wall-jump-chain",
         {960, 599},
         3.4,
         {{"left", .1, .5},
          {"jump", .15, .3},
          {"jump", .62, .3},
          {"right", .75, .6},
          {"jump", 1.15, .3},
          {"left", 1.35, .6},
          {"jump", 1.75, .3},
          {"right", 1.95, .8}}},
        {"fall-with-roll", {1560, 399}, 2.2, {{"right", .1, 1.9}}},
        {"hill", {1840, 599}, 6., {{"right", .1, 5.4}, {"down", 5.5, .4}}},
        {"steep-slide", {2150, 399}, 2.6, {{"right", .1, 2.2}}},
        {"aerial", {60, 599}, 2.4, {{"right", .1, 1.8}, {"aerial", .6, .1}}},
        {"under-a-ceiling", {2480, 599}, 2.6, {{"right", .1, 2.3}, {"jump", 1.0, .4}, {"jump", 1.5, .3}}},
        {"strike-running", {60, 599}, 2.8, {{"right", .1, 2.4}, {"swing", .8, .06}, {"swing", 1.6, .06}}},
        {"strike-jumping",
         {60, 599},
         2.8,
         {{"right", .1, 2.2}, {"jump", .5, .4}, {"swing", .7, .06}, {"jump", 1.0, .3}, {"swing", 1.2, .06}}},
        {"strike-on-wall",
         {700, 599},
         2.6,
         {{"right", .1, 2.2}, {"jump", .5, .4}, {"jump", .95, .2}, {"swing", 1.5, .06}}},
        {"strike-rolling", {1560, 399}, 2.4, {{"right", .1, 2.1}, {"swing", .75, .06}, {"swing", 1.15, .06}}},
        {"strike-stopping",
         {60, 599},
         2.6,
         {{"right", .1, .8},
          {"swing", .85, .06},
          {"left", 1.3, .3},
          {"swing", 1.55, .06},
          {"swing", 2., .06}}},
        {"strike-in-short-jumps",
         {60, 599},
         2.4,
         {{"right", .1, 2.},
          {"jump", .4, .05},
          {"swing", .42, .06},
          {"up", 1.1, .4},
          {"jump", 1.1, .05},
          {"swing", 1.3, .06}}},
        {"strike-in-wall-jumps",
         {960, 599},
         3.4,
         {{"left", .1, .5},
          {"jump", .15, .3},
          {"jump", .62, .3},
          {"right", .75, .6},
          {"swing", .7, .06},
          {"jump", 1.15, .3},
          {"left", 1.35, .6},
          {"swing", 1.3, .06},
          {"jump", 1.75, .3},
          {"right", 1.95, .8},
          {"swing", 1.9, .06},
          {"down", 1.85, .3}}},
        {"crawler-runs",
         {130, 599},
         6.,
         {{"right", .2, 4.}, {"jump", 1.4, .3}, {"up", 2.5, 1.5}, {"left", 4.4, 1.2}},
         true},
        {"crawler-climbs", {860, 599}, 6., {{"right", .2, 3.}, {"up", .8, 3.5}, {"letGo", 4.6, .1}}, true},
    };
    return all;
}

prkos::input::ActionId actionOf(const play::PlayActions& a, const std::string& key) {
    if (key == "left")
        return a.left;
    if (key == "right")
        return a.right;
    if (key == "up")
        return a.up;
    if (key == "down")
        return a.down;
    if (key == "jump")
        return a.jump;
    if (key == "letGo")
        return a.letGo;
    if (key == "walk")
        return a.walk;
    if (key == "aerial")
        return a.aerial;
    return a.swing;
}

std::string number(double v) {
    char text[40];
    std::snprintf(text, sizeof text, "%.17g", v);
    return text;
}

// A line per fixed step: place, speed, state and what happened. The Crawler's whole state is a digest.
// Without `strikes` nothing is written that a swing is meant to change.
std::vector<std::string> record(const Scenario& s, bool strikes = true) {
    const play::CourseMap map(ground());
    play::Arena arena = map.arena();
    arena.spawns.batters = {s.crawler ? Vec2{3000, 599} : s.start};
    arena.spawns.crawlers = {s.crawler ? s.start : Vec2{3100, 599}};
    play::SessionTuning tuning;
    tuning.batter.layered = true; // (which reads how she moves, and must change nothing of it)
    // (the ways the bat sends things off, and when, as they were when the recordings were made)
    tuning.batter.swingSettings.aimDeg = 40;
    tuning.batter.swingSettings.seekDeg = 10;
    tuning.batter.swingSettings.loadSeconds = 0;
    tuning.batter.swingSettings.recoil = 0; // (nor did a hit move her)
    const play::SeedBehaviours behaviours;
    const play::SeedKinds kinds(behaviours);
    play::Session session(arena, tuning, kinds, behaviours, {.batters = 1, .crawlers = 1});
    if (s.crawler) {
        session.controls().drive(0, {play::CharacterKind::Crawler, 0});
    }
    prkos::input::ActionScript script;
    for (const Press& p : s.presses) {
        script.hold(actionOf(session.actions(), p.key), p.at, p.seconds);
    }
    // Things in reach all along her way: a strike's hit is written down with the way it sends one.
    for (double x = 100; x < 1500; x += 60) {
        for (const double y : {575., 530., 480., 420., 360.}) {
            session.strikeables().add({.position = {x, y}, .radius = 3});
        }
    }
    prkos::input::Controls keys(session.actions().set);
    std::vector<std::string> lines;
    for (int i = 0; i < int(s.seconds / tick); ++i) {
        const prkos::input::ActionFrame frame = keys.update(script.valuesAt((i + .5) * tick));
        session.step(tick, std::span(&frame, 1));
        std::string line = std::to_string(i);
        if (s.crawler) {
            const auto& pose = session.crawler(0).pose();
            std::vector<double> all{pose.position.x, pose.position.y};
            for (const auto& leg : pose.legs) {
                all.insert(all.end(), {leg.foot.x, leg.foot.y});
            }
            char digest[20];
            std::snprintf(digest, sizeof digest, "%016llx",
                          static_cast<unsigned long long>(play::digestOf(all)));
            line += "," + number(pose.position.x) + "," + number(pose.position.y) + "," + digest;
        } else {
            const auto& b = session.batter(0).body;
            line += "," + number(b.position.x) + "," + number(b.position.y) + "," + number(b.velocity.x) +
                    "," + number(b.velocity.y);
            line += b.onGround ? ",ground" : b.wallSliding ? ",slide" : ",air";
            line += "," + (strikes ? std::to_string(b.facing) : "") + "," + std::to_string(b.jumpsMade) +
                    "," + std::to_string(b.wall) +
                    (b.climb       ? ",climb"
                     : b.slide     ? ",steep"
                     : b.crouching ? ",low"
                                   : ",");
        }
        for (const play::PlayEvent& e : session.events()) {
            if (strikes && e.kind == play::PlayEvent::Kind::SwingContact) {
                line += ",contact";
            }
            if (strikes && e.kind == play::PlayEvent::Kind::ThingStruck) {
                line += ",struck " + std::to_string(e.thing) + " " + number(e.velocity.x) + " " +
                        number(e.velocity.y);
            }
        }
        lines.push_back(line);
    }
    return lines;
}

// The first step on a slope, of the scenarios that have one: at the foot of the hill, or off its top.
const std::map<std::string, std::size_t> slopeFrom = {
    {"fall-with-roll", 212}, {"hill", 72}, {"steep-slide", 50}, {"strike-rolling", 212}};

// The step in which she went down in the recordings: down only aims now.
const std::map<std::string, std::size_t> crouchFrom = {{"hill", 660}};

// The difference that matters first: where two recordings part, and by how much.
bool same(const std::string& name, const std::vector<std::string>& was, const std::vector<std::string>& is) {
    for (std::size_t i = 0; i < std::max(was.size(), is.size()); ++i) {
        const std::string a = i < was.size() ? was[i] : "(none)", b = i < is.size() ? is[i] : "(none)";
        if (a != b) {
            std::printf("%s parts at step %zu of %zu\n  was %s\n  is  %s\n", name.c_str(), i, was.size(),
                        a.c_str(), b.c_str());
            return false;
        }
    }
    std::printf("%s: %zu steps the same\n", name.c_str(), is.size());
    return true;
}

// Up and down in the air send a thing another way than when the recordings were made (game.strike.upright has
// the rule): which one is struck, and when, is still compared.
void forgetWaysInAir(std::vector<std::string>& lines) {
    for (std::string& line : lines) {
        const auto struck = line.find(",struck ");
        int thing = 0;
        double x = 0, y = 0;
        if (struck != std::string::npos && line.find(",air,") < struck &&
            std::sscanf(line.c_str() + struck, ",struck %d %lf %lf", &thing, &x, &y) == 3 && y != 0) {
            line.resize(struck);
            line += ",struck " + std::to_string(thing) + " up or down";
        }
    }
}

// The scenarios named after the folder; all without a name.
std::vector<Scenario> chosen(int argc, char** argv) {
    const std::vector<std::string> only(argv + 3, argv + argc);
    std::vector<Scenario> out;
    for (const Scenario& s : scenarios()) {
        if (only.empty() || std::ranges::find(only, s.name) != only.end()) {
            out.push_back(s);
        }
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    int parted = 0;
    if (mode == "list") {
        for (const Scenario& s : scenarios()) {
            std::puts(s.name);
        }
    } else if (mode == "twice") {
        for (const Scenario& s : scenarios()) {
            parted += !same(s.name, record(s), record(s));
        }
    } else if (mode == "strikes") {
        for (Scenario s : scenarios()) {
            const auto with = record(s, false);
            if (std::erase_if(s.presses, [](const Press& p) { return p.key == std::string("swing"); })) {
                parted += !same(s.name, record(s, false), with);
            }
        }
    } else if (mode == "aims") {
        for (Scenario s : scenarios()) {
            const auto with = record(s, false);
            if (std::erase_if(s.presses, [](const Press& p) { return p.key == std::string("down"); })) {
                parted += !same(s.name, record(s, false), with);
            }
        }
    } else if (mode == "record" && argc >= 3) {
        std::filesystem::create_directories(argv[2]);
        for (const Scenario& s : chosen(argc, argv)) {
            std::ofstream out(std::filesystem::path(argv[2]) / (std::string(s.name) + ".csv"));
            for (const std::string& line : record(s)) {
                out << line << '\n';
            }
            if (!out) {
                std::fprintf(stderr, "cannot write %s\n", s.name);
                return 1;
            }
        }
    } else if ((mode == "compare" || mode == "to-slopes") && argc >= 3) {
        for (const Scenario& s : chosen(argc, argv)) {
            std::ifstream in(std::filesystem::path(argv[2]) / (std::string(s.name) + ".csv"));
            std::vector<std::string> was;
            for (std::string line; std::getline(in, line);) {
                was.push_back(line);
            }
            auto is = record(s);
            const auto compareTo = [&](std::size_t steps) {
                was.resize(std::min(was.size(), steps));
                is.resize(std::min(is.size(), steps));
            };
            if (const auto slope = slopeFrom.find(s.name); mode == "to-slopes" && slope != slopeFrom.end()) {
                compareTo(slope->second);
            }
            if (const auto low = crouchFrom.find(s.name); low != crouchFrom.end()) {
                compareTo(low->second);
            }
            forgetWaysInAir(was);
            forgetWaysInAir(is);
            parted += !same(s.name, was, is);
        }
    } else {
        std::fprintf(stderr, "usage: movement_baseline record|compare|to-slopes <folder> [scenario ...] | "
                             "twice | strikes | aims | list\n");
        return 2;
    }
    return parted ? 1 : 0;
}
