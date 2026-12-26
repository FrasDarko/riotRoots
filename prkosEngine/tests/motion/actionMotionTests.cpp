// The action style is measured on the solved character, in world space and in the game's camera.
#include "prkos/motion/animator/fixedStep.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace prkos;
using animator::Move;

void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

struct Terrain {
    bool hill = false;
    bool operator()(double x, double y) const {
        const double rise = hill ? std::clamp((x - 400) * 150 / 105, 0.0, 150.0) : 0;
        return y >= 560 - rise;
    }
};

struct Scene {
    Terrain terrain;
    platformer::Level level{terrain, {0, 0, 2400, 700}};
    platformer::Model model;
    platformer::Body player;
    biped::Body body{biped::defaultBodySpec()};
    biped::Tuning motion;
    biped::SwingTuning swing;
    biped::StyleTuning style;
    biped::LookTuning look;
    animator::BipedAnimator actor{body, {motion, swing, style, look}};
    animator::FixedStepLoop loop;
    animator::Overlay overlay;

    Scene(double amount, double x, bool hill = false) : terrain{hill} {
        platformer::place(player, model.params, level, {x, 559});
        loop.reset(player);
        overlay.styleLevel = amount;
        overlay.swing.aim = -15;
    }

    const animator::Frame& step(int hz, int move = 0, bool walk = false, bool held = false) {
        platformer::Intent intent;
        intent.move = move;
        intent.walk = walk;
        overlay.swing.held = held;
        const auto& frame = loop.advance(player, actor, level, model, 1.0 / hz, intent, overlay);
        require(!frame.restarted, "motion restarted");
        return frame;
    }
};

void changePace(double style, int direction) {
    Scene scene(style, 900);
    double before = 0;
    double previous = 0;
    for (int i = 0; i < 220; ++i) {
        const auto& f = scene.step(144, i < 20 ? 0 : direction, i < 80 || i >= 160);
        const double h = (560 - f.pose.root.y) / scene.body.unitsPerCm();
        if ((i >= 80 && i < 91) || (i >= 160 && i < 175)) {
            require(f.move == Move::Gait && std::abs(previous - h) < 2, "hip jump at a change of pace");
        }
        if (i == 162) {
            before = h;
        }
        if (i == 167) {
            require(before - h < 6, "braking to a walk dropped like a hard stop");
        }
        previous = h;
    }
}

// From the climb to the gait: a foot that stands on the way over the summit stays where it is, and she does
// not stop there.
void summit(double style, bool walk) {
    Scene scene(style, walk ? 370 : 300, true);
    scene.overlay.unswungWanted = true; // (the frame says what stands)
    constexpr int hz = 120;
    constexpr double before = .35, after = .08; // s
    double exit = 0;
    std::vector<std::pair<double, double>> slides; // (when a foot stood, and how far it slid in the frame)
    std::array<std::array<math::Vec3, 3>, 2> was{};
    std::array<bool, 2> stands{};
    for (double t = 0; exit == 0 ? t < 5.5 : t < exit + after; t += 1. / hz) {
        const Move previous = scene.actor.move();
        const auto& f = scene.step(hz, t < 1. / 3 ? 0 : 1, walk && t < 11. / 3);
        if (previous == Move::Climb && f.move == Move::Gait) {
            exit = t;
        }
        for (const biped::Side side : biped::sides) {
            const auto n = biped::index(side);
            double least = 1e9; // (what turns about a point of the foot stands)
            for (std::size_t k = 0; k < was[n].size(); ++k) {
                const auto point = biped::sided(std::array{biped::HeelR, biped::BallR, biped::TipR}[k], side);
                const math::Vec3 at = f.unswungSolved.points[std::size_t(point)];
                least = std::min(least, math::length(at - was[n][k]));
                was[n][k] = at;
            }
            // (one that comes down on the plateau is the gait's)
            const bool now = f.support.feetStand[n] && (exit == 0 || exit == t || stands[n]);
            if (now && stands[n]) {
                slides.emplace_back(t, least);
            }
            stands[n] = now;
        }
    }
    require(exit > 0 && exit < (walk ? 4.5 : 2), "she takes " + std::to_string(exit) + " s up the hill");
    int stood = 0;
    for (const auto& [t, slid] : slides) {
        stood += t > exit - before;
        require(t < exit - before || slid < .5 * scene.body.unitsPerCm(),
                "support foot slipped over the summit");
    }
    require(stood > 3, "no foot stands near the summit");
}

