// Checks the foundation of the OchreV1 look (visual.hpp, palette.hpp): the noise and its hash, the frame
// that ties it to the level's world, the rule that turns the look on, the palette tables, and what a
// terrain built with the look carries in its description (JSON, merge) without anything else changing.
//
//     terrain_visual_tests
//
// The expected numbers of the noise come from an independent implementation of the same definition (a
// few lines of Python integer and floating point arithmetic), not from this code.
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/merge.hpp"
#include "prkos/procgen/terrain/palette.hpp"
#include "prkos/procgen/terrain/visual.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

using namespace prkos::terrain;

namespace {
int failures = 0;
void check(bool condition, const std::string& what) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
std::string hex(std::uint32_t v) {
    char text[16];
    std::snprintf(text, sizeof text, "0x%x", v);
    return text;
}

// ---------------------------------------------------------------------------------------------- noise
void hashAndNoise() {
    constexpr std::array<std::uint32_t, 5> in{0u, 1u, 2u, 0xdeadbeefu, 0xffffffffu};
    constexpr std::array<std::uint32_t, 5> want{0x0u, 0x688990c0u, 0xd1132181u, 0xe628c683u, 0x6768824au};
    for (std::size_t i = 0; i < in.size(); i++) {
        check(visual::mix32(in[i]) == want[i], "mix32(" + hex(in[i]) + ") is " + hex(visual::mix32(in[i])));
    }
    check(visual::noiseSeed(37) == 0x6b56480du, "noiseSeed(37) is " + hex(visual::noiseSeed(37)));
    check(visual::noiseSeed(0) == 0xd1132181u, "noiseSeed(0) is " + hex(visual::noiseSeed(0)));

    const std::uint32_t seed = visual::noiseSeed(37);
    struct Cell {
        std::int32_t x, y;
        std::uint32_t k;
        double want;
    };
    const std::array<Cell, 6> cells{{{0, 0, 0, 0.8780538439750671},
                                     {1, 2, 21, 0.6224135756492615},
                                     {-1, -1, 22, 0.5493968725204468},
                                     {-7, 13, 23, 0.13567346334457397},
                                     {123456, -654321, 24, 0.0449824333190918},
                                     {INT32_MIN, INT32_MAX, 65, 0.1214299201965332}}};
    for (const Cell& c : cells) {
        const double got = visual::U(seed, c.x, c.y, c.k);
        check(got == c.want, "U(" + std::to_string(c.x) + "," + std::to_string(c.y) + "," +
                                 std::to_string(c.k) + ") is " + std::to_string(got));
        check(got == visual::random01(seed, c.x, c.y, c.k), "random01 is U at the lattice indices");
        check(got >= 0 && got < 1, "U lies in [0, 1)");
    }

    struct Smooth {
        double x, y;
        std::uint32_t k;
        double want;
    };
    const std::array<Smooth, 5> smooth{{{0.0, 0.0, 11, 0.42682933807373047},
                                        {0.5, 0.5, 11, 0.31128543615341187},
                                        {-0.25, 3.75, 12, 0.309540139103774},
                                        {-123.456, 78.9, 13, 0.5746234181739981},
                                        {1000000.3, -1000000.7, 41, 0.41666775493466385}}};
    for (const Smooth& s : smooth) {
        const double got = visual::N(seed, s.x, s.y, s.k);
        check(got == s.want, "N(" + std::to_string(s.x) + "," + std::to_string(s.y) + "," +
                                 std::to_string(s.k) + ") is " + std::to_string(got));
    }

    // the noise is the lattice value on the lattice, continuous across a cell and across zero, and a
    // channel and a seed give different fields
    check(visual::N(seed, 3, -4, 11) == visual::U(seed, 3, -4, 11), "N on a lattice point is U");
    double largest = 0, smallest = 1, mean = 0;
    int count = 0;
    for (double x = -20; x < 20; x += 0.37) {
        for (double y = -20; y < 20; y += 0.41) {
            const double v = visual::N(seed, x, y, 11);
            largest = std::fmax(largest, v);
            smallest = std::fmin(smallest, v);
            mean += v;
            count++;
            check(v >= 0 && v < 1, "N lies in [0, 1)");
            check(std::fabs(v - visual::N(seed, x + 1e-9, y - 1e-9, 11)) < 1e-6, "N is continuous");
        }
    }
    mean /= count;
    check(largest > 0.8 && smallest < 0.2 && std::fabs(mean - 0.5) < 0.05, "N covers the unit interval");
    check(std::fabs(visual::N(seed, -1e-12, 5.5, 11) - visual::N(seed, 1e-12, 5.5, 11)) < 1e-9,
          "N has no seam at zero");
    check(visual::N(seed, 2.3, 1.7, 11) != visual::N(seed, 2.3, 1.7, 12), "channels are different fields");
    check(visual::N(seed, 2.3, 1.7, 11) != visual::N(visual::noiseSeed(38), 2.3, 1.7, 11),
          "seeds are different fields");
    check(visual::latticeIndex(-0.5) == -1 && visual::latticeIndex(2.999) == 2 &&
              visual::latticeIndex(1e12) == 0 && visual::latticeIndex(-1e12) == 0,
          "latticeIndex floors and keeps a far coordinate from overflowing");

    // channels of further rings are far from every channel in use
    check(visual::visualChannels.ring(visual::VisualChannels::throughDraw, 0) == 22 &&
              visual::visualChannels.ring(visual::VisualChannels::depthDraw, 2) == 24 + 128,
          "ring channels add 64 per ring");
}

void detailSeeds() {
    const std::uint32_t seed = visual::noiseSeed(37);
    const std::uint64_t id = 0x0123456789abcdefull;
    check(visual::detailSeed(seed, id, 3, 5) == 0xe171291fu,
          "detailSeed is " + hex(visual::detailSeed(seed, id, 3, 5)));
    const std::uint32_t base = visual::detailSeed(seed, id, 3, 5);
    check(visual::detailSeed(seed, id, 3, 5) == base, "detailSeed is a function");
    check(visual::detailSeed(seed, id ^ 1u, 3, 5) != base, "the low half of the identity counts");
    check(visual::detailSeed(seed, id ^ (1ull << 32), 3, 5) != base, "the high half of the identity counts");
    check(visual::detailSeed(seed, id, 4, 5) != base, "the segment counts");
    check(visual::detailSeed(seed, id, 3, 6) != base, "the plate counts");
    check(visual::detailSeed(visual::noiseSeed(38), id, 3, 5) != base, "the level's seed counts");
    check(visual::detailSeed(seed, id, 5, 3) != base, "segment and plate are not interchangeable");
}

// ------------------------------------------------------------------------------------------------ frame
void worldFrame() {
    // pieces whose boxes lie on whole metres, as terrainBlockM makes them
    const visual::WorldFrame a{120, 36}, b{168, 36}, c{168, 60};
    check(a.xM(0) == 120 && a.yM(0) == 36, "the origin of a piece is its box");
    check(a.xM(24) == 121 && a.yM(48) == 38, "24 units are one metre, y downwards");
    check(a.xUnits(121) == 24 && a.yUnits(38) == 48, "units from metres");
    // one point of the rock seen from two pieces gives the same metres, to within the rounding of a double
    double worst = 0;
    for (double u = -50; u < 4000; u += 37.3171) {
        const double metres = b.xM(u);       // the point in b's units ...
        const double inA = a.xUnits(metres); // ... in a's units
        worst = std::fmax(worst, std::fabs(a.xM(inA) - metres));
        const double down = c.yM(u), inB = b.yUnits(down);
        worst = std::fmax(worst, std::fabs(b.yM(inB) - down));
    }
    check(worst < 1e-12, "the frames of two pieces agree on a point: " + std::to_string(worst));
    // on whole metres the transform is exact
    const double xMetres = a.xM(24 * 7), yMetres = a.yM(24 * 9);
    check(b.xM(b.xUnits(xMetres)) == xMetres && c.yM(c.yUnits(yMetres)) == yMetres,
          "whole metres survive a change of piece");
}

// ------------------------------------------------------------------------------------------ activation
layout::Layout layoutOf(double ribGaps, double ribStyle, std::uint32_t seed = 37) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    p.ribGaps = ribGaps;
    p.ribStyle = ribStyle;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    return layout::generate(curves, p);
}

