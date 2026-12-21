// What buildings set into the rock leave where they meet it (prkos/procgen/terrainContact): the rules of the
// traces, where a joint is and where none is, what is fed and what is not, what keeps clear of what; on a
// whole level that nothing it is made from changes, that nothing stands in a wall or on nothing, that the
// order, the threads and the way there change nothing, and that a building moved away leaves nothing.
//
//     terrain_contact_tests rules | places | level <level.json> | seeds <level.json>
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/procgen/terrainContact/shell.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"
#include "prkos/render/buildingVertices.hpp"
#include "procgen/terrainContact/src/distanceField.hpp"
#include "procgen/terrainContact/src/fracture.hpp"
#include "procgen/terrainContact/src/model.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <thread>

namespace {
using prkos::Bounds;
using prkos::Path;
using prkos::WorldPoint;
using namespace prkos::terrainContact;
namespace b = prkos::buildings;
namespace tc = prkos::terrain::contact;
namespace scene = prkos::terrain::scene;

int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
bool near(double a, double b, double by = 1e-9) {
    return std::abs(a - b) <= by;
}

// ---- a rock made of boxes -------------------------------------------------------------------------
constexpr double units = 24;

scene::Scene emptyRock() {
    scene::Scene s;
    s.proj.px = 0;
    s.proj.py = prkos::Perspective{}.rise;
    s.visual.version = prkos::terrain::ochreVisualVersion;
    s.noiseSeed = 12345;
    return s;
}
/// A block of rock over `at` in the level, from `front` to `back` metres behind the buildings' front.
void addBox(scene::Scene& s, const Bounds& at, double front, double back, int kind = scene::KIND.BODY) {
    const double down = prkos::walkFrontM - s.proj.py * front;
    const auto ring = [&] {
        prkos::terrain::Ring r;
        for (const WorldPoint p :
             {WorldPoint{at.left, at.top}, {at.right, at.top}, {at.right, at.bottom}, {at.left, at.bottom}}) {
            r.push_back(p.x * units);
            r.push_back((p.y + down) * units);
        }
        return r;
    }();
    scene::Prism p;
    p.id = int(s.prisms.size());
    p.kind = kind;
    p.z = front * units;
    p.depth = (back - front) * units;
    p.front = {ring};
    p.walls.push_back({ring, 0, p.depth});
    s.prisms.push_back(std::move(p));
}
std::shared_ptr<const TerrainContact> contactOf(const scene::Scene& s, std::span<const b::Building> built,
                                                std::span<const Path> walks = {},
                                                const TerrainContact* previous = nullptr,
                                                Settings settings = {}) {
    return build({.scene = &s, .frontZ = 0, .buildings = built, .walks = walks, .previous = previous},
                 settings);
}

bool sameBlocks(const TerrainContact& x, const TerrainContact& y) {
    const auto equal = [](const auto& p, const auto& q) { return p && q ? *p == *q : !p && !q; };
    if (bool(x.layer) != bool(y.layer) || x.shell.size() != y.shell.size()) {
        return false;
    }
    if (x.layer && !std::ranges::equal(x.layer->blocks, y.layer->blocks, equal)) {
        return false;
    }
    return std::ranges::equal(x.shell, y.shell, equal);
}
/// Everything loose of one kind.
std::vector<tc::LooseTriangle> loose(const TerrainContact& c, std::optional<tc::Loose> kind = {}) {
    std::vector<tc::LooseTriangle> out;
    if (c.layer) {
        for (const auto& block : c.layer->blocks) {
            for (const auto& t : block->loose) {
                if (!kind || t.kind == *kind) {
                    out.push_back(t);
                }
            }
        }
    }
    return out;
}
/// Whether a triangle is a piece of broken rock in its place, not something lying about.
bool ofRock(tc::Loose kind) {
    return kind == tc::Loose::Fragment || kind == tc::Loose::Broken;
}
/// Everything of the faces that is gone.
std::vector<tc::Gone> goneOf(const TerrainContact& c) {
    std::vector<tc::Gone> out;
    if (c.layer) {
        for (const auto& block : c.layer->blocks) {
            out.insert(out.end(), block->gone.begin(), block->gone.end());
        }
    }
    return out;
}
/// Triangles by where they lie in a plane, for "what is over this point".
class Cover {
public:
    using Corners = std::array<std::array<double, 2>, 3>;
    void add(const Corners& c, int id) {
        const auto [x0, x1] = std::minmax({c[0][0], c[1][0], c[2][0]});
        const auto [y0, y1] = std::minmax({c[0][1], c[1][1], c[2][1]});
        for (int y = cell(y0); y <= cell(y1); ++y) {
            for (int x = cell(x0); x <= cell(x1); ++x) {
                cells[{x, y}].push_back(int(all.size()));
            }
        }
        all.push_back({c, id});
    }
    /// `take(id, weights of its corners)` for every triangle over the point.
    template <class Take> void at(double x, double y, Take&& take) const {
        const auto found = cells.find({cell(x), cell(y)});
        if (found == cells.end()) {
            return;
        }
        for (const int k : found->second) {
            const auto& [c, id] = all[size_t(k)];
            const double area =
                (c[1][0] - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (c[1][1] - c[0][1]);
            if (std::abs(area) < 1e-9) {
                continue;
            }
            const double b1 = ((x - c[0][0]) * (c[2][1] - c[0][1]) - (c[2][0] - c[0][0]) * (y - c[0][1])) /
                              area,
                         b2 = ((c[1][0] - c[0][0]) * (y - c[0][1]) - (x - c[0][0]) * (c[1][1] - c[0][1])) /
                              area;
            if (b1 >= -1e-6 && b2 >= -1e-6 && b1 + b2 <= 1 + 1e-6) {
                take(id, std::array{1 - b1 - b2, b1, b2});
            }
        }
    }

private:
    static int cell(double v) {
        return int(std::floor(v / .25));
    }
    std::map<std::pair<int, int>, std::vector<int>> cells;
    std::vector<std::pair<Corners, int>> all;
};
/// The most sediment on the buildings inside a box.
double mostSediment(const TerrainContact& c, const Bounds& in) {
    double most = 0;
    for (const auto& block : c.shell) {
        for (const auto& strip : block->strips) {
            for (size_t k = 0; k < strip.masks.size(); ++k) {
                const auto& at = strip.columns[k % strip.columns.size()];
                if (inside(in, {at.x, at.y})) {
                    most = std::max(most, strip.masks[k].sediment / 255.);
                }
            }
        }
    }
    return most;
}

// ---- rules: the numbers of section 10.1 that need no scene ------------------------------------------
// The index of a strip's edge finds the place nearestOnEdge() finds, bit for bit, for a winding edge and
// points near it, far off it and on its columns.
void edgeIndex() {
    namespace contact = prkos::terrain::contact;
    contact::StripMap strip;
    for (int i = 0; i < 203; ++i) {
        const float x = float(i) * .07f, y = float(std::sin(i * .11) * 2 + std::cos(i * .37) * .3);
        strip.columns.push_back({x, y, 0, 1});
    }
    const contact::EdgeIndex edge(strip);
    int apart = 0, found = 0;
    for (int k = 0; k < 4000; ++k) {
        const double x = -1 + (k % 80) * .2, y = -3 + (k / 80) * .12, near = k % 3 == 0 ? 5. : .3;
        const auto a = edge.nearest(x, y, near), b = contact::nearestOnEdge(strip, x, y, near);
        apart +=
            a.has_value() != b.has_value() || (a && (a->column != b->column || a->distanceM != b->distanceM));
        found += a.has_value();
    }
    for (const auto& c : strip.columns) {
        const auto a = edge.nearest(c.x, c.y, .1), b = contact::nearestOnEdge(strip, c.x, c.y, .1);
        apart += !a || !b || a->column != b->column || a->distanceM != b->distanceM;
    }
    expect(apart == 0 && found > 1000, "the edge's index finds the place the whole edge does");
    contact::StripMap single;
    single.columns.push_back({1, 1, 0, 1});
    expect(!contact::EdgeIndex(single).nearest(1, 1, 1) &&
               !contact::EdgeIndex(contact::StripMap{}).nearest(0, 0, 1),
           "and none on an edge of less than two columns");
}

void rules() {
    edgeIndex();
    expect(upOf(-1) == 1 && upOf(0) == 0 && upOf(1) == 0, "only what looks up carries sediment");
    expect(upOf(-.45) == 0 && upOf(-.92) == 1, "nothing at 63 degrees and steeper");
    expect(band(0, .5) == 1 && band(.5, .5) == 0 && band(.8, .5) == 0, "a band ends at its width");
    expect(near(retreatLimit(Joint::Portal, .15), .03), "15 cm of rock at a portal: 3 cm at most");
    expect(retreatLimit(Joint::Portal, .12) == 0 && near(retreatLimit(Joint::Portal, 5), .50) &&
               near(retreatLimit(Joint::Side, 5), .45) && near(retreatLimit(Joint::Roof, 5), .40) &&
               near(retreatLimit(Joint::Foundation, 5), .25),
           "the most an edge breaks back, by the kind of joint");
    expect(retreatLimit(Joint::Anchor, 5) == 0 && retreatLimit(Joint::Platform, 5) == 0,
           "never at an anchor or a platform");

    const Traces traces(prkos::terrain::visual::mix32(7u ^ 2u));
    const Receiver full{1, 1, 1};
    const Geology rock{.hardness = .3, .boundaryM = .02, .wet = .8, .s = 1, .t = 2};
    bool whole = false, alone = true;
    double least = 1, most = 0;
    for (int k = 0; k < 4000; ++k) {
        const Point3 p{k * .173, k * .057 - 40, (k % 40) * .09};
        // With everything that brings it at 1 nothing but the gate and the noise is left.
        const double s = traces.sediment(p, 0, Joint::Foundation, full);
        const double gate = traces.gate(p), n = traces.noise(p, .24, 110);
        const double patch = std::clamp((n - .22) / (.58 - .22), 0., 1.);
        alone = alone && near(s, gate * patch * patch * (3 - 2 * patch));
        whole = whole || s == 1;
        for (const double d : {reachM, reachM + .001, 3.}) {
            const auto a = traces.at(p, rock, d, Joint::Side);
            alone = alone && a.excavation == 0 && a.erosion == 0 && a.minerals == 0 &&
                    traces.sediment(p, d, Joint::Roof, full) == 0;
        }
        const auto shell = traces.at(p, rock, 0, Joint::Side, false);
        alone = alone && shell.excavation == 0 && shell.erosion == 0;
        alone = alone && traces.sediment(p, 0, Joint::Roof, {0, 1, 1}) == 0 &&
                traces.sediment(p, 0, Joint::Roof, {1, 0, 1}) == 0 &&
                traces.sediment(p, 0, Joint::Anchor, full) == 0;
        const double relief = traces.relief(p, traces.at(p, rock, 0, Joint::Portal), 1, 1, true);
        const double onShell = traces.relief(p, shell, 1, 1, false);
        alone = alone && std::abs(relief) <= .04 && std::abs(onShell) <= .004;
        least = std::min(least, gate);
        most = std::max(most, gate);
    }
    expect(alone, "the traces are the product of what brings them, and end 80 cm from the joint");
    expect(whole, "sediment is 1 where everything brings it");
    expect(least == 0 && most == 1, "the gate leaves gaps along a joint");

    // Along a joint the rock is torn open here and all but whole there, within the limits of both.
    size_t torn = 0, intact = 0, bare = 0, covered = 0;
    bool within = true;
    const int places = 2000;
    for (int k = 0; k < places; ++k) {
        const Point3 p{k * .37, k * .11 - 40, (k % 7) * .4};
        const double force = traces.force(p, Joint::Side, .5), zone = traces.breakZone(p, force),
                     back = traces.retreat(p, force, .45), cover = traces.cover(p),
                     heap = traces.heap(p, cover);
        torn += zone > 1;
        intact += force < .1;
        bare += cover == 0;
        covered += heap > .25;
        within = within && force >= 0 && force <= 1 && (zone == 0 || (zone >= .40 && zone <= reachBreakM)) &&
                 back >= 0 && back <= .45 && cover >= 0 && cover <= 1 && heap <= highestHeapM &&
                 (cover > 0 || heap < 0) && traces.force(p, Joint::Anchor, 1) == 0 &&
                 traces.force(p, Joint::Platform, 1) == 0;
    }
    expect(within, "a break reaches 0.40 to 1.50 m, its edge and its heaps stay within their limits");
    expect(torn > places / 5 && intact > places / 5,
           "stretches torn open take turns with stretches all but untouched (" + std::to_string(torn) + ", " +
               std::to_string(intact) + ")");
    expect(bare > places / 5 && covered > places / 10,
           "stretches without sediment with stretches under it (" + std::to_string(bare) + ", " +
               std::to_string(covered) + ")");

    // Along a surface, not through a wall standing on it.
    Chart chart;
    const int n = 40;
    for (int i = 0; i < n; ++i) {
        chart.u.push_back((i + .5) * .025);
        chart.v.push_back((i + .5) * .025);
    }
    chart.valid.assign(size_t(n) * n, 1);
    for (int j = 0; j < n - 1; ++j) {
        chart.valid[chart.index(20, j)] = 0;
    }
    const Seed seed{0, 0, 0, 1, 0, 0, 0};
    const auto field = fieldOf(chart, std::span{&seed, 1}, .8);
    expect(near(field[chart.index(10, 5)].distanceM, chart.u[10], 1e-5), "straight where nothing stands");
    expect(field[chart.index(22, 2)].seed < 0 && field[chart.index(22, n - 1)].distanceM > chart.u[22] - 1e-5,
           "behind a wall only round its end");
    chart.height.assign(size_t(n), 0.);
    for (int i = 10; i < n; ++i) {
        chart.height[size_t(i)] = .02;
    }
    const auto level = fieldOf(chart, std::span{&seed, 1}, .8, .01);
    expect(level[chart.index(8, 5)].seed == 0 && level[chart.index(12, 5)].seed < 0,
           "sediment does not climb more than a centimetre");
}

// ---- places: joints, feeds and barriers among boxes ---------------------------------------------------
void places() {
    const b::Style style;
    const b::Room hall{u"hall", {0, 12, -6, 0}};
    const auto built = b::generate(std::span{&hall, 1}, style);
    const double deep = style.depthM;

    { // the outlines cross in the picture, the depths are 30 cm apart
        auto behind = emptyRock(), before = emptyRock();
        addBox(behind, {-8, 2, -12, 4}, deep + .30, deep + 3);
        addBox(before, {-8, 2, -12, 4}, -3, -.30);
        expect(contactOf(behind, built)->pieces.empty() && contactOf(before, built)->pieces.empty(),
               "rock 30 cm behind or in front of a building does not meet it");
        expect(!contactOf(behind, built)->layer, "and there is no layer at all");
    }
    { // sunk into the rock at its left
        auto rock = emptyRock();
        addBox(rock, {-8, 2, -12, 4}, 1.5, 6);
        const auto c = contactOf(rock, built);
        expect(!c->pieces.empty() && c->layer, "a hall sunk into the rock leaves joints");
        expect(std::ranges::all_of(c->pieces, [](const Piece& p) { return near(p.depthM, 1.5); }),
               "at the depth of the rock's face");
        expect(std::ranges::none_of(
                   c->pieces,
                   [](const Piece& p) { return p.a.x > .3 && p.a.x < 1.7 && p.a.y > -4.5 && p.a.y < -1.5; }),
               "none inside the hall");
        expect(contactOf(rock, built, {}, nullptr, {.version = 0})->pieces.empty() &&
                   !contactOf(rock, built, {}, nullptr, {.version = 0})->layer,
               "version 0 makes nothing");
        // Two rooms that touch are one building: nothing on the seam, the same outline once.
        const std::vector<b::Room> pair{{u"left", {0, 6, -6, 0}}, {u"right", {6, 12, -6, 0}}};
        auto wide = emptyRock();
        addBox(wide, {-8, 20, -12, 4}, 1.5, 6);
        const auto two = b::generate(pair, style);
        const auto seam = contactOf(wide, two);
        expect(std::ranges::none_of(
                   seam->pieces,
                   [](const Piece& p) { return p.a.y > -4.5 && p.a.y < -1.5 && p.a.x > .5 && p.a.x < 11.5; }),
               "no joint on the seam of two rooms");
        std::vector<std::pair<double, double>> at;
        for (const auto& p : seam->pieces) {
            at.push_back({(p.a.x + p.b.x) / 2, (p.a.y + p.b.y) / 2});
        }
        std::ranges::sort(at);
        expect(std::ranges::adjacent_find(at) == at.end(), "and every joint is there once");
        // The order the rooms come in changes nothing.
        const std::vector<b::Room> turned{pair[1], pair[0]};
        expect(sameBlocks(*seam, *contactOf(wide, b::generate(turned, style))),
               "the order of the rooms changes nothing");
        auto mixed = wide, other = emptyRock();
        addBox(mixed, {-8, -2, -12, 4}, .5, 1.5);
        addBox(other, {-8, 20, -12, 4}, 1.5, 6);
        addBox(other, {-8, -2, -12, 4}, .5, 1.5);
        std::ranges::reverse(other.prisms);
        expect(sameBlocks(*contactOf(mixed, two), *contactOf(other, two)),
               "nor does the order of the rock's pieces");
    }
    { // a roof in the open: rock beside the walls only
        auto rock = emptyRock();
        addBox(rock, {-8, 20, -3, 4}, 1.5, 6);
        const auto c = contactOf(rock, built);
        expect(!c->pieces.empty(), "the walls meet the rock");
        expect(mostSediment(*c, {1, 11, -8, -5}) == 0, "a roof with no rock above it gets no sediment");
        expect(std::ranges::none_of(loose(*c),
                                    [](const auto& t) {
                                        const auto& p = t.corners[0];
                                        return p.x > 1 && p.x < 11 && p.y < -5;
                                    }),
               "and no heaps or stones");
    }
    { // a roof fed by the rock standing on it, over many places
        size_t heaps = 0, stones = 0;
        double most = 0, highest = 0, highestStone = 0;
        for (int k = 0; k < 12; ++k) {
            b::Room room = hall;
            room.bounds = {k * 40., k * 40. + 24, -6, 0};
            const auto one = b::generate(std::span{&room, 1}, style);
            auto rock = emptyRock();
            addBox(rock, {k * 40. - 8, k * 40. + 32, -12, 4}, 1.5, 6);
            const auto c = contactOf(rock, one);
            heaps += c->stats.heaps;
            stones += c->stats.stones;
            const Bounds roof{k * 40. + 2, k * 40. + 22, -8, -5};
            most = std::max(most, mostSediment(*c, roof));
            for (const auto& t : loose(*c)) {
                if (ofRock(t.kind)) {
                    continue;
                }
                for (const auto& v : t.corners) {
                    if (inside(roof, {v.x, v.y})) {
                        double top = 1e9; // the roof under it
                        for (const auto& piece : c->pieces) {
                            if (piece.joint == Joint::Roof && std::abs(piece.a.x - v.x) < .03) {
                                top = std::min(top, piece.a.y);
                            }
                        }
                        auto& high = t.kind == tc::Loose::Sediment ? highest : highestStone;
                        high = std::max(high, top - v.y);
                    }
                }
            }
        }
        expect(most > .6 && heaps > 10 && stones > 0,
               "a roof the rock stands on has sediment, heaps, stones");
        expect(highest > .25 && highest <= highestHeapM && highestStone < highestHeapM + .35,
               "heaps of some decimetres, stones a little higher");
        std::printf("12 roofs of 24 m: %zu heaps up to %.2f m high, %zu stones up to %.2f m\n", heaps,
                    highest, stones, highestStone);
    }
    { // 15 cm of rock beside a wall: too little to spare
        auto rock = emptyRock();
        addBox(rock, {-.9, 2, -12, 4}, 1.5, 6);
        const auto c = contactOf(rock, built);
        double furthest = 0;
        for (const auto& p : c->pieces) {
            if (p.joint == Joint::Side) {
                furthest = std::max(furthest, p.retreatM);
            }
        }
        expect(furthest <= .30 * .66, "never more than 30 % of the rock that is there");
    }
    { // the walkable plates never break, and keep their edges free of things
        auto rock = emptyRock();
        addBox(rock, {-8, 2, -12, 4}, 1.5, 6, scene::KIND.CAP);
        const auto c = contactOf(rock, built);
        expect(!c->pieces.empty() &&
                   std::ranges::all_of(c->pieces,
                                       [](const Piece& p) { return p.zoneM == 0 && p.retreatM == 0; }) &&
                   goneOf(*c).empty(),
               "a walkable plate never breaks");
    }
    { // a balcony held by the cliff: its supports stay, the rock under them too
        auto rock = emptyRock();
        addBox(rock, {-10, 0, -10, 20}, 2, 6);
        b::Surroundings around;
        around.rock = [](WorldPoint p) { return p.x < 0 && p.y > -10; };
        around.rockRevision = 1;
        const b::Platform ledge{u"ledge", {{-3, -2}, {20, -2}}};
        const auto balcony = b::generate({}, style, {}, {}, {}, std::span{&ledge, 1}, around);
        const auto c = contactOf(rock, balcony);
        size_t anchors = 0;
        for (const auto& p : c->pieces) {
            anchors += p.joint == Joint::Anchor;
            expect(p.joint != Joint::Anchor || p.zoneM == 0, "the rock at an anchor stays where it is");
        }
        std::printf("balcony: %zu supports, %zu pieces, %zu of anchors\n",
                    balcony.empty() ? 0 : balcony[0].supports.size(), c->pieces.size(), anchors);
        expect(anchors > 0, "a support that goes into the rock has a joint there");
        expect(balcony == b::generate({}, style, {}, {}, {}, std::span{&ledge, 1}, around),
               "and the building is the one it was");
    }
}

// ---- a whole level -----------------------------------------------------------------------------------
struct Level {
    std::shared_ptr<const prkos::LevelTerrain> terrain;
    std::vector<b::Building> built;
    std::vector<Path> walks;
    b::Style style;