/// The fastest a foot swings in a run on level ground, units a second.
double levelSwing(double style, int hz) {
    Scene scene(style, 300);
    math::Vec3 toe;
    double fastest = 0;
    for (int i = 0; i < 4 * hz; ++i) {
        const math::Vec3 tip = scene.step(hz, i < 20 ? 0 : 1).solved.points[biped::TipL];
        fastest = i > 2 * hz ? std::max(fastest, math::length(tip - toe) * hz) : 0;
        toe = tip;
    }
    return fastest;
}

// The first steps up a slope: walked into and run into.
void intoClimb(double style, int hz, bool walk) {
    Scene scene(style, walk ? 385 : 370, true);
    // (running she goes up about as fast as she came, and so, within a tenth, do her feet)
    const double limit = walk ? 1200 * scene.body.unitsPerCm() : 1.1 * levelSwing(style, hz);
    math::Vec3 toe;
    math::Vec3 knee;
    int climbing = 0;
    for (int i = 0; i < 20 + (walk ? 3 : 1) * hz; ++i) {
        const auto& f = scene.step(hz, i < 20 ? 0 : 1, walk);
        const auto tip = f.solved.points[biped::TipL];
        const auto joint = f.solved.bones[biped::ShankL].start;
        if (f.move == Move::Climb && climbing++ < hz / 4) {
            // The first step can have to wait for the hip. Do not send the knee
            // through its limit and onto the opposite bend while waiting.
            require(math::length(tip - toe) * hz < limit && math::length(joint - knee) * hz < limit,
                    std::string("incoming leg snapped on the slope, ") + (walk ? "walking" : "running") +
                        " at " + std::to_string(hz) + " Hz");
        }
        toe = tip;
        knee = joint;
    }
    require(climbing > hz / 4, "no climbing step");
}

void turnDownhill(int hz) {
    Scene scene(0.5, 370, true);
    math::Vec3 left;
    math::Vec3 right;
    int sliding = 0;
    const int turn = 20 + 5 * hz / 6;
    for (int i = 0; i < turn + hz / 5; ++i) {
        const auto& f = scene.step(hz, i < 20 ? 0 : i < turn ? 1 : -1);
        const auto tipL = f.solved.points[biped::TipL];
        const auto tipR = f.solved.points[biped::TipR];
        if (f.move == Move::Slide) {
            const double move = std::max(math::length(tipL - left), math::length(tipR - right));
            require(move * hz < 2200 * scene.body.unitsPerCm(), "foot jumped during the downhill turn");
            for (const auto id : {biped::TipL, biped::TipR, biped::HeelL, biped::HeelR}) {
                const auto foot = f.solved.points[id];
                require(!scene.terrain(foot.x, foot.y - 2 * scene.body.unitsPerCm()),
                        "shoe cut through the slope during the turn");
            }
            ++sliding;
        }
        left = tipL;
        right = tipR;
    }
    require(sliding >= hz / 8, "did not turn downhill");
}

