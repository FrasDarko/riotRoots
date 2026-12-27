// engine.layers.<rule>: the parts a layered animation is made of, each by itself.
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/balance.hpp"
#include "prkos/motion/layers/composer.hpp"
#include "prkos/motion/layers/facing.hpp"
#include "prkos/motion/layers/flight.hpp"
#include "prkos/motion/layers/leap.hpp"
#include "prkos/motion/layers/limits.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/spin.hpp"
#include "prkos/motion/layers/transition.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace prkos;
using layers::Layer;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

/// The largest distance between the same joints of two poses, cm, and between their bats.
double apart(const biped::Body& body, const biped::Solved& a, const biped::Solved& b) {
    double most = math::length(a.attachments[0].end - b.attachments[0].end);
    for (std::size_t i = 0; i < std::size_t(biped::boneCount); ++i) {
        most = std::max({most, math::length(a.bones[i].start - b.bones[i].start),
                         math::length(a.bones[i].end - b.bones[i].end)});
    }
    return most / body.unitsPerCm();
}

void neutral() {
    const biped::Body body(biped::defaultBodySpec());
    const math::Vec2 box{300, 200};
    for (const char* name : {"stand", "stride", "tuck", "raiseRight"}) {
        for (const double yaw : {0., -40., -90., -180.}) {
            biped::Pose pose;
            pose.joints = biped::namedPose(name);
            pose.yawDeg = yaw;
            pose.root = {305, 180, 2};
            pose.spin = .3;
            pose.tilt = -.2;
            pose.wspin = 1.1;
            pose.attachmentDirection[0] = math::Vec3{.6, .8, 0};
            const biped::Solved whole = biped::solve(body, pose, {.cheat = biped::Cheat{10, 20, 25}});
            const layers::NeutralPose own = layers::neutralOf(body, whole, box);
            const biped::Solved again = layers::placed(body, own, {.box = box, .yawDeg = yaw});
            require(apart(body, whole, again) < 1e-9,
                    "a pose taken apart and put together again is the same");
            // Turned over by half a turn her head is as far below the centre as it was above.
            const math::Vec3 centre{box.x, box.y - own.centreCm.y * body.unitsPerCm(), 0};
            const biped::Solved over =
                layers::placed(body, own, {.box = box, .yawDeg = yaw, .spinRad = std::numbers::pi});
            const math::Vec3 head = again.points[biped::HeadCentre] - centre;
            const math::Vec3 turned = over.points[biped::HeadCentre] - centre;
            require(std::hypot(head.x + turned.x, head.y + turned.y, head.z - turned.z) < 1e-9,
                    "the spin turns her over in the plane of play, about her centre");
        }
    }
    // A quarter turn clockwise puts the head on the right, whichever way she faces.
    biped::Pose pose;
    for (const double yaw : {0., -180.}) {
        pose.yawDeg = yaw;
        const auto own = layers::neutralOf(body, biped::solve(body, pose), {0, 0});
        const auto quarter = layers::placed(body, own, {.yawDeg = yaw, .spinRad = std::numbers::pi / 2});
        require(quarter.points[biped::HeadCentre].x > 10, "clockwise is clockwise as it is seen");
    }
}

/// The angle of a bone in the plane of play as a shape counts it, degrees.
double angleOf(const biped::Solved& her, biped::Bone bone) {
    const math::Vec3 way = her.bones[bone].end - her.bones[bone].start;
    return std::atan2(-way.y, way.x) * 180 / std::numbers::pi;
}

// A shape's directions are those of the bones, and she turns over about her centre of mass.
void shapes() {
    const biped::Body body(biped::defaultBodySpec());
    const double centre = layers::standingCentreCm(body);
    require(centre > 90 && centre < 110, "the centre of mass of somebody who stands");
    const layers::Shapes all;
    for (std::size_t i = 0; i < layers::shapeCount; ++i) {
        const layers::Shape& shape = all[static_cast<layers::ShapeName>(i)];
        const layers::NeutralPose pose = layers::posed(body, shape, centre);
        const biped::Solved her = layers::placed(body, pose, {});
        const auto same = [&](biped::Bone bone, double wanted) {
            require(std::abs(std::remainder(angleOf(her, bone) - wanted, 360)) < 1e-6,
                    "a bone points as the shape says: " + body.bone(bone).id);
        };
        same(biped::UpperarmR, shape.batArm);
        same(biped::ForearmR, shape.batForearm);
        same(biped::UpperarmL, shape.freeArm);
        same(biped::ForearmL, shape.freeForearm);
        same(biped::ThighR, shape.nearThigh);
        same(biped::ShankR, shape.nearShin);
        same(biped::ThighL, shape.farThigh);
        same(biped::ShankL, shape.farShin);
        same(biped::Spine3, shape.spineUp);
        const math::Vec3 bat = her.attachments[0].direction;
        require(std::abs(std::remainder(std::atan2(-bat.y, bat.x) * 180 / std::numbers::pi - shape.bat,
                                        360)) < 1e-6,
                "and the bat");
        for (const double spin : {0., 1., 2., 3.}) {
            const biped::Solved turned = layers::placed(body, pose, {.spinRad = spin});
            const math::Vec3 mass = turned.centreOfMass - math::Vec3{0, -centre * body.unitsPerCm(), 0};
            require(std::hypot(mass.x, mass.y) < 1e-9, "her centre of mass stays where it is");
        }
        // Elbows and knees bend the way they can.
        for (const biped::Side side : biped::sides) {
            const auto& shin = body.bone(biped::sided(biped::ShankR, side));
            const auto& forearm = body.bone(biped::sided(biped::ForearmR, side));
            require(rig::quatToParams(shin, pose.local[std::size_t(shin.index)]).x > -3 &&
                        rig::quatToParams(forearm, pose.local[std::size_t(forearm.index)]).x > -6,
                    "no joint bends backwards");
        }
    }
}