void activation() {
    layout::Params p;
    const VisualParamsV2 v2;
    check(v2.visualVersion == ochreVisualVersion, "the default look of the parameters is OchreV1");
    check(legacyVisual().visualVersion == legacyVisualVersion, "legacyVisual is version 1");
    check(visualV2Active(p, v2), "the defaults of the layout (Voronoi ribs with gaps) turn OchreV1 on");
    check(!visualV2Active(p, legacyVisual()), "version 1 is always Legacy");
    p.ribGaps = 0.4;
    check(!visualV2Active(p, v2), "ribGaps 0.4 is no gaps");
    p.ribGaps = 0.5;
    check(visualV2Active(p, v2), "ribGaps 0.5 is gaps");
    p.ribGaps = 1;
    for (const double style : {0.0, 1.0, 1.4}) {
        p.ribStyle = style;
        check(!visualV2Active(p, v2), "ribStyle " + std::to_string(style) + " is not Voronoi");
    }
    for (const double style : {1.5, 2.0, 2.4, 7.0}) {
        p.ribStyle = style;
        check(visualV2Active(p, v2), "ribStyle " + std::to_string(style) + " reads as Voronoi");
    }
    p.ribStyle = -3;
    check(!visualV2Active(p, v2), "a negative ribStyle reads as the first style");
}

