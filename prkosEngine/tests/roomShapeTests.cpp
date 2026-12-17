/// @file
/// @brief Room shapes around their functional space: every preset keeps the drawn rectangle clear and
/// keeps to its limits, a seed repeats it, a save keeps it, and a dug room takes its shape into the
/// rock only as far as the rock over it allows. A tunnel keeps its clearance under any ceiling profile,
/// rooms and tunnels stand their frames clear of windows and doorways, and a save keeps all their settings.
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/polygonChecks.hpp"
#include "prkos/level/constructionIslands.hpp"
#include "prkos/level/excavation.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/level/spatialSurvey.hpp"
#include "prkos/procgen/architecture/roomShape.hpp"
#include "prkos/procgen/architecture/tunnelShape.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos;
using namespace prkos::architecture;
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

void tunnelLinesKeepClear() {
    // A climbing path: every floor profile under every ceiling profile keeps the clearance, has no step
    // and repeats itself.
    const Ring path{{0, 0}, {6, 0}, {12, -3}, {18, -3}};
    for (const auto floor : tunnelFloorProfiles()) {
        for (const auto ceiling : tunnelCeilingProfiles()) {
            TunnelDesign design;
            design.floorProfile = floor;
            design.ceilingProfile = ceiling;
            const auto lines = tunnelLines(path, design, .3);
            const auto what = std::string(floor) + " floor, " + std::string(ceiling) + " ceiling";
            require(lines == tunnelLines(path, design, .3), what + ": not repeatable");
            require(lines.floor.size() == lines.ceiling.size() && lines.floor.size() == lines.roof.size() &&
                        lines.floor.front() == path.front() && lines.floor.back() == path.back(),
                    what + ": the lines do not span the path");
            for (size_t i = 0; i < lines.floor.size(); ++i) {
                const auto f = lines.floor[i], c = lines.ceiling[i];
                require(c.x == f.x && f.y - c.y >= design.clearanceM - eps &&
                            std::abs(c.y - lines.roof[i].y - .3) < eps,
                        what + ": the clearance is not kept");
                if (i > 0) {
                    const auto a = lines.floor[i - 1];
                    require(f.x > a.x && f.x - a.x <= .25 + eps &&
                                std::abs(f.y - a.y) <= .5 * (f.x - a.x) + eps,
                            what + ": the floor steps");
                    require(std::abs(c.y - lines.ceiling[i - 1].y) <= .35, what + ": the ceiling steps");
                }
            }
        }
    }
    // The flares raise the ceiling at the mouths and ease into the clearance over the transition.
    TunnelDesign flared;
    flared.entranceFlareM = 1.;
    flared.exitFlareM = 0.;
    const auto lines = tunnelLines({{0, 0}, {12, 0}}, flared, .3);
    require(std::abs(lines.ceiling.front().y - (-flared.clearanceM - 1.)) < eps &&
                std::abs(lines.ceiling.back().y + flared.clearanceM) < eps &&
                std::abs(sampleSurface(lines.ceiling, 6.).value() + flared.clearanceM) < eps,
            "The flares do not open the mouths");
    // An arched ceiling rises between its springings; a level one is level.
    TunnelDesign arched;
    arched.ceilingProfile = "arched";
    arched.entranceFlareM = arched.exitFlareM = 0.;
    const auto vault = tunnelLines({{0, 0}, {9, 0}}, arched, .3);
    require(std::abs(sampleSurface(vault.ceiling, 4.5).value() + arched.clearanceM + arched.ceilingRiseM) <
                1e-3,
            "The arched ceiling does not rise to its crown");
    arched.ceilingProfile = "level";
    const auto level = tunnelLines(path, arched, .3);
    require(std::ranges::all_of(level.ceiling, [&](auto p) { return p.y == level.ceiling.front().y; }),
            "The level ceiling is not level");
}