// From any shape to any other, begun again at any moment: from what is drawn, without a jump, to the end.
void transition() {
    const biped::Body body(biped::defaultBodySpec());
    const double centre = layers::standingCentreCm(body);
    std::vector<layers::NeutralPose> poses;
    for (std::size_t i = 0; i < layers::shapeCount; ++i) {
        poses.push_back(layers::posed(body, layers::Shapes{}[static_cast<layers::ShapeName>(i)], centre));
    }
    for (const char* name : {"stand", "tuck", "stride", "raiseRight"}) {
        biped::Pose pose;
        pose.joints = biped::namedPose(name);
        poses.push_back(layers::neutralOf(body, biped::solve(body, biped::grounded(body, pose, 0, 0)), {}));
    }
    const auto distance = [&](const layers::NeutralPose& a, const layers::NeutralPose& b) {
        return layers::farthestCm(layers::jointsCm(body, a), layers::jointsCm(body, b));
    };
    constexpr double step = 1. / 120;
    double most = 0;
    for (std::size_t a = 0; a < poses.size(); ++a) {
        for (std::size_t b = 0; b < poses.size(); ++b) {
            for (int cut = 1; cut < 24; ++cut) { // (a third pose on every step of the way)
                const std::size_t c = (a + b + std::size_t(cut)) % poses.size();
                layers::NeutralPose drawn = poses[a];
                layers::Transition change;
                change.start(body, drawn, poses[b], .07);
                for (int i = 0; i < cut + 40; ++i) { // (none takes longer than a third of a second)
                    layers::NeutralPose next = poses[i < cut ? b : c];
                    if (i == cut) {
                        change.start(body, drawn, next, .07);
                    }
                    change.apply(next);
                    change.advance(step);
                    for (const math::Quat& turn : next.local) {
                        require(std::abs(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z +
                                         turn.w * turn.w - 1) < 1e-9,
                                "a turn is a turn");
                    }
                    const double way = distance(drawn, next);
                    require(i != 0 && i != cut ? true : way < 1e-6, "a change starts from what is drawn");
                    most = std::max(most, way);
                    drawn = next;
                }
                require(distance(drawn, poses[c]) < 1e-6, "and ends in the new pose");
            }
        }
    }
    std::printf("  the most a joint moves in a step: %.1f cm\n", most);
    require(most < .12 * 176, "no joint jumps on the way");
}

/// What drives the layers, on every step another state than on the last: a third state on every step of the
/// way from one to another, with a strike, a turn over and a turn round on the way.
void interrupted() {
    const biped::Body body(biped::defaultBodySpec());
    const layers::Animation animation;
    const math::Vec2 box{300, 200};
    const auto generatedAs = [&](const char* name, double yaw) {
        biped::Pose pose;
        pose.joints = biped::namedPose(name);
        pose.yawDeg = yaw;
        return biped::solve(body, biped::grounded(body, pose, box.x, box.y));
    };
    const std::array stands{generatedAs("stand", 0), generatedAs("stand", -180)},
        strides{generatedAs("stride", 0), generatedAs("stride", -180)};
    constexpr double step = 1. / 120;
    double most = 0;
    int composed = 0;
    // Draws one play of states; `stateAt` says which on each step. The strike, if any, begins at a step.
    const auto play = [&](int steps, const std::string& what, auto&& stateAt, std::optional<int> strikesAt,
                          int side) {
        layers::Composer composer(body, animation);
        std::array<math::Vec3, biped::boneCount> last{};
        double spin = 0;
        for (int i = 0; i < steps; ++i) {
            const layers::State state = stateAt(i);
            const bool idle = state == layers::State::Idle;
            layers::Moment now{
                .generated = (idle ? stands : strides)[side > 0 ? 0 : 1], .state = state, .box = box};
            now.yawDeg = side > 0 ? 0 : -180;
            now.asideDeg = asideOf(animation.facing, state);
            // (on the ground what is left of a turn is rolled out, as `Spin` has it)
            const double left = 360 * std::round(spin / 360) - spin;
            now.spinDegPerSecond = inAir(state) ? 540 * side : std::clamp(left / step, -540., 540.);
            spin += now.spinDegPerSecond * step;
            now.spinDeg = spin;
            now.landsIn = inAir(state) ? std::nullopt : std::optional(0.);
            now.seconds = step;
            double fromContact = 1;
            if (strikesAt && i >= *strikesAt && i < *strikesAt + 34) {
                fromContact = (i - *strikesAt - 8) * step;
                now.strike = {.number = 1, .seconds = fromContact, .aim = layers::Aim::Flat, .side = side};
            }
            const biped::Solved& her = composer.compose(now);
            ++composed;
            const bool contact = std::abs(fromContact) < .05 + step / 2;
            for (std::size_t bone = 0; bone < last.size(); ++bone) {
                const math::Quat& turn = her.bones[bone].rotation;
                require(std::abs(turn.x * turn.x + turn.y * turn.y + turn.z * turn.z + turn.w * turn.w - 1) <
                            1e-6,
                        "a turn is a turn, " + what);
                const math::Vec3 at = (her.bones[bone].end - composer.centre()) * (1 / body.unitsPerCm());
                const double way = i == 0 || contact ? 0 : math::length(at - last[bone]);
                if (way > .12 * 176 && way > most) {
                    std::printf("  %s, step %d: %s %.1f cm\n", what.c_str(), i,
                                body.bone(static_cast<biped::Bone>(bone)).id.c_str(), way);
                }
                most = std::max(most, way);
                last[bone] = at;
            }
        }
    };
    const auto stateOf = [](std::size_t i) { return static_cast<layers::State>(i % layers::stateCount); };
    for (std::size_t a = 0; a < layers::stateCount; ++a) {
        for (std::size_t b = 0; b < layers::stateCount; ++b) {
            for (int cut = 1; cut < 24; ++cut) {
                const std::size_t c = a + b + std::size_t(cut);
                const std::string what = std::string(labelOf(stateOf(a))) + " -> " +
                                         std::string(labelOf(stateOf(b))) + " -> " +
                                         std::string(labelOf(stateOf(c)));
                play(
                    20 + cut + 30, what, [&](int i) { return stateOf(i < 20         ? a
                                                                     : i < 20 + cut ? b
                                                                                    : c); },
                    cut % 3 == 0 ? std::optional(20 + cut / 2) : std::nullopt, cut % 2 ? 1 : -1);
            }
        }
    }
    for (std::size_t from = 0; from < layers::stateCount; ++from) { // (never the same for two steps)
        play(
            120, "another state on every step",
            [&](int i) { return stateOf(from + std::size_t(i) * (1 + from % 5)); }, 40, from % 2 ? 1 : -1);
    }
    std::printf("  the most a joint moves in one of %d steps: %.1f cm\n", composed, most);
    require(most < .12 * 176, "a joint jumps");
}

