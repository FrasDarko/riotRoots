// engine.layers.<rule>: the parts a layered animation is made of, each by itself.
#include "prkos/motion/layers/animation.hpp"
#include "prkos/motion/layers/neutralPose.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>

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
            const math::Vec3 centre{box.x, box.y - own.centreCm().y * body.unitsPerCm(), 0};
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
          head + R"(1, "layers": {"spni": {}}})", head + R"(1, "layers": {"spin": {"mute": 1}}})"}) {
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
    } else if (rule == "settings") {
        settings();
    } else if (rule == "files") {
        files();
    } else {
        std::fprintf(stderr, "usage: layers_tests neutral|settings|files\n");
        return 2;
    }
    std::printf("engine.layers.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.layers FAILED: %s\n", error.what());
    return 1;
}