void aimedStrike(double style, double aim) {
    Scene scene(style, 300);
    math::Quat last;
    int active = 0;
    for (int i = 0; i < 150; ++i) {
        const bool held = i >= 40 && i < 65;
        scene.overlay.swing.aim = held ? aim : -15;
        const auto& f = scene.step(120, i < 30 || (held && aim == 40) ? 1 : 0, false, held);
        const auto& st = scene.actor.swingState();
        if (st.active) {
            ++active;
            const auto plan = biped::swingPlanBat(scene.body, scene.swing, st.strike, st.t, *st.bodyFrame);
            const auto& drawn = *st.drawn;
            const auto cop = drawn.G + drawn.d * (scene.swing.cop * scene.body.unitsPerCm());
            require(math::length(cop - plan.cop) < 1e-8, "style leaked into the active arc");
        }
        const auto q = f.solved.bones[biped::HandL].rotation;
        if (i >= 40) {
            const double cosine = std::abs((math::conjugate(last) * q).w);
            require(cosine > std::cos(20 * std::numbers::pi / 180), "free wrist turned over 40 degrees");
        }
        last = q;
    }
    require(active > 0, "missing active arc");
}

struct Stroke {
    double width = 0;
    double barrel = 100;
    double hip = 0;
    int contact = 0;
    math::Vec3 planned{};
};

Stroke strike(double style, int hz, bool tap, double wait = 0) {
    Scene scene(style, 300);
    scene.overlay.swing.delaySeconds = wait;
    const double scale = scene.body.unitsPerCm();
    const int press = hz / 2;
    const int release = press + (tap ? static_cast<int>(std::round(0.05 * hz)) : hz * 5 / 6);
    const std::string run =
        std::to_string(hz) + " Hz, style " + std::to_string(style) + (tap ? " tap" : " full");
    double approach = 0;
    double hit = 0;
    math::Vec3 last;
    Stroke result;
    bool wrapped = false;
    double peakHeel = 0;
    bool plantedBeforeContact = false;
    const bool fullStride = !tap && style >= .5;
    for (int i = 0; i < release + hz; ++i) {
        const auto& f = scene.step(hz, 0, false, i >= press && i < release);
        const auto& st = scene.actor.swingState();
        const auto bat = *biped::swingBat(scene.body, scene.swing, f.solved);
        const double speed = math::length(bat.tip - last) * hz / (100 * scale);
        last = bat.tip;
        if (i == release) {
            result.hip = f.pose.root.y / scale;
            result.width = (f.solved.points[biped::TipL].x - f.solved.points[biped::TipR].x) / scale;
        }
        const auto height = [&](auto point) { return (560 - f.solved.points[point].y) / scale; };
        if (style >= .5 && i >= press &&
            (i <= release || (st.phase == biped::SwingPhase::Strike && st.t <= st.strike.D))) {
            require(std::abs(height(biped::TipL)) < 3 && std::abs(height(biped::TipR)) < 3 &&
                        height(biped::HeelL) < 4,
                    run + " feet left the ground during the load");
        }
        if (i > release && !result.contact && !f.swingContact) {
            peakHeel = std::max(peakHeel, height(biped::HeelL));
            if (peakHeel > 18 && std::abs(height(biped::TipL)) < 4 && height(biped::HeelL) < 4) {
                plantedBeforeContact = true;
            }
        }
        if (fullStride && result.contact && st.w > .98 && bat.tip.x < f.pose.root.x - 25 * scale &&
            bat.tip.y < f.solved.points[biped::HeadCentre].y) {
            wrapped = true;
        }
        if (i >= release && !result.contact) {
            const auto v = bat.tip - bat.knob;
            result.barrel = std::min(result.barrel, std::hypot(v.x, v.y - 0.4 * v.z) / scale);
            if (st.active) {
                hit = std::max(hit, speed);
                const auto plan =
                    biped::swingPlanBat(scene.body, scene.swing, st.strike, st.t, *st.bodyFrame);
                result.planned = plan.cop * (1 / scale);
                const double error = math::length(plan.cop - bat.cop) / scale;
                // The wrist has four degrees of angular tolerance at contact
                // (engine.biped.swing.rules). Also compare the plan across styles.
                const double reach = scene.swing.cop * std::sin(4 * std::numbers::pi / 180);
                require(error < reach,
                        run + " off active arc by " + std::to_string(error) + " cm at " + std::to_string(i));
            } else {
                approach = std::max(approach, speed);
            }
        }
        if (st.tw >= 1 && st.w >= 1) {
            const auto& hand = f.solved.bones[biped::HandL];
            const auto local = biped::mirrored(scene.body.held(biped::Side::Right)->grip, biped::Side::Left);
            const auto grip = hand.start + math::rotate(hand.rotation, local) * scale;
            const double gap = math::length(grip - (bat.grip - bat.dir * (scene.swing.gap * scale))) / scale;
            require(gap < 1.5, run + " second hand left the handle by " + std::to_string(gap) + " cm");
        }
        if (f.swingContact) {
            require(result.contact == 0 && f.swingContact->twoHanded != tap, "unexpected contact");
            result.contact = i;
            if (style >= .5) {
                require(peakHeel > (tap ? 5 : 18), run + " no knee lift after release");
            }
            if (fullStride) {
                require(plantedBeforeContact, run + " stride landed late");
                const auto lead = f.solved.points[biped::TipL];
                const auto back = f.solved.points[biped::TipR];
                require(lead.x - back.x > 36 * scale && std::abs(lead.y - 560) < 4 * scale,
                        run + " lead foot was not planted across a wide stance");
            }
        }
    }
    require(!fullStride || wrapped, run + " barrel did not wrap behind the shoulder");
    require(result.contact > release && scene.actor.swingState().w == 0, "unfinished swing");
    require(hit > approach, run + " barrel speed peaked before the strike");
    return result;
}