// Two stores dug into either end of a deep bank, 22 m apart, joined by a tunnel.
GroundSurvey deepBank() {
    GroundSurvey ground;
    ground.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-20, 3}, {20, 3}, {20, 30}, {-20, 30}}));
    ground.walks.push_back({u"bank-top", {{-20, 3}, {20, 3}}});
    return ground;
}
LevelDocument pairInRock() {
    LevelDocument document;
    for (const auto& [id, bounds] :
         {std::pair{u"east", Bounds{11, 21, 12, 17}}, std::pair{u"west", Bounds{-21, -11, 12, 17}}}) {
        Region room{id, bounds, "storage", "auto", {}, true, false, {}};
        room.envelope.emplace();
        document.regions.push_back(std::move(room));
    }
    return document;
}
const Building& buildingOf(const ConstructionIslands& islands, const Id& owner) {
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& building : site.plan->buildings) {
            if (building.owner == owner) {
                return building;
            }
        }
    }
    throw std::runtime_error("A building was not built");
}
std::vector<const RoomPiece*> piecesOf(const Building& building, std::string_view boundary) {
    std::vector<const RoomPiece*> found;
    for (const auto& piece : building.shell) {
        if (piece.boundary == boundary) {
            found.push_back(&piece);
        }
    }
    return found;
}
// Where a rib stands: the middle of its column, halfway up.
double ribAt(const RoomPiece& rib) {
    const auto [top, bottom] = std::ranges::minmax(rib.outline, {}, &WorldPoint::y);
    const double middle = (top.y + bottom.y) * .5;
    double low = INFINITY, high = -INFINITY;
    for (size_t i = 0; i < rib.outline.size(); ++i) {
        const auto a = rib.outline[i], b = rib.outline[(i + 1) % rib.outline.size()];
        if ((a.y - middle) * (b.y - middle) <= 0. && a.y != b.y) {
            const double x = std::lerp(a.x, b.x, (middle - a.y) / (b.y - a.y));
            low = std::min(low, x);
            high = std::max(high, x);
        }
    }
    return (low + high) * .5;
}