// ------------------------------------------------------------------------------------------ parameters
void parameters() {
    VisualParamsV2 p;
    p.paletteId = 2;
    p.macro = 0.9;
    p.layer = 0.1;
    p.roughness = 0.3;
    p.highlights = 0.8;
    p.peel = 0.7;
    p.micro = 0.6;
    p.compactness = 0.4;
    p.variation = 0.5;
    p.zoneM = 12;
    p.holeDensity = 0.9;
    p.throughRatio = 0.35;
    p.angleDeg = 20;
    p.warpM = 0.5;
    const VisualParamsV2 built = p.forBuild();
    VisualParamsV2 expected;
    expected.compactness = 0.4;
    expected.variation = 0.5;
    expected.zoneM = 12;
    expected.holeDensity = 0.9;
    expected.throughRatio = 0.35;
    expected.angleDeg = 20;
    expected.warpM = 0.5;
    check(built == expected, "forBuild keeps what is built and resets what only colours");
    check(built.forBuild() == built, "forBuild is idempotent");
    VisualParamsV2 recoloured = p;
    recoloured.paletteId = 0;
    recoloured.peel = 0;
    recoloured.macro = 0;
    check(recoloured.forBuild() == p.forBuild(), "colours do not change what is built");
    VisualParamsV2 denser = p;
    denser.holeDensity += 0.1;
    check(!(denser.forBuild() == p.forBuild()), "the density changes what is built");
}

// -------------------------------------------------------------------------------------------- palettes
void palettes() {
    check(PALETTES.size() == 4, "four presets");
    const std::array<std::string_view, 4> names{"ochre", "slate", "terracotta", "olive"};
    // the table of the specification: body, light, shadow, walk plate, oxide, old paint, exposed
    const std::array<std::array<const char*, 7>, 4> table{{
        {"AD703B", "DA9951", "573628", "F2C787", "728571", "AE5032", "E9AA64"},
        {"567488", "91ABB8", "263F4B", "F4E7C8", "BC943F", "D9AA4B", "A5BECA"},
        {"BC6550", "EB9875", "673540", "FFD4A0", "A29A79", "993E39", "EBA37F"},
        {"79804B", "ADB075", "39452C", "F0DB99", "43705A", "CE874A", "C3B478"},
    }};
    for (std::size_t i = 0; i < PALETTES.size(); i++) {
        check(PALETTES[i].name == names[i],
              "preset " + std::to_string(i) + " is named " + std::string(names[i]));
        check(paletteIndex(names[i]) == std::optional<std::uint32_t>(static_cast<std::uint32_t>(i)),
              "paletteIndex finds " + std::string(names[i]));
        for (std::size_t role = 0; role < paletteRoleCount; role++) {
            char text[8];
            const Rgb8 c = PALETTES[i].roles[role];
            std::snprintf(text, sizeof text, "%02X%02X%02X", c.r, c.g, c.b);
            check(std::string(text) == table[i][role],
                  std::string(names[i]) + " role " + std::to_string(role) + " is " + text);
        }
    }
    check(!paletteIndex("chrome") && !paletteIndex(""), "an unknown preset is not found");
    const std::array<std::string_view, 7> roles{"body",  "light",    "shadow", "walkPlate",
                                                "oxide", "oldPaint", "exposed"};
    for (std::size_t i = 0; i < paletteRoleCount; i++) {
        check(roleName(static_cast<PaletteRole>(i)) == roles[i], "role name " + std::string(roles[i]));
        check(roleByName(roles[i]) == std::optional<PaletteRole>(static_cast<PaletteRole>(i)),
              "role by name " + std::string(roles[i]));
    }
    check(!roleByName("Body") && !roleByName("walk"), "role names are exact");
}