void limits() {
    const biped::Body body(biped::defaultBodySpec());
    const layers::LimitRules rules{.beyondDeg = 15};
    biped::Pose stride;
    stride.joints = biped::namedPose("stride");
    const layers::NeutralPose able =
        layers::neutralOf(body, biped::solve(body, biped::grounded(body, stride, 0, 0)), {});
    layers::NeutralPose same = able;
    limitLimbs(body, rules, 1, same);
    limitTrunk(body, rules, 1, same);
    require(layers::farthestCm(layers::jointsCm(body, able), layers::jointsCm(body, same)) < 1e-9,
            "a pose a body can take stays as it is");

    const auto chest = [&](const layers::NeutralPose& pose) {
        return placed(body, pose, {}).bones[biped::ClavicleR];
    };
    const auto worst = [&](const layers::NeutralPose& pose, std::initializer_list<biped::Bone> bones) {
        double most = 0;
        for (const biped::Bone bone : bones) {
            const layers::Excess over = layers::excessOf(body, bone, pose.local[bone]);
            most = std::max({most, over.way, over.turn});
        }
        return most;
    };
    for (const double turns : {-1., 1.}) {
        layers::NeutralPose pose = able;
        for (const biped::Bone bone : {biped::Spine1, biped::ThighR, biped::FootL, biped::Neck}) {
            pose.local[bone] = pose.local[bone] * math::expMap({.4 * turns, .5 * turns, 1.4 * turns});
        }
        layers::NeutralPose limited = pose;
        limitLimbs(body, rules, 1, limited);
        limitTrunk(body, rules, 1, limited);
        const double before = worst(pose, {biped::Spine1}),
                     after = worst(limited, {biped::Spine1, biped::Spine2, biped::Spine3});
        std::printf("  the first joint of the spine %.0f degrees over its range, then none more than %.0f\n",
                    before, after);
        require(before > 30 && after < before / 2, "the spine shares what is too much for one joint");
        // (back to an ellipse: over one end of its range takes a little of the other as well)
        require(worst(limited, {biped::Neck, biped::Head, biped::ThighR, biped::ShankR, biped::FootL}) <
                    1.5 * rules.beyondDeg,
                "no joint goes further than it may");
        layers::NeutralPose again = limited;
        limitLimbs(body, rules, 1, again);
        require(layers::farthestCm(layers::jointsCm(body, limited), layers::jointsCm(body, again)) < 1e-6,
                "what is within the limits stays");
        const auto was = chest(pose), is = chest(limited);
        require(math::length(was.end - is.end) < 1e-9, "the shoulders stay where they are");
        layers::NeutralPose half = pose;
        limitLimbs(body, rules, 0, half);
        limitTrunk(body, rules, 0, half);
        require(half.local[biped::ThighR].x == pose.local[biped::ThighR].x, "without the layer nothing");
    }
}

void settings() {
    layers::LayerSettings s;
    require(s.weight(Layer::Bat) == 1, "every layer acts at first");
    s[Layer::Bat].weight = .4;
    require(s.weight(Layer::Bat) == .4, "by its weight");
    s[Layer::Spin].solo = true;
    require(s.weight(Layer::Bat) == 0 && s.weight(Layer::Spin) == 1 && s.weight(Layer::Base) == 1,
            "with one solo only that one and the base act");
    s[Layer::Spin].mute = true;
    require(s.weight(Layer::Spin) == 0, "muted it does not act");
    for (std::size_t i = 0; i < layers::layerCount; ++i) {
        const Layer layer = static_cast<Layer>(i);
        require(layers::layerNamed(layers::nameOf(layer)) == layer && !layers::labelOf(layer).empty(),
                "a layer is found by its name");
    }
    require(!layers::layerNamed("no such layer"), "and no other");
}

/// Flat ground at y = 100.
struct Flat {
    platformer::Model model;
    struct Solid {
        bool operator()(double, double y) const {
            return y >= 100;
        }
    } ground;
    struct Walk {
        platformer::WalkCycle operator()(double) const {
            return {1, 100, .6};
        }
    } walk;
    platformer::Level level{ground, {0, -2000, 4000, 200}};
    platformer::Body body;
};

// What a flight is said to last is what it lasts, whatever is asked of the body on the way.
void flight() {
    Flat world;
    platformer::Body& body = world.body;
    platformer::place(body, world.model.params, world.level, {1000, 99});
    layers::Flight flight;
    const auto step = [&](platformer::Intent asked) {
        platformer::step(body, platformer::fixedStepSeconds, asked, world.level, world.model, world.walk);
        flight.step(body, asked, world.level, world.model, world.walk);
    };
    for (int i = 0; i < 30; ++i) {
        step({.move = 1});
    }
    require(flight.seconds() == 0 && flight.landsIn() == 0., "on the ground there is no flight");
    step({.move = 1, .jumpHeld = true, .jumpPressed = true});
    const double held = flight.seconds();
    int steps = 0;
    while (!body.onGround) {
        const double before = flight.seconds();
        step({.move = steps < 20 ? 1 : -1, .jumpHeld = steps < 12});
        ++steps;
        require(steps != 13 || flight.seconds() < before - .05, "let go, the jump is shorter at once");
        if (steps > 13) {
            require(std::abs(before - flight.seconds() - platformer::fixedStepSeconds) < 1e-9,
                    "every step is a step less to the ground");
        }
    }
    require(held > .5 && steps * platformer::fixedStepSeconds < held, "it was a whole jump");
    // From high up the end is out of sight at first.
    platformer::place(body, world.model.params, world.level, {1000, -1900});
    step({});
    require(flight.seconds() == layers::Flight::horizonSeconds && !flight.landsIn(), "out of sight");
}

// A wall ahead is found where the box will touch it, before she stands; and a flight past one goes on.
void flightToWalls() {
    struct Shaft {
        bool operator()(double x, double y) const {
            return y >= 1000 || x < 100 || (x >= 300 && y > 200);
        }
    } solid;
    Flat world;
    const platformer::Level level{solid, {0, -2000, 4000, 1100}};
    platformer::Body& body = world.body;
    platformer::place(body, world.model.params, level, {200, 700});
    layers::Flight flight;
    const auto step = [&](int move) {
        const platformer::Intent asked{.move = move};
        platformer::step(body, platformer::fixedStepSeconds, asked, level, world.model, world.walk);
        flight.step(body, asked, level, world.model, world.walk);
    };
    step(1);
    const auto wall = flight.meets(1);
    require(wall && !flight.meets(-1) && flight.slidesOn() == 1, "the wall she flies to and slides down");
    require(flight.clearSeconds() <= *wall && *wall < flight.seconds() + .02, "nothing touches her before");
    int steps = 0;
    for (; body.wall != 1 && steps < 200; ++steps) {
        step(1);
    }
    require(std::abs(steps * platformer::fixedStepSeconds - *wall) < .01, "she is there when it was said");
    platformer::place(body, world.model.params, level, {200, 700});
    flight.reset();
    step(1);
    step(0);
    for (int i = 0; i < 12; ++i) {
        step(-1);
    }
    require(!flight.meets(1) && flight.meets(-1) && flight.slidesOn() == -1, "steered back it is the other");
    // Across a gap too wide for the height she comes to stand first.
    platformer::place(body, world.model.params, level, {200, 980});
    flight.reset();
    step(1);
    require(!flight.meets(1) && !flight.meets(-1) && flight.slidesOn() == 0 && flight.landsIn(),
            "she lands before any wall");
}

