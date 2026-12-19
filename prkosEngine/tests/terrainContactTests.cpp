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
#include "procgen/terrainContact/src/model.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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
void rules() {
    expect(upOf(-1) == 1 && upOf(0) == 0 && upOf(1) == 0, "only what looks up carries sediment");
    expect(upOf(-.45) == 0 && upOf(-.92) == 1, "nothing at 63 degrees and steeper");
    expect(band(0, .5) == 1 && band(.5, .5) == 0 && band(.8, .5) == 0, "a band ends at its width");
    expect(near(retreatLimit(Joint::Portal, .15), .03), "15 cm of rock at a portal: 3 cm at most");
    expect(retreatLimit(Joint::Portal, .12) == 0 && near(retreatLimit(Joint::Portal, 5), .20) &&
               near(retreatLimit(Joint::Side, 5), .15) && near(retreatLimit(Joint::Roof, 5), .10) &&
               near(retreatLimit(Joint::Foundation, 5), .05),
           "the most an edge breaks back, by the kind of joint");
    expect(retreatLimit(Joint::Anchor, 5) == 0 && retreatLimit(Joint::Platform, 5) == 0,
           "never at an anchor or a platform");
    expect(near(heapHeight(1, 1, .06), .09) && heapHeight(1, 1, 0) == 0 && heapHeight(.42, 1, .06) == 0,
           "the highest heap is 9 cm, and it runs out to nothing at its rim");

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
        expect(std::ranges::none_of(loose(*c), [](const auto& t) { return t.corners[0].y < -3.5; }),
               "and no heaps or stones");
    }
    { // a roof fed by the rock standing on it, over many places
        size_t heaps = 0, stones = 0;
        double most = 0, highest = 0;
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
                for (const auto& v : t.corners) {
                    if (inside(roof, {v.x, v.y})) {
                        double top = 1e9; // the roof under it
                        for (const auto& piece : c->pieces) {
                            if (piece.joint == Joint::Roof && std::abs(piece.a.x - v.x) < .03) {
                                top = std::min(top, piece.a.y);
                            }
                        }
                        highest = std::max(highest, top - v.y);
                    }
                }
            }
        }
        expect(most > .6 && heaps > 10 && stones > 0,
               "a roof the rock stands on has sediment, heaps, stones");
        expect(highest > .03 && highest < .20, "heaps of some centimetres, stones a little higher");
        std::printf("12 roofs of 24 m: %zu heaps, %zu stones, up to %.3f m high\n", heaps, stones, highest);
    }
    { // 15 cm of rock beside a wall: it breaks back 3 cm at most, less than shows as geometry or just so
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
                   std::ranges::all_of(c->pieces, [](const Piece& p) { return p.retreatM == 0; }),
               "a walkable plate never breaks back");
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
            expect(p.joint != Joint::Anchor || p.retreatM == 0, "the rock at an anchor stays where it is");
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
          built(prkos::castBuildings(doc, terrain)),
          walks(prkos::BuiltGround(terrain->ground, built, doc.authored.paths).walks),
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
    size_t inWall = 0, inRock = 0, floating = 0, inverted = 0, guarded = 0;
    const auto rockAt = [&](WorldPoint p, double z) {
        return std::ranges::any_of(m.faces, [&](const FlatFace& f) {
            return f.slot == 0 &&
                   z > f.frontM + .005 + (c.layer ? c.layer->pocketAt(f.prism, 0, p.x, p.y) : 0) &&
                   z < f.backM - .005 && f.region.contains(p);
        });
    };
    // A point 5 mm inside a wall or the rock, whichever way it is left.
    const auto deepIn = [&](WorldPoint p, auto&& solid) {
        return solid(p) && solid({p.x - .005, p.y}) && solid({p.x + .005, p.y}) && solid({p.x, p.y - .005}) &&
               solid({p.x, p.y + .005});
    };
    for (const auto& t : loose(c)) {
        std::array<double, 3> e{}, f{};
        const auto& [p, q, r] = t.corners;
        e = {double(q.x) - p.x, double(q.y) - p.y, -(double(q.depthM) - p.depthM)};
        f = {double(r.x) - p.x, double(r.y) - p.y, -(double(r.depthM) - p.depthM)};
        const std::array<double, 3> n{e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2],
                                      e[0] * f[1] - e[1] * f[0]};
        double facing = 0;
        for (const auto& v : t.corners) {
            const WorldPoint at{v.x, v.y};
            const double z = v.depthM;
            inWall += deepIn(at, [&](WorldPoint x) { return m.built(x, z); });
            inRock += deepIn(at, [&](WorldPoint x) { return rockAt(x, z); });
            bool held = false;
            for (double down = 0; down <= .25 && !held; down += .0125) {
                held = m.built({at.x, at.y + down}, z) || rockAt({at.x, at.y + down}, z) ||
                       rockAt({at.x, at.y + down}, z + .03);
            }
            floating += !held;
            guarded += distanceToWalks(level, at) < .05;
            for (size_t k = 0; k < 3; ++k) {
                facing += n[k] * v.normal[k];
            }
        }
        inverted += facing <= 0;
    }
    expect(inWall == 0 && inRock == 0, name + ": nothing loose stands inside a wall or the rock (" +
                                           std::to_string(inWall) + ", " + std::to_string(inRock) + ")");
    expect(floating == 0, name + ": everything loose lies on something (" + std::to_string(floating) + ")");
    expect(inverted == 0, name + ": every triangle faces out (" + std::to_string(inverted) + ")");
    expect(guarded == 0, name + ": nothing lies on a walking line (" + std::to_string(guarded) + ")");
    // The rock never breaks at a walking line, and its breaks stay within the reach of an edge.
    size_t broken = 0, far = 0;
    if (c.layer) {
        for (const auto& block : c.layer->blocks) {
            for (const auto& map : block->faces) {
                for (size_t k = 0; k < map.pocket.size(); ++k) {
                    if (map.pocket[k] <= 0) {
                        continue;
                    }
                    const WorldPoint at{
                        (block->x * tc::blockTexels + int(k % tc::blockTexels) + .5) * tc::texelM,
                        (block->y * tc::blockTexels + int(k / tc::blockTexels) + .5) * tc::texelM};
                    broken += distanceToWalks(level, at) < .10;
                    far += map.pocket[k] > .25f;
                }
            }
        }
    }
    expect(broken == 0 && far == 0, name + ": no break at a walking line, none deeper than 25 cm");
    expect(c.stats.unbrokenJoints == 0, name + ": no joint longer than 4 m is traced from end to end");
    expect(c.skipped.empty(), name + ": nothing was left out");
}

void level(const char* file) {
    const auto doc = prkos::LevelDocument::load(file);
    const Level here(doc);
    const auto built = here.built;
    const auto rings = here.terrain->ground.solids;
    const auto c = build(here.input());
    expect(c->layer && c->stats.breaks > 0 && c->stats.heaps > 0, "the example has breaks and heaps");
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
    const auto sun = prkos::paint::sunlight(doc.perspective);
    expect(
        prkos::paint::buildingVertices(mesh, sun) ==
            prkos::paint::buildingVertices(mesh, sun, plain, prkos::terrain::paint::ochre::resolvePalette(0)),
        "and the same colours");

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
        std::printf("%s: %.1f m of joints, %zu breaks, %zu heaps, %zu stones, longest trace %.2f m, %.0f ms "
                    "(one thread %.0f)\n",
                    name.c_str(), s.jointM, s.breaks, s.heaps, s.stones, s.longestTraceM, s.milliseconds,
                    single->stats.milliseconds);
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