// ------------------------------------------------------------------------------------ built description
std::string withoutVisual(const Description& d) {
    Description copy = d;
    copy.visual = VisualInfo{};
    return toJson(copy);
}

void description() {
    const layout::Layout L = layoutOf(1, 2);
    const Description legacy = build(L);
    check(legacy.visual == VisualInfo{} && legacy.visual.version == legacyVisualVersion,
          "the default build is Legacy");
    check(toJson(legacy).find("\"visual\"") == std::string::npos, "a Legacy terrain writes no visual block");

    BuildOptions options;
    options.visual = VisualParamsV2{};
    options.visual.compactness = 0.5;
    options.visual.holeDensity = 0.8;
    options.visual.paletteId = 3; // painting only: must not be recorded as built
    options.worldOriginM = {240, 96};
    options.surfaceIds = {0xaaaa000000000001ull, 0xbbbb000000000002ull, 0xcccc000000000003ull};
    const Description v2 = build(L, options);
    check(v2.visual.version == ochreVisualVersion, "OchreV1 is recorded");
    check(v2.visual.params == options.visual.forBuild() && v2.visual.params.paletteId == 0,
          "only what is built is recorded");
    check(v2.visual.originM == (std::array<double, 2>{240, 96}), "the origin is recorded");
    check(v2.visual.surfaceIds == options.surfaceIds, "the identities follow the curves");
    check(v2.source.curves.size() == 3, "three curves survive");
    check(toJson(v2).find("\"visual\":{\"version\":2,") != std::string::npos, "an OchreV1 terrain writes it");

    // what is not the look is what it was: the foundation changes no geometry, no collision, no walk line
    check(withoutVisual(v2) == withoutVisual(legacy),
          "the foundation alone changes nothing but the visual block");
    check(toJson(v2) == toJson(fromJson(toJson(v2))), "the JSON round trip of an OchreV1 terrain");
    const Description back = fromJson(toJson(v2));
    check(back.visual == v2.visual, "the visual block reads back");

    // the look is not applied where the terrain is not Voronoi with gaps
    for (const auto& [gaps, style] : std::vector<std::pair<double, double>>{{0, 2}, {1, 1}, {1, 0}}) {
        const Description other = build(layoutOf(gaps, style), options);
        check(other.visual == VisualInfo{},
              "ribGaps " + std::to_string(gaps) + ", ribStyle " + std::to_string(style) + " stays Legacy");
    }

    // a curve too short to survive leaves its identity unused: the identities of the others stay theirs
    {
        layout::Params p;
        p.seed = 37;
        p.width = 2400;
        p.height = 1440;
        p.ground = 1320;
        const std::vector<layout::Curve> curves{
            {{96, 720}, {480, 720}}, {{1000, 500}, {1001, 500}}, {{720, 840}, {2184, 840}}};
        const layout::Layout dropped = layout::generate(curves, p);
        BuildOptions o;
        o.visual = VisualParamsV2{};
        o.surfaceIds = {11, 22, 33};
        const Description d = build(dropped, o);
        check(d.source.curves.size() == d.visual.surfaceIds.size(), "one identity per kept curve");
        if (d.source.curves.size() == 2) {
            check(d.visual.surfaceIds == (std::vector<std::uint64_t>{11, 33}),
                  "the dropped curve's identity is skipped, not its neighbour's");
        }
    }

    // an opening carries its candidate and class through the JSON
    Description withCavity = v2;
    Hole hole;
    hole.kind = HoleKind::Hole;
    hole.through = false;
    hole.depth = 19.5;
    hole.ring = {0, 0, 0, 10, 10, 10};
    hole.cavity = Cavity{CavityKind::Shallow, -12, 345, 2};
    withCavity.parts.body.holes.push_back(hole);
    hole.through = true;
    hole.depth = std::nullopt;
    hole.cavity = Cavity{CavityKind::Through, 7, -8, 0};
    withCavity.parts.body.holes.push_back(hole);
    hole.cavity = std::nullopt;
    withCavity.parts.body.holes.push_back(hole);
    const Description round = fromJson(toJson(withCavity));
    const std::size_t n = round.parts.body.holes.size();
    check(n >= 3, "the openings are read back");
    if (n >= 3) {
        check(round.parts.body.holes[n - 3].cavity == Cavity{CavityKind::Shallow, -12, 345, 2},
              "a blind cavity keeps its candidate and class");
        check(round.parts.body.holes[n - 2].cavity == Cavity{CavityKind::Through, 7, -8, 0},
              "a see-through opening keeps its candidate and class");
        check(!round.parts.body.holes[n - 1].cavity, "an opening of the Legacy kind has none");
    }
    check(toJson(round) == toJson(withCavity), "the JSON round trip with cavities");
    check(name(CavityKind::Through) == "through" && name(CavityKind::Recess) == "recess" &&
              name(CavityKind::Shallow) == "shallow" && name(CavityKind::Deep) == "deep",
          "the class names of the file format");
}