// Onto a wall: she turns and reaches for it when it is near, whatever wall is ahead at the moment.
void leap() {
    constexpr double dt = 1. / 120;
    const layers::LeapRules rules;
    const layers::Shapes shapes;
    using Onto = layers::LeapInput::Onto;
    // Out of any jump: nothing of it until the wall is near, and all of it once she is there.
    for (const int side : {-1, 1}) {
        layers::Leap leap;
        double yaw = side > 0 ? 0 : -180;
        const double away = -180 - yaw;
        for (double left = .5; left > -.05; left -= dt) {
            leap.step(rules, {.onto = Onto{side, std::max(0., left), std::max(0., left)}}, dt);
            const double before = yaw;
            yaw = leap.on() ? leap.yawDeg(yaw) : yaw;
            require(leap.on() == (left < rules.seconds - 1e-9), "she leaps when the wall is near");
            require(std::abs(yaw - before) < 1900 * dt && std::abs(yaw - away) <= std::abs(before - away),
                    "she turns her back to it, and never the other way");
            require(leap.progress(0) <= leap.progress(), "between two steps she is between their places");
            require(!leap.betweenWalls(), "she comes from no wall");
        }
        require(leap.progress() == 1 && yaw == away && leap.awayDeg() == away && leap.turned(yaw) == 1,
                "she is there with her back to it");
        require(leap.yawDeg(away) == away, "with her back to it before, she stays so");
        leap.step(rules, {}, dt);
        require(!leap.on(), "no wall, no leap");
    }
    // Between two walls: off the one first, however short the way is, and the other arm from leap to leap.
    layers::Leap leap;
    std::optional<bool> before;
    for (const double way : {.12, .18, .6}) {
        for (const int from : {-1, 1}) {
            for (double left = way; left > 1e-9; left -= dt) {
                leap.step(rules, {.pushedOff = left == way ? from : 0, .onto = Onto{-from, left, left}}, dt);
                require(!leap.on() || way - left > .2 * way, "she leaves one wall before she is at the next");
                require(leap.betweenWalls() && leap.from() == from, "she is between two walls");
            }
            require(leap.progress() > .8 && leap.other() != before, "and there, the other arm first");
            before = leap.other();
            leap.step(rules, {.onto = Onto{-from, 0, 0}, .holds = true}, dt);
            require(!leap.betweenWalls() && !leap.other(), "she holds on: that was it");
        }
    }
    // Suddenly a wall is near: in time for sliding down it when she cannot turn before she touches it.
    leap = {};
    leap.step(rules, {.onto = Onto{1, .02, .4}}, dt);
    require(!leap.on(), "beside a wall she still goes up along she does not hurry");
    leap.step(rules, {.onto = Onto{1, 0, .02}}, dt);
    require(leap.on() && leap.progress() <= rules.fastestPerSecond * dt + 1e-9, "no jump of the progress");
    // The way back to the wall she has her back to: she stays so if she is there soon.
    leap = {};
    leap.step(rules, {.onto = Onto{-1, .3, .3}}, dt);
    require(leap.keepsBackTo(rules, 0) && !leap.keepsBackTo(rules, -180), "with her back to it she stays so");
    leap.step(rules, {.onto = Onto{-1, .6, .6}}, dt);
    require(!leap.keepsBackTo(rules, 0), "but not all the way");
    require(leapShape(shapes, {.wall = -1}) == shapes[layers::ShapeName::LeapReach] &&
                leapShape(shapes, {.turned = 0}) == shapes[layers::ShapeName::LeapFaced],
            "her feet reach for it behind her, or before her while she faces it");
    const layers::Shape one = leapShape(shapes, {}), two = leapShape(shapes, {.other = true});
    require(one.nearThigh == two.farThigh && one.batArm == two.batArm && otherLegFirst(two) == one,
            "the other leg does the same, the arms are where the wall is");
    for (const int wall : {-1, 1}) { // (behind her the arm that is on the wall when she slides down it)
        const layers::Shape there = leapShape(shapes, {.wall = wall});
        const double free = std::cos(there.freeArm * std::numbers::pi / 180),
                     bats = std::cos(there.batArm * std::numbers::pi / 180);
        require(wall > 0 ? free < -.5 && bats > .5 : bats < -.5 && free > .5, "the one arm is by the wall");
    }
}

