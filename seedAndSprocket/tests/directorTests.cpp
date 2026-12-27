// game.director.*: who leads the camera, and how the layers of play frame somebody who runs, jumps and falls.
#include "director/director.hpp"
#include "director/route.hpp"
#include "director/tuningFile.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using namespace seedAndSprocket::director;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
constexpr double step = 1. / 120, wide = 25, run = 9.6, gravity = 88;

double widthOf(const prkos::Camera& view) {
    return 16 / view.zoom;
}
/// Somebody with a camera on them. A frame is two or three steps.
struct Play {
    Director director;
    Subject her{.feet = {100, 20}};
    double ground = 20; ///< Under her, for the landing told in the air.
    double jerk = 0;    ///< The largest change of the view's speed in a step, m/s.
    double seconds = 0; ///< Played.
    int frames = 0;

    explicit Play(double widthM = wide) {
        director.begin(her, widthM);
    }
    prkos::Camera view() const {
        return director.view(1);
    }
    /// Share of the height between the lower edge and her feet.
    double feet() const {
        return .5 - (her.feet.y - view().center.y) / (widthOf(view()) * 10 / 16);
    }
    /// How far she is behind the middle, share of the width.
    double behind() const {
        return (view().center.x - her.feet.x) / widthOf(view());
    }
    void move() {
        if (!her.onGround) {
            her.velocity.y = std::min(her.velocity.y + gravity * step, 44.);
        }
        her.feet.x += her.velocity.x * step;
        her.feet.y += her.velocity.y * step;
        if (!her.onGround && her.velocity.y > 0 && her.feet.y >= ground) {
            her.feet.y = ground;
            her.velocity.y = 0;
            her.onGround = true;
        }
        her.landing.reset();
        if (!her.onGround) {
            const double v = her.velocity.y, down = ground - her.feet.y;
            const double until = (std::sqrt(std::max(0., v * v + 2 * gravity * down)) - v) / gravity;
            her.landing = Landing{ground, until};
        }
    }
    /// One frame of two or, every third time, three steps: she moves, then the camera.
    void advance() {
        const int count = ++frames % 3 ? 2 : 3;
        for (int i = 0; i < count; ++i) {
            move();
        }
        director.follow(her, count * step);
        for (int i = 0; i < count; ++i) {
            const prkos::Camera a = director.view(0), b = director.view(1);
            director.step(step, {});
            seconds += step;
            const prkos::Camera c = director.view(1);
            if (seconds > 2.5 * step) {
                jerk = std::max(jerk, std::hypot(c.center.x - 2 * b.center.x + a.center.x,
                                                 c.center.y - 2 * b.center.y + a.center.y) /
                                          step);
            }
        }
    }
    void go(double length) {
        for (const double end = seconds + length; seconds < end;) {
            advance();
        }
    }
    void jump(double speed) {
        her.onGround = false;
        her.velocity.y = -speed;
    }
};

// The ground she stands on is low in the picture, however wide it is.
void ground() {
    for (const double widthM : {8., 25., 60.}) {
        Play play(widthM);
        play.go(.5);
        require(std::abs(play.feet() - .22) < 1e-6, "the ground lies at " + std::to_string(play.feet()));
        require(std::abs(widthOf(play.view()) - widthM) < 1e-6, "as wide as asked for");
    }
}

// More is shown of where she runs, and both ways alike; she stops and it is even again.
void ahead() {
    Play play;
    for (const double way : {1., -1.}) {
        play.her.velocity.x = way * run;
        play.go(4);
        require(std::abs(play.behind() * way - .14) < .005,
                "the view is " + std::to_string(play.behind()) + " ahead");
    }
    play.her.velocity.x = 0;
    play.go(4);
    require(std::abs(play.behind()) < .002, "she stands in the middle");
    // from wall to wall, to and fro every .4 s, the view does not swing with her
    double least = 1e9, most = -1e9;
    for (int leap = 0; leap < 12; ++leap) {
        play.her.velocity.x = leap % 2 ? 9 : -9;
        for (const double end = play.seconds + .4; play.seconds < end;) {
            play.advance();
            if (leap > 5) {
                least = std::min(least, play.view().center.x - play.her.feet.x);
                most = std::max(most, play.view().center.x - play.her.feet.x);
            }
        }
    }
    std::printf("  from wall to wall the lead goes to and fro by %.2f m\n", most - least);
    require(most - least < .12 * wide, "the view swings from wall to wall");
}