    explicit Level(const prkos::LevelDocument& doc)
        : terrain(prkos::generateTerrain(*doc.terrain, prkos::TerrainDetail::Full, nullptr, doc.perspective,
                                         doc.contentBounds())),
          built(prkos::castBuildings(doc, terrain)), walks(prkos::BuiltGround(terrain->ground, built).walks),
          style(doc.buildingStyle) {}
    Input input(const TerrainContact* previous = nullptr) const {
        return {.scene = &terrain->scene,
                .frontZ = terrain->frontZ,
                .buildings = built,
                .walks = walks,
                .previous = previous};
    }
};

double distanceToWalks(const Level& level, WorldPoint p) {
    double best = 1e9;
    for (const auto& walk : level.walks) {
        for (size_t k = 1; k < walk.points.size(); ++k) {
            best = std::min(best, distanceToSegment(p, walk.points[k - 1], walk.points[k]));
        }
    }
    return best;
}

/// What must hold on any level.
void holds(const Level& level, const TerrainContact& c, const std::string& name) {
    const auto input = level.input();
    const Model m = modelOf(input, 0);
    size_t inWall = 0, inRock = 0, floating = 0, adrift = 0, inverted = 0, guarded = 0;
    const auto things = loose(c);
    const auto gone = goneOf(c);
    Cover pieces, sediment; // of broken rock in x and y, the top of the heaps in x and the depth
    for (size_t k = 0; k < things.size(); ++k) {
        const auto& t = things[k].corners;
        if (ofRock(things[k].kind)) {
            pieces.add({{{t[0].x, t[0].y}, {t[1].x, t[1].y}, {t[2].x, t[2].y}}}, int(k));
        } else if (things[k].kind == tc::Loose::Sediment) {
            sediment.add({{{t[0].x, t[0].depthM}, {t[1].x, t[1].depthM}, {t[2].x, t[2].depthM}}}, int(k));
        }
    }
    // The breaks of the whole level at once: every block must have found the same ones.
    Fractures fractures(m);
    for (size_t k = 0; k < m.pieces.size(); ++k) {
        if (m.pieces[k].breakM > 0) {
            fractures.add(m.pieces[k].face, std::uint32_t(k));
        }
    }
    // How far back the pieces of a break at the depth `front` are seen at a point.
    const auto brokenTo = [&](WorldPoint p, double front) {
        double nearest = 1e9;
        pieces.at(p.x, p.y, [&](int k, const auto& w) {
            const auto& t = things[size_t(k)].corners;
            const double z = w[0] * t[0].depthM + w[1] * t[1].depthM + w[2] * t[2].depthM;
            if (z > front - 1e-4) {
                nearest = std::min(nearest, z);
            }
        });
        return nearest;
    };
    const auto rockAt = [&](WorldPoint p, double z) {
        return std::ranges::any_of(m.faces, [&](const FlatFace& f) {
            return f.slot == 0 && f.fills(p, z - .005) && f.fills(p, z + .005) &&
                   z > f.frontM + fractures.behind(int(&f - m.faces.data()), p) + .005;
        });
    };
    // A point 5 mm inside a wall or the rock, whichever way it is left.
    const auto deepIn = [&](WorldPoint p, auto&& solid) {
        return solid(p) && solid({p.x - .005, p.y}) && solid({p.x + .005, p.y}) && solid({p.x, p.y - .005}) &&
               solid({p.x, p.y + .005});
    };
    for (const auto& t : things) {
        std::array<double, 3> e{}, f{};
        const auto& [p, q, r] = t.corners;
        e = {double(q.x) - p.x, double(q.y) - p.y, -(double(q.depthM) - p.depthM)};
        f = {double(r.x) - p.x, double(r.y) - p.y, -(double(r.depthM) - p.depthM)};
        const std::array<double, 3> n{e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2],
                                      e[0] * f[1] - e[1] * f[0]};
        double facing = 0;
        for (const auto& v : t.corners) {
            for (size_t k = 0; k < 3; ++k) {
                facing += n[k] * v.normal[k];
            }
            if (ofRock(t.kind)) {
                continue; // (it may run into a wall and over the edge of its face: both end it)
            }
            const WorldPoint at{v.x, v.y};
            const double z = v.depthM;
            inWall += deepIn(at, [&](WorldPoint x) { return m.built(x, z); });
            inRock += deepIn(at, [&](WorldPoint x) { return rockAt(x, z); });
            // Sediment lies on the ground, a stone on that or on the sediment.
            const double high = t.kind == tc::Loose::Sediment ? highestHeapM + .05 : .42;
            bool held = false;
            for (double down = 0; down <= high && !held; down += .0125) {
                held = m.built({at.x, at.y + down}, z) || rockAt({at.x, at.y + down}, z) ||
                       rockAt({at.x, at.y + down}, z + .03) || rockAt({at.x, at.y + down}, z - .03);
            }
            if (!held && t.kind == tc::Loose::Debris) {
                sediment.at(at.x, z, [&](int k, const auto& w) {
                    const auto& s = things[size_t(k)].corners;
                    const double top = w[0] * s[0].y + w[1] * s[1].y + w[2] * s[2].y;
                    held = held || top < at.y + high; // (higher than the point: the stone is sunk in it)
                });
            }
            floating += !held;
            guarded += distanceToWalks(level, at) < .05;
        }
        inverted += facing <= 0;
        if (t.kind == tc::Loose::Sediment) { // near where a shell and the rock touch, at any depth
            const WorldPoint middle{(double(p.x) + q.x + r.x) / 3, (double(p.y) + q.y + r.y) / 3};
            const double z = (double(p.depthM) + q.depthM + r.depthM) / 3;
            adrift += std::ranges::none_of(m.columns, [&](const ShellColumn& column) {
                const WorldPoint off = column.middle - middle;
                return std::ranges::any_of(column.covers, [&](const auto& cover) {
                    const double deep = std::max({cover.fromM - z, z - cover.toM, 0.});
                    return std::hypot(off.x, off.y, deep) < reachSedimentM + .2;
                });
            });
        }
    }
    expect(inWall == 0 && inRock == 0, name + ": nothing loose stands inside a wall or the rock (" +
                                           std::to_string(inWall) + ", " + std::to_string(inRock) + ")");
    expect(floating == 0, name + ": everything loose lies on something (" + std::to_string(floating) + ")");
    expect(adrift == 0, name + ": no sediment far from the rock (" + std::to_string(adrift) + ")");
    expect(inverted == 0, name + ": every triangle faces out (" + std::to_string(inverted) + ")");
    expect(guarded == 0, name + ": nothing lies on a walking line (" + std::to_string(guarded) + ")");
    // The rock never breaks at a walking line or far from a joint; where it has, something is seen behind,
    // neither in front of its face nor through the rock.
    size_t atWalk = 0, stray = 0, open = 0, others = 0;
    for (const auto& t : gone) {
        for (const auto& p : t.corners) {
            const WorldPoint at{p[0], p[1]};
            atWalk += !m.built(at, t.depthM) && distanceToWalks(level, at) < .099;
        }
        const WorldPoint middle{(double(t.corners[0][0]) + t.corners[1][0] + t.corners[2][0]) / 3,
                                (double(t.corners[0][1]) + t.corners[1][1] + t.corners[2][1]) / 3};
        stray += std::ranges::none_of(c.pieces, [&](const Piece& p) {
            return p.prism == t.prism && distanceToSegment(middle, p.a, p.b) < reachBreakM + .5;
        });
        const double back = brokenTo(middle, t.depthM);
        const auto face = std::ranges::find_if(
            m.faces, [&](const FlatFace& f) { return f.prism == t.prism && f.slot == t.slot; });
        open += face == m.faces.end() || face->walk || back > t.depthM + 1.05 || back > face->backM;
        bool same = false; // one of the pieces seen there is the one the whole level has there
        if (face != m.faces.end()) {
            const double there = t.depthM + fractures.behind(int(face - m.faces.begin()), middle);
            pieces.at(middle.x, middle.y, [&](int k, const auto& w) {
                const auto& c3 = things[size_t(k)].corners;
                const double z = w[0] * c3[0].depthM + w[1] * c3[1].depthM + w[2] * c3[2].depthM;
                same = same || (z > there - .005 && z < there + .06);
            });
        }
        others += !same;
    }
    expect(atWalk == 0, name + ": no break at a walking line (" + std::to_string(atWalk) + ")");
    expect(stray == 0, name + ": none far from a joint (" + std::to_string(stray) + ")");
    expect(open == 0, name + ": behind every break there is rock (" + std::to_string(open) + ")");
    expect(others == 0, name + ": the pieces are those of the whole level (" + std::to_string(others) + ")");
    expect(c.stats.unbrokenJoints == 0, name + ": no joint longer than 4 m is traced from end to end");
    expect(c.skipped.empty(), name + ": nothing was left out");
}

void level(const char* file) {
    const auto doc = prkos::LevelDocument::load(file);
    const Level here(doc);
    const auto built = here.built;
    const auto rings = here.terrain->ground.solids;
    const auto c = build(here.input());
    expect(c->layer && c->stats.fragments > 50 && c->stats.hollows > 50 && c->stats.heaps > 3 &&
               c->stats.stones > 10,
           "the example has broken rock, heaps and stones");
    double torn = 0, intact = 0, all = 0;
    for (const auto& p : c->pieces) {
        const double l = std::hypot(p.b.x - p.a.x, p.b.y - p.a.y);
        if (p.breakM > 0) {
            all += l;
            torn += p.zoneM > 1 ? l : 0;
            intact += p.force < .1 ? l : 0;
        }
    }
    std::printf("of %.1f m of joints that may break %.1f m are torn open, %.1f m all but untouched\n", all,
                torn, intact);
    expect(torn > .15 * all && intact > .10 * all, "torn stretches and whole ones take turns");
    holds(here, *c, "example");
    expect(built == here.built, "the buildings and their supports are the ones they were");

    // The whole again, from itself and on one thread.
    const auto again = build(here.input(c.get()));
    expect(again->stats.made == 0 && sameBlocks(*c, *again), "made again from itself: nothing to do");
    expect(sameBlocks(*c, *build(here.input(), {.threads = 1})), "one thread and many give the same bytes");

    // Another palette: the same numbers.
    for (const std::uint32_t palette : {1u, 2u, 3u, 0u}) {
        auto turned = here.terrain->scene;
        turned.visual.params.paletteId = palette;
        turned.colours[0] = palette ? std::optional(prkos::terrain::Rgb8{10, 200, 30}) : std::nullopt;
        auto input = here.input(c.get());
        input.scene = &turned;
        const auto painted = build(input);
        expect(painted->stats.made == 0 && sameBlocks(*c, *painted), "a palette moves nothing");
    }

    // Far from every joint there is nothing.
    size_t stray = 0;
    const auto& blocks = c->layer->blocks;
    for (const auto& block : blocks) {
        for (const auto& map : block->faces) {
            for (size_t k = 0; k < map.masks.size(); k += 7) {
                if (!map.masks[k].any()) {
                    continue;
                }
                const double x = (block->x * tc::blockTexels + int(k % tc::blockTexels) + .5) * tc::texelM,
                             y = (block->y * tc::blockTexels + int(k / tc::blockTexels) + .5) * tc::texelM;
                stray += std::ranges::none_of(
                    c->pieces, [&](const Piece& p) { return distanceToSegment({x, y}, p.a, p.b) < reachM; });
            }
        }
    }
    expect(stray == 0, "no trace 80 cm from every joint");

    // The shell: the mesh itself where there is nothing, the same surface where there is something.
    const auto mesh = b::extrude(here.built, doc.buildingStyle, doc.perspective);
    const auto plain = refineShell(mesh, TerrainContact{});
    bool same = plain.size() == mesh.vertices.size();
    for (size_t k = 0; same && k < plain.size(); ++k) {
        same = plain[k].x == mesh.vertices[k].x && plain[k].y == mesh.vertices[k].y &&
               plain[k].depth == mesh.vertices[k].depth && plain[k].minerals == 0 && plain[k].sediment == 0;
    }
    expect(same, "without traces the refined mesh is the mesh");
    const auto shell = refineShell(mesh, *c);
    double before = 0, after = 0, inside = 0;
    const auto area = [](const auto& p, const auto& q, const auto& r) {
        return std::abs((double(q.x) - p.x) * (double(r.y) - p.y) -
                        (double(r.x) - p.x) * (double(q.y) - p.y)) /
               2;
    };
    for (size_t k = 0; k < mesh.vertices.size(); k += 3) {
        before += area(mesh.vertices[k], mesh.vertices[k + 1], mesh.vertices[k + 2]);
    }
    for (size_t k = 0; k < shell.size(); k += 3) {
        after += area(shell[k], shell[k + 1], shell[k + 2]);
    }
    double settled = 0;
    for (const auto& v : shell) {
        const auto face = mesh.vertices[v.triangle].face;
        if (face == b::Face::Inner || face == b::Face::Rear) {
            inside = std::max(inside, double(v.sediment));
        }
        settled = std::max(settled, double(v.sediment));
    }
    expect(near(before, after, before * 1e-4), "cutting the triangles keeps the surface");
    expect(inside == 0 && settled > .3, "sediment on the shell, none inside it");
    expect(prkos::paint::buildingVertices(mesh) == prkos::paint::buildingVertices(mesh, plain),
           "and the same surface for the renderer");

    // The painter: without a layer, with an empty one and far from the contacts the same bytes.
    namespace paint = prkos::terrain::paint;
    const auto prepared = paint::prepare(here.terrain->scene, nullptr);
    paint::PaintContext context;
    const auto tile = [&](WorldPoint at, const tc::Layer* layer) {
        paint::TileRequest request;
        request.worldX = (at.x - here.terrain->extent.left) * units;
        request.worldY = (at.y - here.terrain->extent.top) * units;
        request.worldWidth = request.worldHeight = 128;
        request.pixelsPerUnit = 2;
        request.contact = layer;
        paint::Surface surface;
        paint::paintSurface(prepared, request, context, surface);
        return surface;
    };
    const auto alike = [](const paint::Surface& p, const paint::Surface& q) {
        return p.geometry == q.geometry && p.light == q.light && p.material == q.material;
    };
    tc::Layer nothing = *c->layer;
    nothing.blocks.clear();
    const WorldPoint joint = c->pieces[c->pieces.size() / 2].a;
    const auto bare = tile({joint.x - 2, joint.y - 3}, nullptr);
    expect(alike(bare, tile({joint.x - 2, joint.y - 3}, &nothing)),
           "an empty layer paints the rock as it was");
    expect(!alike(bare, tile({joint.x - 2, joint.y - 3}, c->layer.get())),
           "a joint shows in the tile over it");
    expect(alike(tile({80, 14}, nullptr), tile({80, 14}, c->layer.get())), "a tile far away does not change");

    // Moved 12 m to the side, over the edges of blocks, then gone: nothing stays behind.
    auto moved = doc;
    for (auto& room : moved.buildingRooms) {
        room.bounds.left += 12;
        room.bounds.right += 12;
    }
    for (auto& tunnel : moved.buildingTunnels) {
        for (auto& point : tunnel.points) {
            point.at.x += 12;
        }
    }
    moved.buildingOpenings.clear();
    Level there(moved);
    const auto after12 = build(there.input(c.get()));
    expect(sameBlocks(*after12, *build(there.input())), "moved: made from the old result as from nothing");
    there.built.clear();
    const auto gone = build(there.input(after12.get()));
    expect(gone->pieces.empty() && !gone->layer && gone->shell.empty(), "deleted: nothing is left");
    expect(rings == here.terrain->ground.solids, "the solid characters meet is the one it was");
}

void seeds(const char* file) {
    const auto doc = prkos::LevelDocument::load(file);
    double worst = 0;
    for (std::uint32_t seed = 0; seed < 20; ++seed) {
        auto one = doc;
        one.terrain->seed = seed;
        const Level here(one);
        const auto many = build(here.input()), single = build(here.input(), {.threads = 1});
        const std::string name = "seed " + std::to_string(seed);
        expect(!many->pieces.empty() && sameBlocks(*many, *single),
               name + ": the same on any number of threads");
        holds(here, *many, name);
        worst = std::max(worst, many->stats.longestTraceM);
        const auto& s = many->stats;
        std::printf("%s: %.1f m of joints, %zu fragments, %zu hollows, %zu heaps, %zu stones, longest trace "
                    "%.2f m, %.0f ms "
                    "(one thread %.0f)\n",
                    name.c_str(), s.jointM, s.fragments, s.hollows, s.heaps, s.stones, s.longestTraceM,
                    s.milliseconds, single->stats.milliseconds);
    }
    std::printf("longest trace without a gap %.2f m\n", worst);
}
} // namespace

int main(int argc, char** argv) {
    const std::string what = argc > 1 ? argv[1] : "";
    if (what == "rules") {
        rules();
    } else if (what == "places") {
        places();
    } else if (what == "level" && argc > 2) {
        level(argv[2]);
    } else if (what == "seeds" && argc > 2) {
        seeds(argv[2]);
    } else {
        std::puts("terrain_contact_tests rules | places | level <level.json> | seeds <level.json>");
        return 2;
    }
    if (failures) {
        std::printf("%d checks failed\n", failures);
    }
    return failures ? 1 : 0;
}