// Rooms side by side keep their own shapes but where they share a wall, meet in a cove where a lower
// roof runs into a taller wall, and a room that cannot be built changes nothing about its neighbours.
// The rooms stand on a surveyed footing.
void neighbours() {
    auto plan = [](std::initializer_list<std::string_view> areas) {
        std::string json =
            R"({"version":3,"units":"m","generation":{"structure":"4.2","space":"3.2",)"
            R"("assets":"slikarski-c-1","architecture":"industrija-1.3","seed":37},"paths":[],)"
            R"("foundationBeds":[{"id":"bed","left":-22,"right":22,"top":2.9,"depth":0.85}],)"
            R"("environment":{"areas":[)";
        for (const auto area : areas) {
            json += std::string(json.back() == '[' ? "" : ",") + std::string(area);
        }
        auto islands = std::make_shared<ConstructionIslands>();
        islands->update(LevelDocument::parse(json + "]}}"), {});
        return islands;
    };
    auto area = [](std::string_view id, std::string_view purpose, Bounds b) {
        char text[256];
        std::snprintf(text, sizeof text,
                      R"({"id":"%s","purpose":"%s","snap":false,"bounds":{"left":%g,"right":%g,"top":%g,)"
                      R"("bottom":%g},"roomEnvelopeV1":{}})",
                      std::string(id).c_str(), std::string(purpose).c_str(), b.left, b.right, b.top,
                      b.bottom);
        return std::string(text);
    };
    auto crown = [](const Ring& roof) { return std::ranges::min(roof, {}, &WorldPoint::y).y; };
    const auto high = area("high", "workshop", {-8, 0, -4, 2.9});
    const auto low = area("low", "hall", {0, 7, -1, 2.9});
    const auto alone = buildingOf(*plan({low}), u"low").profiles;
    const auto joined = plan({high, low});
    const auto& beside = buildingOf(*joined, u"low").profiles;
    require(crown(alone.at("roof")) < -1.5 &&
                std::abs(crown(beside.at("roof")) - crown(alone.at("roof"))) < .02,
            "A taller neighbour flattened a room's roof");
    const auto& wall = buildingOf(*joined, u"high").profiles.at("right");
    require(std::ranges::all_of(wall, [](WorldPoint p) { return p.y < -1.6 || std::abs(p.x) < eps; }),
            "A wall left the line it shares with a lower neighbour");

    // Where a lower roof meets a taller room's wall, a cove rounds the corner between them: a physical
    // piece of the lower room, out of both spaces, filling against both. Plain rooms are not joined.
    const auto hall = area("hall", "hall", {-8, 0, -6, 2.9});
    const auto works = area("works", "workshop", {0, 9, -1, 2.9});
    const auto withHall = plan({hall, works});
    const auto joints = piecesOf(buildingOf(*withHall, u"works"), "joint");
    require(joints.size() == 1 && joints.front()->properties.physical && joints.front()->peer == u"hall",
            "A lower roof was not joined to the taller wall beside it");
    const auto& cove = joints.front()->outline;
    const auto [left, right] = std::ranges::minmax(cove, {}, &WorldPoint::x);
    const auto [top, bottom] = std::ranges::minmax(cove, {}, &WorldPoint::y);
    require(right.x - left.x > .3 && bottom.y - top.y > .3 && left.x > -.1 && bottom.y < -1. && top.y > -6.,
            "The cove does not sit in the corner over the lower roof");
    auto solidOf = [](const Building& building, WorldPoint p) {
        return std::ranges::any_of(building.shell, [&](const RoomPiece& piece) {
            return piece.boundary != "joint" && piece.properties.physical && insidePolygon(p, piece.outline);
        });
    };
    bool clear = true;
    for (double x = left.x; x <= right.x; x += .05) {
        for (double y = top.y; y <= bottom.y; y += .05) {
            const WorldPoint p{x, y};
            clear &= !insidePolygon(p, cove) || !((x > -8 && x < 0 && y > -6) || (x > 0 && x < 9 && y > -1));
        }
    }
    require(clear, "A cove entered a room's space");
    require(solidOf(buildingOf(*withHall, u"hall"), {left.x + .01, (top.y + bottom.y) * .5}) ||
                solidOf(buildingOf(*withHall, u"hall"), {left.x + .02, bottom.y - .1}),
            "A cove does not meet the wall it rounds into");
    require(piecesOf(buildingOf(*plan({hall, works}), u"works"), "joint").front()->outline == cove,
            "A cove differs from one plan to the next");
    auto plainArea = [&](std::string_view id, std::string_view purpose, Bounds b) {
        auto text = area(id, purpose, b);
        text.replace(text.find(R"("roomEnvelopeV1":{})"), 19,
                     R"("roomEnvelopeV1":{"organicContours":false})");
        return text;
    };
    require(
        piecesOf(buildingOf(*plan({plainArea("hall", "hall", {-8, 0, -6, 2.9}), works}), u"works"), "joint")
            .empty(),
        "A plain room was joined");

    // A room too high over the ground to stand is not built, and its neighbour keeps its shape.
    const auto tall = area("tall", "workshop", {0, 7, -6, 2.9});
    const auto floating = area("floating", "storage", {7, 12, -14, -5});
    const auto withFloating = plan({tall, floating});
    bool built = true;
    try {
        (void)buildingOf(*withFloating, u"floating");
    } catch (const std::exception&) {
        built = false;
    }
    require(!built, "A room in the air was built");
    require(buildingOf(*withFloating, u"tall").profiles == buildingOf(*plan({tall}), u"tall").profiles,
            "A room that is not built changed its neighbour's shape");

    // A bridge between two towers standing on a hall stands on the hall's roof, on a prop at each end.
    // Between two towers that stand beside it down to the ground, the bridge rests on their walls, with
    // a bracket under each end of its floor. With a tower on one side only it stands nowhere.
    const auto bridge = area("bridge", "hall", {-3, 6.5, -10.5, -8.5});
    auto restsOn = [](const Building& building, std::u16string_view peer) {
        return std::ranges::any_of(building.roots, [&](const Mount& m) { return m.id == peer; });
    };
    const auto overHall =
        plan({area("west", "workshop", {-8, -3, -11, -6}), area("east", "workshop", {6.5, 11, -11.5, -6}),
              bridge, area("under", "hall", {-8, 11, -6, 2.9})});
    const auto& propped = buildingOf(*overHall, u"bridge");
    require(!piecesOf(propped, "left-bearing").empty() && !piecesOf(propped, "right-bearing").empty() &&
                restsOn(propped, u"under"),
            "A bridge over a room did not stand on its roof");
    // A prop stands again at the back of the bridge and the roof under it, and the roof's face running
    // back stays whole under it: the prop is drawn over its front. (The tower beside its foot, as deep as
    // the roof, hides the face behind its own wall.)
    const auto* prop = piecesOf(propped, "left-bearing").front();
    const double foot = std::ranges::max(prop->outline, {}, &WorldPoint::y).x + .15;
    const double reach = std::ranges::max(prop->outline, {}, &WorldPoint::x).x;
    require(prop->rearRowM >= 2 * prop->depthM, "A prop under a deep room on a deep roof has no rear row");
    const auto& under = buildingOf(*overHall, u"under");
    require(std::ranges::any_of(piecesOf(under, "roof"),
                                [&](const RoomPiece* roof) {
                                    return std::ranges::any_of(roof->tops, [&](const RoomTop& face) {
                                        return face.line.front().x < foot && face.line.back().x > reach;
                                    });
                                }),
            "A prop cut the face running back from the roof it stands on");
    const auto west = area("west", "workshop", {-8, -3, -11, 2.9});
    const auto between = plan({west, area("east", "workshop", {6.5, 11, -11.5, 2.9}), bridge});
    const auto& carried = buildingOf(*between, u"bridge");
    require(restsOn(carried, u"west") && restsOn(carried, u"east") &&
                piecesOf(carried, "left-bearing").empty() && piecesOf(carried, "right-bearing").empty(),
            "A bridge between two towers did not rest on their walls");
    const auto brackets = piecesOf(carried, "joint");
    require(brackets.size() == 2 &&
                std::ranges::all_of(brackets,
                                    [](const RoomPiece* piece) {
                                        return std::ranges::all_of(piece->outline,
                                                                   [](WorldPoint p) { return p.y > -8.8; });
                                    }),
            "A bridge resting on walls has no bracket under each end of its floor");
    bool stands = true;
    try {
        (void)buildingOf(*plan({west, bridge}), u"bridge");
    } catch (const std::exception&) {
        stands = false;
    }
    require(!stands, "A bridge with a tower on one side only was built");
}