// The turn over: added to, never set back, as fast as there is time, and at its end when she lands.
void spin() {
    using layers::TakeOff;
    const layers::SpinRules rules;
    constexpr double dt = 1. / 120;
    // Flies for so long after a take-off, then stands. Returns the angle at the landing.
    const auto fly = [&](layers::Spin& spin, TakeOff how, int way, double seconds) {
        for (double left = seconds; left > 1e-9; left -= dt) {
            const double before = spin.angleDeg();
            spin.step(rules,
                      {.takeOff = left == seconds ? how : TakeOff::None, .way = way, .flightSeconds = left},
                      dt);
            const double most = spin.tucked() ? rules.fastestTucked : rules.fastestOpen;
            require(std::abs(spin.angleDeg() - before) <= most * dt + 1e-9, "too fast");
            require(spin.angleDeg(0) == before, "between two steps she is between their angles");
        }
        return spin.angleDeg();
    };
    // An open turn in a flight of so long, seen only until `seconds` of it are over.
    const auto begin = [&](layers::Spin& spin, int way, double seconds, double flight) {
        for (double gone = 0; gone < seconds - 1e-9; gone += dt) {
            spin.step(rules,
                      {.takeOff = gone == 0 ? TakeOff::Aerial : TakeOff::None,
                       .way = way,
                       .flightSeconds = flight - gone},
                      dt);
        }
    };
    const auto stand = [&](layers::Spin& spin, int steps) {
        for (int i = 0; i < steps; ++i) {
            spin.step(rules, {}, dt);
        }
    };
    layers::Spin spin;
    require(fly(spin, TakeOff::Jump, 1, .6) == 0, "a jump off the ground does not turn her");
    require(fly(spin, TakeOff::Wall, 1, .6) == 0, "nor does one off a wall");
    require(std::abs(fly(spin, TakeOff::Aerial, 1, .6) - 360) < 45, "an aerial turns her once");
    require(!spin.tucked(), "open");
    stand(spin, 30);
    require(spin.angleDeg() == 360 && spin.leftDeg() == 0 && !spin.rollsOut(), "and she stands upright");
    fly(spin, TakeOff::Aerial, -1, .6);
    stand(spin, 30);
    require(spin.angleDeg() == 0, "the other way it goes back");
    // In the air one more turn on top of what is left, tucked.
    begin(spin, 1, .2, .6);
    require(std::abs(fly(spin, TakeOff::Double, 1, .7) - 720) < 60 && spin.tucked(), "two turns");
    stand(spin, 30);
    // Too little time for another: she tucks and opens, and what is under way ends in time.
    fly(spin, TakeOff::Aerial, 1, .4);
    fly(spin, TakeOff::Double, 1, .05);
    spin.step(rules, {.takeOff = TakeOff::Double, .way = 1, .flightSeconds = .35}, dt);
    require(spin.hopping(), "tucks without a turn");
    fly(spin, TakeOff::None, 1, .34);
    stand(spin, 60);
    require(!spin.hopping() && std::remainder(spin.angleDeg(), 360) == 0, "and opens");
    // Landed in the middle of a turn.
    layers::Spin cut;
    for (int i = 0; i < 40; ++i) {
        cut.step(rules, {.takeOff = i == 0 ? TakeOff::Aerial : TakeOff::None, .way = 1, .flightSeconds = .5},
                 dt);
    }
    const double landedAt = cut.angleDeg();
    cut.step(rules, {}, dt);
    require(landedAt > 60 && landedAt < 300 && cut.rollsOut(), "the rest is rolled out");
    stand(cut, 60);
    require(cut.angleDeg() == 360 && !cut.rollsOut(), "forward to the upright");
    // Hardly begun it is taken back.
    layers::Spin begun;
    begun.step(rules, {.takeOff = TakeOff::Aerial, .way = 1, .flightSeconds = .6}, dt);
    stand(begun, 60);
    require(begun.angleDeg() == 0, "a turn that had hardly begun is taken back");
    // A turn has a time of its own: in a long flight she is upright before it and after it.
    const auto turnsFor = [&](TakeOff how, double flight) {
        layers::Spin turned;
        std::pair<double, double> out{flight, 0}; // (from when to when after the take-off)
        for (double gone = 0; gone < flight - 1e-9; gone += dt) {
            turned.step(
                rules, {.takeOff = gone == 0 ? how : TakeOff::None, .way = 1, .flightSeconds = flight - gone},
                dt);
            if (turned.speedDegPerSecond() != 0) {
                out = {std::min(out.first, gone), gone + dt};
            }
        }
        require(turned.angleDeg() == 360, "it is a whole turn");
        return out;
    };
    for (const double flight : {.7, 1., 1.5}) {
        const auto [out, back] = turnsFor(TakeOff::Double, flight);
        require(out == 0 && back - out < rules.tuckedSeconds + 2 * dt, "a salto is over at once");
        const auto [from, to] = turnsFor(TakeOff::Aerial, flight);
        require(from == 0 && to < rules.openSeconds + 2 * dt, "and an aerial is short as well");
    }
    layers::Spin tooShort;
    require(fly(tooShort, TakeOff::Double, 1, rules.tuckBelowSeconds) == 0, "there is no time for a salto");
    layers::Spin justLong;
    require(fly(justLong, TakeOff::Double, 1, rules.tuckBelowSeconds + dt) > 270, "and now there is");
    // Off a wall or the ground in the middle of a turn she is upright a tenth of a second later: forward or
    // back, whichever is shorter, whatever comes in between, and with no jump of the angle.
    for (const TakeOff how : {TakeOff::Wall, TakeOff::Jump}) {
        for (double gone = .05; gone < .37; gone += .02) {
            layers::Spin turning;
            for (double at = 0; at < gone; at += dt) {
                turning.step(rules,
                             {.takeOff = at == 0 ? TakeOff::Double : TakeOff::None,
                              .way = 1,
                              .flightSeconds = .8 - at},
                             dt);
            }
            const double from = turning.angleDeg(), end = from < 180 ? 0 : 360;
            for (int i = 0; i < int(std::lround(rules.leftSeconds / dt)); ++i) {
                const double before = turning.angleDeg();
                require(i == 0 || turning.endsQuickly(), "she still turns");
                turning.step(
                    rules,
                    {.takeOff = i == 0 ? how : TakeOff::None, .way = -1, .flightSeconds = i < 6 ? .5 : 0.},
                    dt);
                require(std::abs(turning.angleDeg() - before) < 26, "the angle jumps");
            }
            require(turning.angleDeg() == end && !turning.endsQuickly() && !turning.rollsOut(),
                    "she is upright, the shorter way round");
            stand(turning, 10);
            require(turning.angleDeg() == end, "and stays so");
        }
    }
    // A single roll starts and ends at rest, including when its last tick is shorter.
    layers::Spin fall;
    double peak = 0, previous = 0;
    for (double left = rules.rollSeconds; left > 0; left -= dt) {
        fall.step(rules,
                  {.way = 1, .roll = layers::SpinInput::Roll{1 - left / rules.rollSeconds, left, true}}, dt);
        const double speed = (fall.angleDeg() - fall.angleDeg(0)) / dt;
        require(speed >= 0 && std::abs(speed - previous) < 220, "a roll starts or stops abruptly");
        peak = std::max(peak, speed);
        previous = speed;
    }
    require(fall.angleDeg() == 360 && peak <= rules.fastestRoll() && fall.speedDegPerSecond() == 0,
            "a single roll finishes upright at rest");
    // The controller's roll is one turn over its time, each of a row of them.
    layers::Spin roll;
    for (int n = 1; n <= 3; ++n) {
        for (double left = .5; left > 1e-9; left -= dt) {
            roll.step(rules, {.way = -1, .roll = layers::SpinInput::Roll{1 - left / .5, left}}, dt);
        }
        require(std::abs(roll.angleDeg() + 360 * n) < 30, "a roll is a turn");
        require(roll.speedDegPerSecond() < -600, "and goes over into the next without a stop");
    }
    // Off the edge of a slope she rolls at once, a moment before she touches it.
    layers::Spin over;
    for (double left = .5; left > 1e-9; left -= dt) {
        over.step(rules,
                  {.way = 1,
                   .flightSeconds = left > .45 ? .1 : 0,
                   .roll = layers::SpinInput::Roll{1 - left / .5, left}},
                  dt);
    }
    require(std::abs(over.angleDeg() - 360) < 30, "the ground does not take a roll back");
}

