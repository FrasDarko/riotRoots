/// @file
/// @brief Room shapes around their functional space: every preset keeps the drawn rectangle clear and
/// keeps to its limits, a seed repeats it, a save keeps it, and a dug room takes its shape into the
/// rock only as far as the rock over it allows.
#include "riot/level/excavation.hpp"
#include "riot/level/levelDocument.hpp"
#include "riot/level/spatialSurvey.hpp"
#include "riot/procgen/architecture/roomShape.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace {
using namespace riot;
using namespace riot::architecture;
constexpr double eps = 1e-6;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}
Region roomIn(Bounds bounds, std::string purpose, RoomShape shape = {}) {
    Region room{u"room", bounds, std::move(purpose), "auto", {}, true, false, {}};
    room.envelope.emplace();
    room.envelope->shape = std::move(shape);
    return room;
}
// The faces meet, run one way each, stand on the floor and keep out of the space (the roof with
// its slab under it).
void keepsClear(const ShellOutline& o, Bounds space, double slab, const std::string& what) {
    require(o.left.size() >= 2 && o.roof.size() >= 2 && o.right.size() >= 2, what + ": a face is missing");
    require(o.left.front() == o.roof.front() && o.right.front() == o.roof.back(),
            what + ": faces do not meet");
    require(std::abs(o.left.back().y - space.bottom) < eps && std::abs(o.right.back().y - space.bottom) < eps,
            what + ": a wall does not stand on the floor");
    for (const auto* wall : {&o.left, &o.right}) {
        require(std::ranges::adjacent_find(*wall, [](auto a, auto b) { return b.y <= a.y; }) == wall->end(),
                what + ": a wall turns back");
    }
    require(std::ranges::adjacent_find(o.roof, [](auto a, auto b) { return b.x <= a.x; }) == o.roof.end(),
            what + ": the roof turns back");
    // Points and the middles of the segments between them (sampled at most .1 m apart).
    for (const auto* face : {&o.left, &o.roof, &o.right}) {
        for (size_t i = 0; i < face->size(); ++i) {
            const auto p = (*face)[i], q = (*face)[std::min(i + 1, face->size() - 1)];
            for (const auto s : {p, WorldPoint{(p.x + q.x) * .5, (p.y + q.y) * .5}}) {
                require(!(s.x > space.left + eps && s.x < space.right - eps && s.y > space.top - slab + .01),
                        what + ": the shell enters the functional space");
            }
        }
    }
}
double gap(const Ring& a, const Ring& b) {
    if (a.size() != b.size()) {
        return INFINITY;
    }
    double most = 0.;
    for (size_t i = 0; i < a.size(); ++i) {
        most = std::max(most, std::hypot(a[i].x - b[i].x, a[i].y - b[i].y));
    }
    return most;
}

void presets() {
    const Bounds boxes[] = {{-4, 4, -2.5, 2.5}, {-6, 6, -3, 3}, {-1.5, 1.5, -1.5, 1.5}, {-10, 10, -2, 2}};
    for (const auto preset : shapePresets()) {
        for (const auto purpose : {"hall", "workshop", "tower", "wing", "storage", "passage"}) {
            for (const auto box : boxes) {
                for (const std::uint32_t seed : {1u, 37u, 9001u}) {
                    auto room = roomIn(box, purpose);
                    room.envelope->shape = presetShape(preset, room, seed);
                    const auto what = std::string(preset) + " " + purpose + " " +
                                      std::to_string(box.right - box.left) + " seed " + std::to_string(seed);
                    const auto shape = effectiveShape(room, seed);
                    keepsClear(shapeOutline(shape, box, {}, .3), box, .3, what);
                    keepsClear(roomOutline(room, seed, {}), box, 0., what);
                    require(roomOutline(room, seed, {}).roof == roomOutline(room, seed, {}).roof,
                            what + ": the same seed gave another shape");
                    // The parameters stand for their control points: either builds the same outline.
                    auto pointed = shape;
                    pointed.points = shapePoints(shape, box, .3);
                    const auto a = shapeOutline(shape, box, {}, .3), b = shapeOutline(pointed, box, {}, .3);
                    require(gap(a.left, b.left) < 1e-6 && gap(a.roof, b.roof) < 1e-6 &&
                                gap(a.right, b.right) < 1e-6,
                            what + ": control points differ from their parameters");
                }
            }
        }
    }
    // A shape departs from the box: a vaulted hall rises over it, a trapezoid's feet stand out.
    const Bounds hall{-6, 6, -3, 3};
    auto room = roomIn(hall, "hall");
    room.envelope->shape = presetShape("vaulted", room, 5);
    const auto vault = roomOutline(room, 5, {});
    require(std::ranges::min(vault.roof, {}, &WorldPoint::y).y < vault.roof.front().y - 1.,
            "A vaulted roof does not rise over its heads");
    room.envelope->shape = presetShape("trapezoid", room, 5);
    const auto trapezoid = roomOutline(room, 5, {});
    require(trapezoid.left.back().x < hall.left - .5 && trapezoid.right.back().x > hall.right + .5,
            "A trapezoid does not stand wider at its feet");
    room.envelope->shape = presetShape("irregular", room, 5);
    const auto first = roomOutline(room, 5, {});
    room.envelope->shape = presetShape("irregular", room, 6);
    require(roomOutline(room, 6, {}).roof != first.roof, "Another seed gave the same irregular shape");
    // A custom outline drawn into the space is pushed back out of it.
    room.envelope->shape = {};
    room.envelope->shape.preset = "custom";
    room.envelope->shape.points = {
        {0, 1, false}, {.4, .5, true}, {.5, -.2, false}, {.6, .5, true}, {1, 1, false}};
    keepsClear(roomOutline(room, 5, {}), hall, 0., "custom points");
}