// A jump on level ground leaves the height of the view alone.
void jump() {
    Play play;
    play.go(.5);
    const double before = play.view().center.y;
    play.jump(24); // 3.3 m high
    double most = 0;
    for (const double end = play.seconds + 1; play.seconds < end;) {
        play.advance();
        most = std::max(most, std::abs(play.view().center.y - before));
    }
    std::printf("  a jump of 3.3 m moves the view by %.3f m\n", most);
    require(play.her.onGround && most < .05, "the view bobs with a jump");
}

// Onto higher ground, and down to lower: the view is most of the way there when she lands.
void lands() {
    for (const double to : {17.5, 24.}) {
        Play play;
        play.go(.5);
        const double before = play.view().center.y;
        play.jump(24);
        play.ground = to;
        while (!play.her.onGround) {
            play.advance();
        }
        const double share = (play.view().center.y - before) / (to - 20);
        std::printf("  to %.1f m: %.0f %% of the way at the landing\n", to, 100 * share);
        require(share > .75 && share < 1.01, "the view waits for the landing");
        play.go(1);
        require(std::abs(play.feet() - .22) < .001, "and then the ground is where it always is");
    }
}

// In a long fall there is more below her than above, and she never leaves the picture.
void falls() {
    for (const double widthM : {8., 25.}) {
        Play play(widthM);
        play.ground = 100;
        play.jump(0);
        double seen = 0;
        while (!play.her.onGround) {
            play.advance();
            seen = std::max(seen, play.feet());
            const double head = play.feet() + play.her.heightM / (widthOf(play.view()) * 10 / 16);
            require(play.feet() > .05 && head < 1, "she is in the picture");
        }
        std::printf("  %.0f m wide: her feet get up to %.2f of the height\n", widthM, seen);
        require(seen > .5, "the view goes ahead of a fall");
        play.go(5);
        require(std::abs(play.feet() - .22) < .001, "it rests on the ground");
    }
}

// A little wider at full speed; walking and an ordinary jump change nothing.
void speed() {
    Play play;
    play.her.velocity.x = 1.4;
    play.go(2);
    require(std::abs(widthOf(play.view()) - wide) < .01, "as wide as ever at a walk");
    play.her.velocity.x = 0;
    play.jump(24);
    play.go(1);
    require(widthOf(play.view()) < wide * 1.01, "a jump does not zoom");
    play.her.velocity.x = run;
    play.go(5);
    require(std::abs(widthOf(play.view()) - 1.12 * wide) < .02, "wider at a run");
    play.her.velocity.x = 0;
    play.go(5);
    require(std::abs(widthOf(play.view()) - wide) < .02, "and back");
}

// Whatever she does, the view changes its speed gradually: her own changes by 44 m/s in the step she lands
// in.
void smooth() {
    Play play;
    play.go(.2);
    play.her.velocity.x = run; // (at once, more than she can do)
    play.go(1);
    play.jump(24);
    play.ground = 40;
    play.go(.3);
    play.her.velocity.x = -run;
    play.go(2);
    std::printf("  largest change of speed in a step %.2f m/s\n", play.jerk);
    require(play.her.onGround && play.jerk < 7, "the view jolts");
    require(play.feet() > .15, "she is low in the picture");
}