void tunnelSettings() {
    // A tunnel takes the designer's geometry: an arched ceiling, dug out of the rock at its crowns.
    const Id joint = compositeId({u"tunnel", u"east", u"west"});
    auto document = pairInRock();
    auto& edit = document.tunnels[joint];
    edit.geometry.ceilingProfile = "arched";
    edit.geometry.ceilingRiseM = 1.;
    Excavator excavator;
    const auto dug = excavator.dig(document, deepBank());
    const auto tunnel = std::ranges::find(dug.passages, joint, &Region::id);
    require(tunnel != dug.passages.end() && tunnel->envelope->tunnel == edit.geometry,
            "The tunnel did not take the designer's geometry");
    const auto& roof = tunnel->envelope->boundaries.at("roof").lockedProfile;
    const auto& floor = tunnel->envelope->boundaries.at("floor").lockedProfile;
    size_t crown = 0;
    for (size_t i = 0; i < roof.size(); ++i) {
        require(floor[i].y - roof[i].y >= edit.geometry.clearanceM, "The tunnel lost its clearance");
        crown = roof[i].y - floor[i].y < roof[crown].y - floor[crown].y ? i : crown;
    }
    require(floor[crown].y - roof[crown].y > edit.geometry.clearanceM + .9,
            "The tunnel's ceiling was not arched");
    require(!dug.ground.solids.at(u"bank")->contains(
                {roof[crown].x, floor[crown].y - edit.geometry.clearanceM - .8}),
            "The arched crown was not dug out of the rock");
    // One that would break through the surface is dug plain: here a single room just under the
    // surface, flared at both mouths of its way out.
    LevelDocument shallow;
    Region room{u"room", {-4, 4, 1, 6}, "hall", "auto", {}, true, false, {}};
    room.envelope.emplace();
    shallow.regions.push_back(room);
    for (const auto side : {u"left", u"right"}) {
        auto& flared = shallow.tunnels[compositeId({u"tunnel", u"room", side})].geometry;
        flared.entranceFlareM = flared.exitFlareM = 2.;
    }
    GroundSurvey bank;
    bank.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-10, 3}, {10, 3}, {10, 9}, {-10, 9}}));
    bank.walks.push_back({u"bank-top", {{-10, 3}, {10, 3}}});
    Excavator other;
    const auto plain = other.dig(shallow, bank);
    require(!plain.passages.empty() &&
                std::ranges::all_of(plain.passages,
                                    [](const Region& passage) {
                                        return passage.envelope->tunnel->entranceFlareM == 0. &&
                                               passage.envelope->tunnel->exitFlareM == 0.;
                                    }),
            "A flared tunnel broke through the surface");
}