void returnToSprint() {
    Scene scene(1, 200);
    math::Quat last;
    for (int i = 0; i < 215; ++i) {
        const auto& f = scene.step(60, 1, false, i >= 100 && i < 130);
        const auto hand = f.solved.bones[biped::HandL].rotation;
        if (i >= 130) {
            const double cosine = std::abs((math::conjugate(last) * hand).w);
            require(cosine > std::cos(30 * std::numbers::pi / 180), "elbow flipped on return to sprint");
        }
        last = hand;
    }
}

void interrupted() {
    Scene scene(1, 300, true);
    bool cut = false;
    for (int i = 0; i < 90; ++i) {
        const auto& f = scene.step(60, i >= 20 ? 1 : 0, false, i >= 15 && i < 45);
        for (const auto& event : f.swingEvents) {
            cut = cut || event.cut;
        }
        if (f.move == Move::Climb) {
            require(!f.sweep.active && !f.swingContact, "a cut swing stayed live on a climb");
        }
    }
    require(cut && scene.actor.swingState().w == 0, "climb did not take over a strike");
}
} // namespace

int main() {
    try {
        for (const double style : {0.0, 0.5, 1.0}) {
            changePace(style, -1);
            changePace(style, 1);
            summit(style, false);
            summit(style, true);
            for (const bool walk : {false, true}) {
                intoClimb(style, 60, walk);
                intoClimb(style, 120, walk);
            }
            aimedStrike(style, 85);
            aimedStrike(style, 40);
            aimedStrike(style, -65);
        }
        interrupted();
        returnToSprint();
        for (const int hz : {30, 60, 120, 144}) {
            turnDownhill(hz);
            const Stroke measured = strike(0, hz, false);
            const Stroke action = strike(0.5, hz, false);
            const Stroke cartoon = strike(1, hz, false);
            require(measured.contact == action.contact && action.contact == cartoon.contact,
                    "style changed contact time");
            require(math::length(measured.planned - action.planned) < 1 &&
                        math::length(measured.planned - cartoon.planned) < 1,
                    "style moved the planned strike over a centimetre");
            require(measured.hip < action.hip && action.hip < cartoon.hip && measured.width < action.width &&
                        action.width < cartoon.width,
                    "style did not deepen and widen the load");
            if (hz == 60) {
                const Stroke delayed = strike(.5, hz, false, .2);
                require(delayed.contact == action.contact + 12, "step changed the wait for the pitch");
                require(cartoon.barrel > measured.barrel + 10, "bat disappeared into the silhouette");
            }
            require(strike(0, hz, true).contact == strike(1, hz, true).contact, "tap timing changed");
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "action motion failed: %s\n", e.what());
        return 1;
    }
    return 0;
}