void limits() {
    const Bounds box{-5, 5, -3, 3};
    auto room = roomIn(box, "hall");
    room.envelope->shape = presetShape("composite", room, 3);
    const auto shape = effectiveShape(room, 3);
    ShapeLimits shared;
    shared.left = shared.roof = false;
    const auto plain = shapeOutline(shape, box, shared, .3);
    keepsClear(plain, box, 0., "shared sides");
    require(std::ranges::all_of(plain.left, [&](auto p) { return std::abs(p.x - box.left) < eps; }) &&
                std::ranges::all_of(plain.roof, [&](auto p) { return std::abs(p.y - box.top) < eps; }),
            "A shared side or roof is not plain");
    ShapeLimits near;
    near.leftM = near.rightM = .2;
    near.upM = .5;
    const auto held = shapeOutline(shape, box, near, .3);
    for (const auto* face : {&held.left, &held.roof, &held.right}) {
        for (const auto p : *face) {
            require(p.x > box.left - .2 - eps && p.x < box.right + .2 + eps && p.y > box.top - .5 - eps,
                    "A shape reached past its neighbours' limits");
        }
    }
    // Scale 0 keeps none of the shape: a plain box with a level roof.
    const auto box0 = roomOutline(room, 3, {}, 0.);
    require(
        std::ranges::all_of(box0.left, [&](auto p) { return std::abs(p.x - box.left) < eps; }) &&
            std::ranges::all_of(box0.right, [&](auto p) { return std::abs(p.x - box.right) < eps; }) &&
            std::ranges::all_of(box0.roof, [&](auto p) { return std::abs(p.y - box0.roof.front().y) < eps; }),
        "A shape kept at scale 0 is not a plain box");
}

void document() {
    // Rise and bow of the former boundary edits become the room's custom shape.
    const auto legacy = LevelDocument::parse(R"({
      "version": 3, "units": "m",
      "generation": {"structure": "4.2", "space": "3.2", "assets": "slikarski-c-1",
                     "architecture": "industrija-1.3", "seed": 37},
      "paths": [],
      "environment": {"areas": [{
        "id": "forge", "purpose": "wing", "snap": false,
        "bounds": {"left": -6, "right": 6, "top": -2.3, "bottom": 2.9},
        "roomEnvelopeV1": {"boundaries": {
          "left": {"riseM": 1.7, "bowM": 0.56},
          "roof": {"riseM": 0.7, "bowM": 1.05},
          "floor": {"riseM": 0.2}}}}]}
    })");
    const auto& shape = legacy.regions.front().envelope->shape;
    require(shape.preset == "custom" && shape.leftLeanM == -1.7 && shape.leftBowM == .56 &&
                shape.roofCurveM == 1.05 && std::abs(shape.roofAsymmetry - .7 / 3.6) < 1e-9 &&
                shape.floorRiseM == .2,
            "Legacy rise and bow were not carried into the room's shape");
    const auto saved = legacy.serialize();
    require(saved.find("riseM") == std::string::npos && saved.find("\"shape\"") != std::string::npos,
            "A save kept the legacy edits or lost the shape");
    auto reopened = LevelDocument::parse(saved);
    require(reopened.regions == legacy.regions, "The shape changed through a save");
    // Control points and an untouched automatic shape survive a save too.
    reopened.regions.front().envelope->shape.points = {
        {0, 1, false}, {-.1, -.2, true}, {1.1, -.1, false}, {1, 1}};
    require(LevelDocument::parse(reopened.serialize()).regions == reopened.regions,
            "Control points were lost");
    reopened.regions.front().envelope->shape = {};
    require(reopened.serialize().find("\"shape\"") == std::string::npos, "An automatic shape was written");
    reopened.regions.front().envelope->shape.preset = "pagoda";
    bool refused = false;
    try {
        LevelDocument::parse(reopened.serialize());
    } catch (const std::exception&) {
        refused = true;
    }
    require(refused, "An unknown preset was accepted");
}

void digging() {
    // A vaulted hall deep in a bank is dug for its whole shape, in strips that follow the vault.
    GroundSurvey ground;
    ground.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-20, 3}, {20, 3}, {20, 30}, {-20, 30}}));
    ground.walks.push_back({u"bank-top", {{-20, 3}, {20, 3}}});
    LevelDocument document;
    document.authored.seed = 11;
    auto room = roomIn({-6, 6, 12, 18}, "hall");
    room.envelope->shape = presetShape("vaulted", room, 11);
    document.regions.push_back(room);
    const auto cut = installation(room, 11);
    require(cut && cut->strips.size() > 3, "A shaped room was not dug in strips");
    const auto middle = std::ranges::min(cut->strips, {}, &Bounds::top).top;
    require(middle < cut->strips.front().top - 1. && middle < cut->strips.back().top - 1.,
            "The strips do not follow the vault");
    Excavator excavator;
    const auto deep = excavator.dig(document, ground);
    require(deep.cuts.at(u"room").shapeScale == 1. && !deep.ground.solids.at(u"bank")->contains({0, 11.}),
            "The vault was not dug out of the rock");
    // Under thin cover the same hall is dug for less of its shape and the surface stays whole.
    room.bounds = {-6, 6, 4.6, 10.6};
    document.regions = {room};
    const auto shallow = excavator.dig(document, ground);
    require(shallow.cuts.at(u"room").shapeScale < 1. &&
                shallow.ground.solids.at(u"bank")->contains({0, 3.1}) && shallow.ground.walks.size() == 1,
            "A shallow room broke through the surface or cut its walk");
}
} // namespace

int main() {
    try {
        presets();
        limits();
        document();
        digging();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