void frames() {
    // A hall standing in the open gets posts between its walls, clear of its window, each a little
    // different, never collided with, standing in front of the rear wall.
    GroundSurvey ground;
    ground.solids[u"bank"] =
        std::make_shared<const SolidRegion>(solidRegion({{-30, 3}, {30, 3}, {30, 9}, {-30, 9}}));
    ground.walks.push_back({u"bank-top", {{-30, 3}, {30, 3}}});
    LevelDocument document;
    Region hall{u"room", {-8, 8, -3, 3}, "hall", "auto", {}, true, false, {}};
    hall.envelope.emplace();
    document.regions.push_back(hall);
    ConstructionIslands islands;
    islands.update(document, ground);
    {
        const auto& building = buildingOf(islands, u"room");
        const auto ribs = piecesOf(building, "frame-rib");
        require(ribs.size() >= 2, "A wide hall was not framed");
        const auto rear = piecesOf(building, "rear");
        require(rear.size() == 1 && !rear.front()->holes.empty(), "The hall lost its window");
        for (const auto* rib : ribs) {
            require(rib->role == RoomRole::Frame && !rib->properties.physical &&
                        rib->depthM < building.wallDepth,
                    "A rib is collided with or stands at the rear wall");
            require(std::ranges::all_of(rib->outline, [&](auto p) { return p.x > -8. && p.x < 8.; }),
                    "A rib left the room");
            const double x = ribAt(*rib);
            for (const auto& hole : rear.front()->holes) {
                const auto [west, east] = std::ranges::minmax(hole, {}, &WorldPoint::x);
                require(x < west.x - .1 || x > east.x + .1, "A rib stands in front of the window");
            }
        }
        require(!piecesOf(building, "frame-head").empty() && !piecesOf(building, "frame-sill").empty(),
                "The ribs are not tied by beams");
    }
    // Closer ribs stand at uneven distances; no support stands none.
    document.regions.front().envelope->frame.spacingM = 2.;
    document.regions.front().envelope->infill.windowDensity = 0.;
    islands.update(document, ground);
    {
        const auto ribs = piecesOf(buildingOf(islands, u"room"), "frame-rib");
        require(ribs.size() >= 5, "Closer spacing did not add ribs");
        std::vector<double> xs;
        for (const auto* rib : ribs) {
            xs.push_back(ribAt(*rib));
        }
        std::ranges::sort(xs);
        double least = INFINITY, most = 0.;
        for (size_t i = 1; i < xs.size(); ++i) {
            least = std::min(least, xs[i] - xs[i - 1]);
            most = std::max(most, xs[i] - xs[i - 1]);
        }
        require(most - least > .1, "The ribs repeat at one distance");
        require(piecesOf(buildingOf(islands, u"room"), "rear").front()->holes.empty(),
                "A window density of zero left a window");
    }
    document.regions.front().envelope->frame.support = "none";
    islands.update(document, ground);
    require(std::ranges::none_of(buildingOf(islands, u"room").shell,
                                 [](const auto& piece) { return piece.role == RoomRole::Frame; }),
            "A room without support was framed");
    // Spread windows; recessed bays where the infill leaves the frame bare, clear of the windows.
    auto& infill = document.regions.front().envelope->infill;
    infill = {};
    infill.openingSpread = 1.;
    islands.update(document, ground);
    require(piecesOf(buildingOf(islands, u"room"), "rear").front()->holes.size() == 3,
            "The windows were not spread");
    infill = {};
    infill.coverage = .7;
    islands.update(document, ground);
    {
        const auto& building = buildingOf(islands, u"room");
        const auto bays = piecesOf(building, "rear-reveal");
        require(!bays.empty(), "Partial coverage left no bays");
        for (const auto* bay : bays) {
            const auto [west, east] = std::ranges::minmax(bay->outline, {}, &WorldPoint::x);
            require(east.x - west.x < .3 * infill.panelSpacingM + 1e-6 && east.x - west.x > .5 &&
                        !bay->properties.physical,
                    "A bay is not as wide as the infill leaves bare");
            for (const auto& hole : piecesOf(building, "rear").front()->holes) {
                const auto [left, right] = std::ranges::minmax(hole, {}, &WorldPoint::x);
                require(east.x < left.x || west.x > right.x, "A bay runs through a window");
            }
        }
    }
    // A tunnel meets each room with one portal and keeps its arched ribs clear of their walls.
    ConstructionIslands rock;
    rock.update(pairInRock(), deepBank());
    const auto& tunnel = buildingOf(rock, compositeId({u"tunnel", u"east", u"west"}));
    const auto portals = piecesOf(tunnel, "frame-portal");
    const auto ribs = piecesOf(tunnel, "frame-rib");
    require(portals.size() == 2 && ribs.size() >= 2, "The tunnel was not framed with a portal at each room");
    for (const auto* rib : ribs) {
        const double x = ribAt(*rib);
        require(x > -11. + 1. && x < 11. - 1., "A tunnel rib crowds a room's wall");
    }
}

