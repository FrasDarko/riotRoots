// engine.layers.<rule>: the parts a layered animation is made of, each by itself.
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/neutralPose.hpp"
#include "prkos/motion/layers/transition.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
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
                for (int i = 0; i < 60; ++i) {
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
    } else if (rule == "settings") {
        settings();
    } else if (rule == "files") {
        files();
    } else {
        std::fprintf(stderr, "usage: layers_tests neutral|shapes|transition|settings|files\n");
        return 2;
    }
    std::printf("engine.layers.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.layers FAILED: %s\n", error.what());
    return 1;
}