// ----------------------------------------------------------------------------------------------- merge
void merging() {
    // two pieces of one level, 100 m wide each: the first with its box at (96, 24) m, the second beside it
    BuildOptions first;
    first.visual = VisualParamsV2{};
    first.worldOriginM = {96, 24};
    first.surfaceIds = {1, 2, 3};
    BuildOptions second = first;
    second.worldOriginM = {196, 24};
    second.surfaceIds = {4, 5, 6};
    const Description a = build(layoutOf(1, 2, 37), first);
    const Description b = build(layoutOf(1, 2, 37), second);
    // the level's extent starts a little to the upper left of both
    const double extentLeft = 90, extentTop = 20;
    const std::array<Placed, 2> pieces{{{&a, (96 - extentLeft) * 24, (24 - extentTop) * 24},
                                        {&b, (196 - extentLeft) * 24, (24 - extentTop) * 24}}};
    const World world{pieces[1].x + 2400, pieces[1].y + 1440, pieces[1].y + 1320};
    const Description merged = merge(pieces, world);
    check(merged.visual.version == ochreVisualVersion && merged.visual.params == a.visual.params,
          "the merged terrain has the pieces' look");
    check(merged.visual.originM == (std::array<double, 2>{extentLeft, extentTop}),
          "the merged world starts at the level's extent");
    std::vector<std::uint64_t> ids = a.visual.surfaceIds;
    ids.insert(ids.end(), b.visual.surfaceIds.begin(), b.visual.surfaceIds.end());
    check(merged.visual.surfaceIds == ids, "the identities of the curves follow the curves");
    check(merged.source.curves.size() == ids.size(), "and are as many as they are");

    // a piece placed in the merged world samples the same noise at the same rock
    const visual::WorldFrame frameB{b.visual.originM[0], b.visual.originM[1]};
    const visual::WorldFrame frameMerged{merged.visual.originM[0], merged.visual.originM[1]};
    double worst = 0;
    for (double u = 0; u < 2400; u += 61.7) {
        worst = std::fmax(worst, std::fabs(frameB.xM(u) - frameMerged.xM(u + pieces[1].x)));
        worst = std::fmax(worst, std::fabs(frameB.yM(u / 2) - frameMerged.yM(u / 2 + pieces[1].y)));
    }
    check(worst < 1e-12,
          "the merged world and the piece place a point at the same metres: " + std::to_string(worst));

    // two Legacy terrains stay Legacy
    const Description la = build(layoutOf(1, 2, 37)), lb = build(layoutOf(1, 2, 38));
    const std::array<Placed, 2> legacyPieces{{{&la, 0, 0}, {&lb, 2400, 0}}};
    check(merge(legacyPieces, World{4800, 1440, 1320}).visual == VisualInfo{},
          "two Legacy terrains merge into a Legacy one");
}
} // namespace

int main() {
    hashAndNoise();
    detailSeeds();
    worldFrame();
    activation();
    parameters();
    palettes();
    description();
    merging();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain visual foundation: ok");
    return 0;
}