// In a jump the arms go up with it, round against each other and up again as she falls; the elbows and knees
// bend only the way they do; and the same jump is the same at any frame rate.
void balance() {
    const layers::Animation animation;
    using layers::State;
    struct Jumped {
        std::vector<layers::Shape> shapes;
        std::vector<layers::ShapeName> names;
    };
    enum class Way { On, Turns, Back }; // (all the way, with a salto over the top, or steered back there)
    // Up and down in .62 s.
    const auto jumped = [&](const layers::BalanceRules& rules, int perSecond, double weight = 1,
                            Way how = Way::On, bool toLeft = false) {
        Jumped out;
        layers::Balance balance;
        constexpr double flight = .62;
        for (int i = 0; i <= int(flight * perSecond); ++i) {
            const double t = double(i) / perSecond, rise = 1 - 2 * t / flight;
            State state = rise > .45 ? State::Rise : rise < -.35 ? State::Reach : State::Middle;
            const double way = how == Way::Back && t > .3 ? -1 : 1;
            state = how == Way::Turns && t > .2 && t < .4 ? State::Tuck : state;
            const layers::ShapeName name = state == State::Rise    ? layers::ShapeName::Rise
                                           : state == State::Tuck  ? layers::ShapeName::Tuck
                                           : state == State::Reach ? layers::ShapeName::Reach
                                                                   : layers::ShapeName::Middle;
            balance.step(rules, {.state = state,
                                 .risePerJump = rise,
                                 .alongPerRun = toLeft ? -way : way,
                                 .toLeft = toLeft,
                                 .seconds = i == 0 ? 0 : 1. / perSecond});
            layers::Shape shape = animation.shapes[name];
            balance.apply(rules, weight, shape);
            out.shapes.push_back(shape);
            out.names.push_back(name);
        }
        return out;
    };
    // How far a part goes from its place in the shape, degrees either way.
    const auto reach = [&](const Jumped& jump, double layers::Shape::* part) {
        std::pair<double, double> out{};
        for (std::size_t i = 0; i < jump.shapes.size(); ++i) {
            const double off = jump.shapes[i].*part - animation.shapes[jump.names[i]].*part;
            out = {std::min(out.first, off), std::max(out.second, off)};
        }
        return out;
    };
    const Jumped jump = jumped(animation.balance, 120);
    for (const auto& [part, least] : {std::pair{&layers::Shape::freeArm, 20.},
                                      {&layers::Shape::batArm, 20.},
                                      {&layers::Shape::nearThigh, 5.},
                                      {&layers::Shape::farThigh, 5.}}) {
        const auto [down, up] = reach(jump, part);
        require(down < -least || part == &layers::Shape::batArm, "a limb goes down for the balance");
        require(up > least || part == &layers::Shape::batArm, "and up");
        require(up - down > 2 * least, "a limb hardly moves in a jump");
    }
    const auto offAt = [&](double seconds, double layers::Shape::* part) {
        const auto i = std::size_t(seconds * 120);
        return jump.shapes[i].*part - animation.shapes[jump.names[i]].*part;
    };
    require(offAt(.12, &layers::Shape::freeArm) > 50 && offAt(.12, &layers::Shape::batArm) < -10,
            "both arms are thrown up with the jump");
    for (const Way how : {Way::On, Way::Turns, Way::Back}) {
        const Jumped seen = jumped(animation.balance, 120, 1, how);
        for (std::size_t i = 0; i < seen.shapes.size(); ++i) {
            const layers::Shape &is = seen.shapes[i], &was = animation.shapes[seen.names[i]];
            const auto bends = [](const layers::Shape& s, double layers::Shape::* upper,
                                  double layers::Shape::* lower) {
                return std::remainder(s.*lower - s.*upper, 360);
            };
            for (const auto& [upper, lower] :
                 {std::pair{&layers::Shape::freeArm, &layers::Shape::freeForearm},
                  {&layers::Shape::batArm, &layers::Shape::batForearm},
                  {&layers::Shape::nearThigh, &layers::Shape::nearShin},
                  {&layers::Shape::farThigh, &layers::Shape::farShin}}) {
                const double bent = bends(is, upper, lower), usual = bends(was, upper, lower);
                require(bent * usual > 0 && std::abs(bent) > std::min(10., std::abs(usual) - 1),
                        "an elbow or a knee bends the wrong way");
            }
            if (i == 0 || seen.names[i] != seen.names[i - 1]) {
                continue;
            }
            for (const layers::ShapePart& part : layers::shapeParts()) { // (degrees a step: 1800 a second)
                require(std::abs(is.*part.member - seen.shapes[i - 1].*part.member) < 15, "a part jumps");
            }
        }
    }
    // Turning over she keeps the shape of the turn, and after it her arms go out for her balance again.
    const Jumped salto = jumped(animation.balance, 120, 1, Way::Turns);
    double turning = 0, after = 0;
    for (std::size_t i = 0; i < salto.shapes.size(); ++i) {
        const double off = std::abs(salto.shapes[i].freeArm - animation.shapes[salto.names[i]].freeArm);
        turning = std::max(turning, i > 40 && i < 48 ? off : 0);
        after = std::max(after, i >= 48 ? off : 0);
    }
    require(turning < 15 && after > 40, "she balances after the turn, not in it");
    // Thrown off her way she balances, mirrored she does the same, nothing is left of it at no weight, and
    // frames do not matter.
    const Jumped back = jumped(animation.balance, 120, 1, Way::Back);
    double thrown = 0;
    for (std::size_t i = 0; i < back.shapes.size(); ++i) {
        thrown = std::max(thrown, std::abs(back.shapes[i].freeArm - jump.shapes[i].freeArm));
    }
    require(thrown > 15, "a change of her way in the air throws her arms out");
    require(jumped(animation.balance, 120, 1, Way::Back, true).shapes == back.shapes,
            "to the left it is the same");
    require(jumped(animation.balance, 120, 0).shapes.back() == animation.shapes[layers::ShapeName::Reach],
            "without weight the shape is as it was");
    const Jumped fine = jumped(animation.balance, 480);
    for (std::size_t i = 0; i < jump.shapes.size() && i * 4 < fine.shapes.size(); ++i) {
        require(std::abs(jump.shapes[i].freeArm - fine.shapes[i * 4].freeArm) < 3 ||
                    jump.names[i] != fine.names[i * 4],
                "another frame rate is another jump");
    }
}