// The player takes the camera, looks at all of the level and gives it back: play is shown as before.
void flown() {
    constexpr prkos::Bounds level{.left = 0, .right = 380, .top = -60, .bottom = 20};
    Play play(8);
    play.director.zoomBy(1);
    play.go(4);
    const double before = widthOf(play.view());
    require(before < 7, "the wheel zooms play");
    play.director.land(); // (nobody flies it)
    play.go(.1);
    require(!play.director.rig().travelling() && std::abs(widthOf(play.view()) - before) < 1e-6,
            "nothing changes without a flight");
    play.director.flyTo(level);
    play.go(5);
    require(play.director.flying() && widthOf(play.view()) > 380, "all of the level is shown");
    play.director.fly();
    play.director.zoomBy(3);
    play.go(1);
    play.director.land();
    play.go(5);
    require(!play.director.flying() && std::abs(widthOf(play.view()) - before) < 1e-6 &&
                std::abs(play.feet() - .22) < 1e-6,
            "the camera comes back to how play was shown");
    // taken over in full run it glides to a stop
    play.her.velocity.x = run;
    play.go(2);
    play.jerk = 0;
    play.director.fly();
    play.go(1);
    require(play.jerk < 1 && std::abs(play.view().center.x - play.director.view(0).center.x) < 1e-9,
            "the view stops with a jerk");
}

// A staged shot leads the camera alone, from its first step on; then play has it again.
void staged() {
    Play play(8);
    const Framing from{{290, -45}, 12};
    const auto route = Route::named("pan10", from);
    require(route.has_value(), "the route is known");
    play.director.stage(std::make_shared<Route>(*route));
    const double began = play.seconds;
    while (play.seconds < began + route->seconds()) {
        play.advance();
        const double at = play.seconds - began;
        require(std::abs(play.view().center.x - route->at(at).centre.x) < 1e-6 &&
                    std::abs(widthOf(play.view()) - 12) < 1e-9,
                "the shot is shown as it is");
    }
    play.director.stage(nullptr);
    play.advance();
    play.advance();
    require(play.director.rig().travelling(), "play is far away: the view travels");
    play.go(5);
    require(std::abs(play.feet() - .22) < 1e-6 && std::abs(widthOf(play.view()) - 8) < 1e-6,
            "and shows it as before");
}

// To somebody else, or to her put elsewhere, in one movement.
void switched() {
    for (const bool other : {true, false}) {
        Play play(8);
        play.go(.5);
        play.jerk = 0;
        play.her.id = other ? 1 : 0;
        play.her.feet.x += 40;
        play.go(.1);
        require(play.director.rig().travelling(), "the view travels");
        play.go(4);
        require(!play.director.rig().travelling() && std::abs(play.behind()) < 1e-6 &&
                    std::abs(play.feet() - .22) < 1e-6,
                "and is with them");
        const prkos::Camera rest = play.director.restingOn(play.her);
        require(std::abs(rest.center.x - play.view().center.x) +
                        std::abs(rest.center.y - play.view().center.y) <
                    1e-6,
                "where it was foretold to rest");
    }
}

// The file in assets says what the build has; a wrong one is refused and says why.
void file(const std::string& assets) {
    loadTuning(assets + "/director/active-gameplay.json");
    require(tuningFromJson(R"({"raise": {"feet": 0.3}})").raise.feet == .3, "a number is read");
    require(tuningFromJson("{}").raise.feet == ActiveGameplay::Tuning{}.raise.feet,
            "the rest is the build's");
    for (const char* wrong :
         {"", "[]", R"({"raise": 1})", R"({"raise": {"foot": 0.3}})", R"({"raise": {"feet": 3}})",
          R"({"ground": {"seconds": 0}})", R"({"speedWidth": {"runFrom": 20}})"}) {
        try {
            tuningFromJson(wrong, "a file");
        } catch (const std::runtime_error& error) {
            require(std::string(error.what()).starts_with("a file: "), "the error names the file");
            continue;
        }
        throw std::runtime_error(std::string("accepted: ") + wrong);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: director_tests <rule> <assets folder>\n");
        return 2;
    }
    try {
        const std::string rule = argv[1];
        if (rule == "ground") {
            ground();
        } else if (rule == "ahead") {
            ahead();
        } else if (rule == "jump") {
            jump();
        } else if (rule == "lands") {
            lands();
        } else if (rule == "falls") {
            falls();
        } else if (rule == "speed") {
            speed();
        } else if (rule == "smooth") {
            smooth();
        } else if (rule == "flown") {
            flown();
        } else if (rule == "staged") {
            staged();
        } else if (rule == "switched") {
            switched();
        } else if (rule == "file") {
            file(argv[2]);
        } else {
            std::fprintf(stderr, "unknown rule %s\n", rule.c_str());
            return 2;
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