void settingsDocument() {
    auto document = pairInRock();
    auto& design = *document.regions.front().envelope;
    design.frame.support = "braced";
    design.frame.curvature = .8;
    design.infill.coverage = .6;
    auto& edit = document.tunnels[compositeId({u"tunnel", u"east", u"west"})];
    edit.geometry.ceilingProfile = "segmented";
    edit.frame.spacingM = 3.;
    const auto saved = document.serialize();
    const auto reopened = LevelDocument::parse(saved);
    require(reopened.regions == document.regions && reopened.tunnels == document.tunnels,
            "Frame, infill or tunnel settings changed through a save");
    require(LevelDocument::parse(pairInRock().serialize()).serialize().find("tunnelsV1") ==
                    std::string::npos &&
                pairInRock().serialize().find("\"frame\"") == std::string::npos,
            "Default settings were written");
    auto refused = [&](auto change) {
        auto copy = document;
        change(copy);
        try {
            copy.validate();
        } catch (const std::exception&) {
            return true;
        }
        return false;
    };
    require(refused([](LevelDocument& d) { d.regions.front().envelope->frame.support = "gears"; }) &&
                refused([](LevelDocument& d) { d.regions.front().envelope->infill.coverage = 2.; }) &&
                refused([](LevelDocument& d) { d.tunnels.begin()->second.geometry.clearanceM = 1.; }),
            "An invalid frame, infill or tunnel setting was accepted");
}
} // namespace

int main() {
    try {
        presets();
        limits();
        document();
        digging();
        tunnelLinesKeepClear();
        neighbours();
        tunnelSettings();
        frames();
        settingsDocument();
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