// Half a turn about her own axis takes about a tenth of a second, and it does not go too far.
void facing() {
    const layers::FacingRules rules;
    layers::Facing facing;
    int steps = 0;
    while (facing.yawDeg() != -180 && steps < 100) {
        facing.step(rules.fastestDegPerSecond, -180, 1. / 120);
        require(facing.yawDeg() <= 0 && facing.yawDeg() >= -180,
                "she turns by the viewer's side, no further");
        ++steps;
    }
    require(steps > 12 && steps < 48, "in time: " + std::to_string(steps));
}

// The bat meets the same place against the box in every state, any way up, facing either way.
void everywhere() {
    const biped::Body body(biped::defaultBodySpec());
    const double height = 176;
    layers::Animation animation;
    biped::Pose stands;
    stands.joints = biped::namedPose("stride");
    double most = 0, aside = 0;
    for (const layers::Aim aim : {layers::Aim::Flat, layers::Aim::Down, layers::Aim::Up}) {
        std::optional<math::Vec3> grip, tip; // (against the box, forward the way she strikes)
        for (std::size_t s = 0; s < layers::stateCount; ++s) {
            const layers::State state = static_cast<layers::State>(s);
            for (int angle = 0; angle < 360; angle += 15) {
                for (const int side : {1, -1}) {
                    stands.yawDeg = side > 0 ? 0 : -180;
                    const biped::Solved generated =
                        biped::solve(body, biped::grounded(body, stands, 300, 200));
                    layers::Composer composer(body, animation);
                    const auto draw = [&](int step) -> const biped::Solved& {
                        layers::Moment now{.generated = generated, .state = state, .box = {300, 200}};
                        now.yawDeg = stands.yawDeg;
                        now.asideDeg = asideOf(animation.facing, state);
                        now.spinDeg = angle;
                        now.landsIn = inAir(state) ? std::nullopt : std::optional(0.);
                        now.seconds = 1. / 120;
                        if (step >= 0) {
                            now.strike = {
                                .number = 1, .seconds = (step - 8) / 120., .aim = aim, .side = side};
                        }
                        return composer.compose(now);
                    };
                    for (int step = -40; step < 8; ++step) {
                        draw(step);
                    }
                    const biped::Solved& her = draw(8);
                    const auto against = [&](math::Vec3 at) {
                        return math::Vec3{(at.x - 300) * side, at.y - 200, at.z * side} *
                               (1 / body.unitsPerCm());
                    };
                    const math::Vec3 held = against(her.attachments[0].grip),
                                     end = against(her.attachments[0].end);
                    grip = grip.value_or(held);
                    tip = tip.value_or(end);
                    const double off = std::max(math::length(held - *grip), math::length(end - *tip));
                    if (off > .3 || std::abs(end.z) > .05 ||
                        (angle % 90 == 0 && side > 0 && aim == layers::Aim::Flat)) {
                        std::printf("  %s, %s, %d degrees, side %d: %.1f cm off, stretch %.2f\n",
                                    std::string(nameOf(aim)).c_str(), std::string(labelOf(state)).c_str(),
                                    angle, side, off, composer.drawnArmStretch());
                    }
                    most = std::max(most, off);
                    aside = std::max({aside, std::abs(held.z), std::abs(end.z)});
                }
            }
        }
        std::printf("  %s: the grip %.0f cm ahead and %.0f up, the tip %.0f and %.0f\n",
                    std::string(nameOf(aim)).c_str(), grip->x, -grip->y, tip->x, -tip->y);
    }
    std::printf("  at most %.2f cm off, %.2f cm out of the plane\n", most, aside);
    require(aside < .1, "the bat lies in the plane of play at the contact");
    require(most < .02 * height, "the bat does not come to its place");
}

// Before the contact she bends away from it and at the contact toward it, upright and on her head, and stays
// so until the strike is over; on her feet and on a wall the legs know nothing of it.
void swing() {
    const biped::Body body(biped::defaultBodySpec());
    layers::Animation animation;
    biped::Pose stands;
    stands.joints = biped::namedPose("stride");
    layers::Animation unheld = animation; // (what the swing itself does with the legs)
    unheld.layers[Layer::Contacts].mute = true;
    double moved = 0; // the bones of the legs on her feet, as a share of their length
    double slipped = 0;
    for (std::size_t s = 0; s < layers::stateCount; ++s) {
        const layers::State state = static_cast<layers::State>(s);
        const bool feet = state <= layers::State::Wall, turns = state == layers::State::Cartwheel ||
                                                                state == layers::State::Tuck ||
                                                                state == layers::State::Roll;
        for (const int angle : {0, 180}) {
            for (const int side : {1, -1}) {
                if (!turns && angle != 0) {
                    continue;
                }
                stands.yawDeg = side > 0 ? 0 : -180;
                const biped::Solved generated = biped::solve(body, biped::grounded(body, stands, 300, 200));
                layers::Composer composer(body, animation), idle(body, animation), loose(body, unheld),
                    looseIdle(body, unheld);
                std::array<double, 3> ahead{}; // of the chest before the hips, the way she strikes
                for (int step = -40; step <= 32; ++step) {
                    layers::Moment now{.generated = generated, .state = state, .box = {300, 200}};
                    now.yawDeg = stands.yawDeg;
                    now.asideDeg = asideOf(animation.facing, state);
                    now.spinDeg = angle;
                    now.landsIn = inAir(state) ? std::nullopt : std::optional(0.);
                    now.seconds = 1. / 120;
                    const biped::Solved &without = idle.compose(now), &looseWithout = looseIdle.compose(now);
                    if (step >= 0) {
                        now.strike = {.number = 1, .seconds = (step - 8) / 120., .side = side};
                    }
                    const biped::Solved &her = composer.compose(now), &looseHer = loose.compose(now);
                    const math::Vec3 up =
                        math::rotate(her.bones[biped::Spine3].rotation, math::Vec3{0, 1, 0});
                    if (step == 4 || step == 9 || step == 32) {
                        ahead[step == 4 ? 0 : step == 9 ? 1 : 2] = up.x * side;
                    }
                    for (const biped::Bone leg :
                         {biped::ThighR, biped::ShankR, biped::ThighL, biped::ShankL}) {
                        const math::Vec3 way = looseHer.bones[leg].end - looseHer.bones[leg].start,
                                         was = looseWithout.bones[leg].end - looseWithout.bones[leg].start;
                        moved = std::max(moved, feet ? math::length(way - was) / math::length(was) : 0);
                    }
                    for (const biped::Bone foot : {biped::FootR, biped::FootL}) {
                        const double cm = math::length(her.bones[foot].start - without.bones[foot].start) /
                                          body.unitsPerCm();
                        slipped = std::max(slipped, feet && step > 0 ? cm : 0);
                    }
                }
                const std::string where = std::string(labelOf(state)) + ", " + std::to_string(angle) +
                                          " degrees, side " + std::to_string(side);
                if (side > 0) {
                    std::printf("  %s: %.2f, %.2f, %.2f\n", where.c_str(), ahead[0], ahead[1], ahead[2]);
                }
                require(ahead[1] - ahead[0] > .3, "she throws herself after the bat: " + where);
                require(ahead[2] > .3, "and stays there: " + where);
            }
        }
    }
    std::printf("  the legs on her feet: at most %.3f of their length aside\n", moved);
    std::printf("  and her feet at most %.2f cm from their places\n", slipped);
    require(moved < .1, "the legs go on as they were");
    require(slipped < 1, "her feet stay where they stand");
}

// After the contact the arm goes on with her, however she is turned over and whichever way she turns: when
// the arc is all her body's, and until the strike is over, the upper arm is never behind her head, nor
// further behind her back than a shoulder goes.
void follows() {
    const biped::Body body(biped::defaultBodySpec());
    const layers::Animation animation;
    biped::Pose stands;
    stands.joints = biped::namedPose("stride");
    double raised = 1,
           lowered = 1; // the least of how far ahead of her the upper arm points, 1 straight ahead
    for (const layers::State state : {layers::State::Tuck, layers::State::Cartwheel, layers::State::Rise}) {
        const double speed = state == layers::State::Rise ? 0 : 600;
        for (const layers::Aim aim : {layers::Aim::Flat, layers::Aim::Down, layers::Aim::Up}) {
            for (int turn = 0; turn < (speed > 0 ? 360 : 1); turn += 15) {
                for (const int side : {1, -1}) {
                    for (const int way : {1, -1}) {
                        stands.yawDeg = side > 0 ? 0 : -180;
                        const biped::Solved generated =
                            biped::solve(body, biped::grounded(body, stands, 300, 200));
                        layers::Composer composer(body, animation);
                        for (int step = -40; step <= 32; ++step) {
                            layers::Moment now{.generated = generated, .state = state, .box = {300, 200}};
                            now.yawDeg = stands.yawDeg;
                            now.asideDeg = asideOf(animation.facing, state);
                            // (once round it is as good as not turned over)
                            now.spinDeg = std::fmod(720 + turn + way * speed * (step - 8) / 120., 360);
                            now.spinDegPerSecond = way * speed;
                            now.seconds = 1. / 120;
                            if (step >= 0) {
                                now.strike = {
                                    .number = 1, .seconds = (step - 8) / 120., .aim = aim, .side = side};
                            }
                            const biped::Solved& her = composer.compose(now);
                            if ((step - 8) / 120. < animation.strike.carry) {
                                continue;
                            }
                            const layers::Placement upright{.yawDeg = her.yawDeg,
                                                            .spinRad = now.spinDeg * std::numbers::pi / 180};
                            const math::Vec3 arm =
                                math::rotate(math::conjugate(layers::frameOf(upright)),
                                             math::normalized(her.bones[biped::UpperarmR].end -
                                                              her.bones[biped::UpperarmR].start));
                            (arm.y > 0 ? raised : lowered) = std::min(arm.y > 0 ? raised : lowered, arm.x);
                        }
                    }
                }
            }
        }
    }
    std::printf("  the least ahead of her: %.2f raised, %.2f lowered\n", raised, lowered);
    require(raised > -.2, "the arm is not twisted behind her head");
    require(lowered > -.75, "nor behind her back");
}

void files() {
    layers::Animation animation;
    animation.layers[Layer::Spin].mute = true;
    animation.layers[Layer::Bat].weight = 1. / 3;
    animation.layers[Layer::Facing].solo = true;
    double plus = .1;
    for (const layers::Number& number : layers::numbersOf(animation)) { // every number, each its own value
        *number.value += plus += .013;
    }
    const std::string text = layers::toJson(animation);
    const layers::Animation again = layers::animationFromJson(text);
    require(again == animation && layers::toJson(again) == text, "a file read and written again is the same");
    require(layers::animationFromJson(layers::toJson({})) == layers::Animation{},
            "so is one with nothing set");
    const auto path = std::filesystem::temp_directory_path() / "prkos-layers-test.json";
    layers::save(animation, path);
    require(layers::load(path) == animation, "saved and loaded");
    std::filesystem::remove(path);
    const std::string head = R"({"format": "prkos.layered-animation", "version": )";
    for (const std::string& wrong :
         {std::string("{"), std::string(R"({"version": 1})"), head + "99}", head + R"(1, "layres": {}})",
          head + R"(1, "layers": {"spni": {}}})", head + R"(1, "layers": {"spin": {"mute": 1}}})",
          head + R"(1, "shapes": {"rise": {"toe": 1}}})", head + R"(1, "air": {"drift": "x"}})"}) {
        bool refused = false;
        try {
            layers::animationFromJson(wrong, "a file");
        } catch (const std::runtime_error& error) {
            refused = std::string(error.what()).starts_with("a file: ");
        }
        require(refused, "a file that is wrong is refused with its name: " + wrong);
    }
}
} // namespace

int main(int argc, char** argv) try {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "neutral") {
        neutral();
    } else if (rule == "shapes") {
        shapes();
    } else if (rule == "transition") {
        transition();
    } else if (rule == "interrupted") {
        interrupted();
    } else if (rule == "limits") {
        limits();
    } else if (rule == "settings") {
        settings();
    } else if (rule == "flight") {
        flight();
    } else if (rule == "flight-to-walls") {
        flightToWalls();
    } else if (rule == "leap") {
        leap();
    } else if (rule == "spin") {
        spin();
    } else if (rule == "balance") {
        balance();
    } else if (rule == "facing") {
        facing();
    } else if (rule == "swing") {
        swing();
    } else if (rule == "everywhere") {
        everywhere();
    } else if (rule == "follows") {
        follows();
    } else if (rule == "files") {
        files();
    } else {
        std::fprintf(stderr,
                     "usage: layers_tests "
                     "neutral|shapes|transition|interrupted|limits|settings|flight|flight-to-walls|leap|spin|"
                     "balance|facing|swing|everywhere|follows|files\n");
        return 2;
    }
    std::printf("engine.layers.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.layers FAILED: %s\n", error.what());
    return 1;
}
