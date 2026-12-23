// The same surface as a whole, on two tile workers, through a level round trip and a material edit.
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/finishControls.hpp"
#include "prkos/render/detail.hpp"
#include "procgen/terrainPaint/src/painterContact.hpp"
#include "procgen/terrainPaint/src/surfaceGeometry.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <future>
#include <map>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::terrain;
namespace tp = prkos::terrain::paint;
using Json = nlohmann::json;
int failures = 0;
void check(bool pass, const std::string& reason) {
    if (!pass) {
        std::fprintf(stderr, "FAIL %s\n", reason.c_str());
        failures++;
    }
}
void refuses(auto run, const char* why) {
    try {
        run();
        check(false, why);
    } catch (const std::invalid_argument&) {
    }
}
prkos::TerrainBrief reference() {
    prkos::TerrainBrief b;
    b.seed = 11;
    b.groundY = 10;
    b.curves = {{u"walk", {{-6, 1}, {5, 0}, {14, 1}}}};
    b.setParameter("legs", 0);
    b.look = prkos::TerrainLook::ochre();
    b.finish.enabled = true;
    b.finish.spalling.density = .9;
    b.finish.cracks.keep = .45;
    return b;
}
void document() {
    auto doc = prkos::LevelDocument::parse(R"({"version":3,"units":"m"})");
    doc.terrain = reference();
    auto& f = doc.terrain->finish;
    f.quality = FinishQuality::High;
    f.seed = UINT32_MAX;
    f.rockStrength = .73;
    f.strata.dipDeg = -7;
    f.edge.bevelM = .84;
    f.spalling.seed = 16481;
    f.inclusions.seed = 334;
    f.edge.enabled = false;
    const auto text = doc.serialize();
    auto loaded = prkos::LevelDocument::parse(text);
    check(loaded.terrain == doc.terrain && loaded.serialize() == text, "all settings round trip");
    loaded.terrain->finish.rockStrength.reset();
    check(prkos::LevelDocument::parse(loaded.serialize()).terrain == loaded.terrain,
          "return to inherited strength");
    auto raw = Json::parse(text);
    auto& part = raw["terrain"]["terrainDetail"];
    part = {{"version", 22}, {"future", {2, 3, 7}}};
    auto future = prkos::LevelDocument::parse(raw.dump());
    future.terrain->groundY += 2;
    check(future.terrain->unsupportedFinish && !future.terrain->finish.active() &&
              Json::parse(future.serialize()).at("terrain").at("terrainDetail") == part,
          "future versions survive editing the ground");
    f.runoff.stepM = 0;
    refuses([&] { f.validate(); }, "zero drainage step");
    f = Finish{};
    f.strata.thicknessM = {.8, .4};
    refuses([&] { f.validate(); }, "inverted thickness");
    f = Finish{};
    f.strength = NAN;
    refuses([&] { f.validate(); }, "non-finite strength");
}
void cycles() {
    using namespace prkos::paint;
    constexpr double threshold = 1 / .7;
    for (int level = -2; level < 3; level++) {
        const double s = threshold * tilePixelsPerUnit(level);
        for (double multiplier : {.99, 1., 1.01}) {
            check(heldTerrainTileLevel(s * multiplier, Detail::Full, level) == level &&
                      heldTerrainTileLevel(s * multiplier, Detail::Full, level + 1) == level + 1,
                  "both levels stay in the hysteresis band");
        }
        check(heldTerrainTileLevel(s * 1.1, Detail::Full, level) == level + 1 &&
                  heldTerrainTileLevel(s * .9, Detail::Full, level + 1) == level,
              "both levels leave the band");
    }
}
void compareTiles(const tp::PreparedScene& p, tp::TileRequest r, const tp::Image& whole) {
    r.worldWidth /= 2;
    auto right = r;
    right.worldX += r.worldWidth;
    auto worker = std::async(std::launch::async, [&] { return tp::paintTile(p, right); });
    const auto a = tp::paintTile(p, r), b = worker.get();
    size_t errors = 0;
    for (int y = 0; y < whole.height; y++) {
        for (int x = 0; x < whole.width; x++) {
            const auto& half = x < a.width ? a : b;
            if (!std::equal(whole.rgba.begin() + 4 * (y * whole.width + x),
                            whole.rgba.begin() + 4 * (y * whole.width + x + 1),
                            half.rgba.begin() + 4 * (y * half.width + x % half.width))) {
                errors++;
            }
        }
    }
    check(!errors, "whole and split renders differ at " + std::to_string(errors) + " pixels");
}
void drainage() {
    // A solid front with a full-width opening. No source from above may flow across the opening.
    scene::Scene scene{};
    scene.world.width = 24 * 32;
    scene.world.height = 24 * 18;
    scene::Prism body{};
    body.kind = scene::KIND.BODY;
    body.front = {{0, 0, 768, 0, 768, 336, 0, 336}, {0, 384, 768, 384, 768, 432, 0, 432}};
    scene.prisms.push_back(body);
    tp::PreparedScene::Data d{};
    d.finish.enabled = true;
    d.finish.runoff.sourceSpacingM = .6;
    d.finish.runoff.stepM = .1;
    d.finish.runoff.decayLengthM = 8;
    d.finish.runoff.hardness = 2;
    d.finish.inclusions.coverage = .35;
    tp::prepareFinish(d, scene, nullptr, {});
    tp::planRunoff(d, scene, nullptr, {});
    std::map<std::pair<int, int>, std::pair<double, int>> arriving;
    const auto cell = [](double x, double y) {
        return std::pair{int(std::floor(x * 10)), int(std::floor(y * 10))};
    };
    bool merged = false, ended = false;
    for (const auto& l : d.drainage->segments) {
        const auto [sum, count] = arriving[cell(l.x, l.y)];
        if (count > 0) {
            check(std::abs(sum - l.flux) < 1e-5, "conserved flow after decay");
        }
        merged |= count >= 2;
        check(l.y + l.dy < 14 || l.y >= 16, "a channel crossed air");
        ended |= l.end && l.y > 13 && l.y < 14;
        auto& next = arriving[cell(l.x + l.dx, l.y + l.dy)];
        next.first += l.flux * std::exp(-std::hypot(l.dx, l.dy) / 8.);
        next.second++;
    }
    check(merged && ended, "a confluence and an outlet at the opening");
    tp::PreparedScene::Data edited{};
    edited.finish = d.finish;
    edited.peelsKey = 1;
    tp::prepareFinish(edited, scene, &d, {});
    tp::planRunoff(edited, scene, &d, {});
    check(edited.plan == d.plan && edited.drainage != d.drainage &&
              edited.finishStats.bytes == d.finishStats.bytes,
          "replacing drainage counts only live bytes");
}
void limits() {
    // The tiny ledge, sharp change of slope and narrow neck are cut from the same material.
    scene::Scene scene{};
    scene.finishFrame = {-100000, 120000};
    scene::Prism cap{};
    cap.surfaceId = 354;
    cap.kind = scene::KIND.CAP;
    cap.depth = 24;
    cap.front = {{0, 0, .4, 0, .4, 2, 0, 2}};
    scene.prisms.push_back(cap);
    cap.front = {{0, 12, 24, 0, 36, 13, 48, 1, 72, 2, 72, 24, 48, 24, 36, 13.2, 24, 24, 0, 24}};
    scene.prisms.push_back(cap);
    cap.front.push_back({48, 6, 56, 6, 56, 8, 48, 8});
    scene.prisms.push_back(cap);
    tp::PreparedScene::Data d{};
    d.finish.enabled = true;
    tp::prepareFinish(d, scene, nullptr, {});
    const auto& plates = d.plan->plates;
    check(plates[0].rim.empty() && plates[2].rim.empty() && !plates[1].rim.empty(),
          "lock ambiguous and short outlines");
    tp::FaceInfo face{};
    face.kind = cap.kind;
    face.owner = 1;
    face.thicknessM = .05;
    for (int i = 0; i < 720; i++) {
        const double x = i * .1;
        const double y = plates[1].at(x / 24).top * 24;
        const auto v = tp::finishAt(d, face, x, y, 0, .01, 0, .01, 1, 1);
        check(std::isfinite(v.retreat + v.tone + v.dx + v.dy) && v.retreat >= 0 && v.retreat <= .010001,
              "finite thin face");
        if (i == 360) {
            check(v.retreat == 0, "thin neck protected");
        }
        face.wall = true;
        const auto top = tp::finishAt(d, face, x, y, 1, .01, 1, .01, 1, 1);
        check(top.retreat == 0, "walk height protected");
        face.wall = false;
    }
    face.kind = scene::KIND.RECESS;
    const auto back = tp::finishAt(d, face, 50, 8, 0, .4, 0, .01, 1, 1);
    check(back.tone == 0 && back.retreat == 0 && back.mix == 0, "gallery is untouched");
}
// Inspect the depth buffer directly. A pigment, normal or a shadow alone cannot satisfy this test.
void bedCuts() {
    auto f = reference().finish;
    f.inclusions.enabled = false;
    f.spalling.enabled = false;
    check(tp::cutInBed(f, -4, 3.1, 0).depth == 0, "inactive cuts are empty");
    f.spalling.enabled = true;
    bool spall = false, moved = false, bounded = true;
    for (int i = -150; i < 150; ++i) {
        const double x = i / 37.;
        const auto cut = tp::cutInBed(f, -4, x, .13);
        const auto again = tp::cutInBed(f, -4, x, .13);
        auto other = f;
        ++other.spalling.seed;
        spall |= cut.fresh > 0 && cut.depth > 0;
        moved |= tp::cutInBed(other, -4, x, .13).depth != cut.depth;
        bounded &= cut.depth == again.depth && cut.depth >= 0 && cut.depth <= f.spalling.depthM[1];
        const double h = f.strata.thicknessM[0];
        bounded &= std::abs(tp::bedBreak(f, x, -4) - tp::bedBreak(f, x, -5)) < h;
        bounded &= tp::bedJoint(f, x, .3, .3, .1).depth == 0;
    }
    check(bounded && spall && moved, "bounded repeatable bed cuts and an independent spall seed");
}
void geometry() {
    scene::Scene scene{};
    scene.proj.py = .17633;
    scene::Prism cap{};
    cap.id = 6;
    cap.kind = scene::KIND.CAP;
    cap.depth = 48;
    cap.front = {{0, 0, 144, 0, 144, 18, 0, 18}};
    cap.back = cap.front;
    cap.walls.push_back({cap.front.front(), 0, cap.depth});
    scene.prisms.push_back(cap);
    tp::PreparedScene::Data d{};
    d.proj = scene.proj;
    d.finish.enabled = true;
    d.finish.cracks.keep = .55;
    d.finish.edge.intact = .12;
    tp::prepareFinish(d, scene, nullptr, {});
    scene::Prism chipped;
    check(tp::cutPlate(d, 0, cap, chipped) && chipped.front[0].size() > 8 && chipped.front == chipped.back &&
              chipped.walls.front().ring == chipped.front.front(),
          "one rim connects front, wall and back");
    check(chipped.front[0][1] == 0 && chipped.front[0][3] == 0 && cap.front[0].size() == 8 &&
              *std::min_element(chipped.front[0].begin() + 5, chipped.front[0].end()) >= 0,
          "an unchanged walk and an intact source");
    size_t runs = 0, straight = 0, longest = 0;
    for (size_t i = 5; i < chipped.front[0].size(); i += 2) {
        const double lower = chipped.front[0][i];
        if (lower == 18) {
            longest = std::max(longest, ++straight);
        } else {
            if (straight > 0)
                ++runs;
            straight = 0;
        }
    }
    check(longest >= 10 && runs > 0 && runs < 10, "long straight spans between isolated breaks");
    tp::PreparedScene::Data unbroken{};
    unbroken.finish = d.finish;
    unbroken.finish.cracks.enabled = false;
    tp::prepareFinish(unbroken, scene, nullptr, {});
    scene::Prism intact;
    check(tp::cutPlate(unbroken, 0, cap, intact), "prepare intact slab");
    for (size_t i = 5; i < intact.front[0].size(); i += 2) {
        check(intact.front[0][i] == 18, "a straight rim without a fracture has no teeth");
    }
    auto supported = scene;
    supported.prisms[0].surfaceId = 32;
    auto low = cap;
    low.kind = scene::KIND.CAP_LOW;
    low.surfaceId = 33;
    low.id++;
    low.front = {{0, 18, 144, 18, 144, 32, 0, 32}};
    low.back = low.front;
    low.walls.front().ring = low.front.front();
    supported.prisms.push_back(low);
    tp::PreparedScene::Data layers{};
    layers.finish = d.finish;
    tp::prepareFinish(layers, supported, nullptr, {});
    check(layers.plan->plates[0].at(3).overlap == 0, "no flake over a different walk");
    supported.prisms[1].surfaceId = 32;
    tp::prepareFinish(layers, supported, nullptr, {});
    const auto overlap = layers.plan->plates[0].at(3).overlap;
    check(overlap > 0 && overlap <= d.finish.layers.thicknessM[1] && layers.plan->plates[1].at(3).fold == 0,
          "only the upper plate overlaps its matching support");
    layers.finish.edge.enabled = false;
    tp::prepareFinish(layers, supported, nullptr, {});
    const auto disabled = layers.plan->plates[0].at(3);
    check(disabled.overlap == 0 && disabled.fold == 0, "no hidden shoulder with A1 disabled");
    tp::PaintContext context;
    tp::ContactTile noContact(nullptr, d, context.buffers(), 2, 0, 0, 160, 100);
    d.faces.resize(2);
    auto& face = d.faces[1];
    face.code = 8;
    face.kind = scene::KIND.RECESS;
    face.thicknessM = 1.25;
    const auto sample = [&](int width, double x, double y = 0., float z = 0.f) {
        std::vector<tp::Pixel> field(100 * width, {1, z});
        tp::sculpt(d, {field.data(), width, 100, nullptr, nullptr}, 2, x, y, noContact);
        return field;
    };
    const auto full = sample(160, 0), right = sample(80, 40);
    double lowest = 1e9, highest = -1;
    bool same = true;
    for (size_t n = 0; n < right.size(); ++n) {
        const auto z = right[n].z;
        lowest = std::min<double>(lowest, z);
        highest = std::max<double>(highest, z);
        same &= z == full[n / 80 * 160 + 80 + n % 80].z;
    }
    check(same && highest - lowest > .4 && lowest >= 0 && highest <= .2 * 24 * face.thicknessM,
          "rock relief is solid, bounded and tile independent");
    const auto flat = [](const auto& data) {
        return std::ranges::all_of(data, [](auto px) { return px.z == 0; });
    };
    face.slot = 1;
    check(flat(sample(160, 0)), "exclude hole floors");
    face.slot = 0;
    d.caves.w = d.caves.h = 2;
    d.caves.cell = 100;
    d.caves.sky.assign(4, .4f);
    d.caves.sun.assign(4, .4f);
    d.caves.open.assign(4, 1);
    check(flat(sample(160, 0)), "exclude the actual cave interior");
    d.caves = {};
    face.kind = scene::KIND.DEEP;
    check(flat(sample(160, 0)), "exclude deep wall");
    face.kind = scene::KIND.CAP_LOW;
    face.thicknessM = .167;
    auto thin = sample(160, 0);
    check(!flat(thin) &&
              std::ranges::all_of(thin, [&](auto v) { return v.z >= 0 && v.z <= .2 * 24 * face.thicknessM; }),
          "limited depth even on a thin lower ledge");
    face.kind = scene::KIND.CAP;
    face.thicknessM = 2;
    face.wall = true;
    face.slot = tp::FaceInfo::wallSlot;
    std::vector<tp::Pixel> wall(288 * 16);
    for (size_t i = 0; i < wall.size(); ++i)
        wall[i] = {1, float((8 - (i / 288 + .5) * .5) / d.proj.py)};
    const auto original = wall;
    tp::sculpt(d, {wall.data(), 288, 16, nullptr, nullptr}, 2, 0, -8, noContact);
    check(
        !std::equal(wall.begin(), wall.end(), original.begin(), [](auto a, auto b) { return a.z == b.z; }) &&
            std::ranges::all_of(wall, [](auto p) { return p.z >= 0 && p.z <= 48; }),
        "top fractures displace depth inside the prism");

    // With no marks, the bevel itself must intersect both sides of the crease.
    tp::PreparedScene::Data bevel{};
    bevel.proj = d.proj;
    bevel.finish = d.finish;
    bevel.finish.cracks.enabled = bevel.finish.fragments.enabled = bevel.finish.layers.enabled = false;
    tp::prepareFinish(bevel, scene, nullptr, {});
    bevel.faces = d.faces;
    bevel.faces.push_back(face);
    bevel.faces.back().slot = 0;
    bevel.faces.back().wall = false;
    std::array<tp::Pixel, 3> crease{{{1, float(.012 / scene.proj.py)}, {2, 0}, {2, 0}}};
    tp::sculpt(bevel, {crease.data(), 1, 3, nullptr, nullptr}, 1 / .024, 72, -.024, noContact);
    check(crease[0].z > .1 && crease[1].z > 0 && crease[1].z < crease[0].z && crease[2].z < crease[1].z &&
              crease[0].z - crease[1].z < .02,
          "one bevel crosses the top and the front with a continuous slope");
}
void samples() {
    auto b = reference();
    b.finish.enabled = false;
    const auto base = prkos::generateTerrain(b);
    b.finish.enabled = true;
    const auto next = prkos::generateTerrain(b, prkos::TerrainDetail::Full, base.get());
    check(next->piecesBuilt == 0 && next->ground.solids == base->ground.solids &&
              toJson(base->description) == toJson(next->description),
          "visual changes leave all generated rock, collision and survey solids intact");
    const auto& scene = next->scene;
    const auto frame = scene.finishFrame;
    tp::TileRequest r{.worldX = frame.xUnits(-5),
                      .worldY = frame.yUnits(-2),
                      .worldWidth = 384,
                      .worldHeight = 240,
                      .pixelsPerUnit = 1};
    const auto old = tp::prepare(base->scene, nullptr);
    const auto original = tp::paintTile(old, r);
    const auto p = tp::prepare(scene, nullptr, &old);
    const auto full = tp::paintTile(p, r);
    const auto stats = tp::finishStats(p);
    check(!old.data()->plan && !old.data()->drainage && stats.charts && stats.cracks && stats.channels &&
              stats.stones,
          "derived fields are opt-in");
    check(tp::shading(p).bedFill > 0 && tp::shading(p).bedFill < 1 && tp::shading(old).bedFill == 0,
          "only finished ochre beds use diffuse fill");
    compareTiles(p, r, full);
    auto render = [&](const Finish& f) {
        const auto prepared = tp::prepare(scene, nullptr, &p, &f);
        if (!f.active()) {
            check(!prepared.data()->plan && !prepared.data()->drainage, "disabled data skipped");
        }
        return tp::paintTile(prepared, r).rgba;
    };
    Finish zero = b.finish;
    zero.strength = 0;
    check(render(zero) == original.rgba, "zero strength matches the original");
    zero = b.finish;
    zero.rockStrength = zero.plateStrength = 0;
    check(render(zero) == original.rgba, "zero overrides match the original");
    zero = b.finish;
    visitFinish(zero, [](auto, auto, auto, bool& on, auto) { on = false; });
    check(render(zero) == original.rgba, "all switches off matches the original");
    visitFinish(b.finish, [&](Process id, const char* key, const char*, bool, auto) {
        Finish only = zero, without = b.finish;
        visitFinish(only, [&](auto other, auto, auto, bool& on, auto) { on = other == id; });
        visitFinish(without, [&](auto other, auto, auto, bool& on, auto) { on = other != id; });
        check(render(only) != original.rgba, std::string("isolated ") + key);
        check(render(without) != full.rgba, std::string("omitted ") + key);
    });
    auto changed = b.finish;
    changed.veins.palette++;
    const auto recolour = tp::prepare(scene, nullptr, &p, &changed);
    check(recolour.data()->plan == p.data()->plan && recolour.data()->peels == p.data()->peels &&
              recolour.data()->drainage == p.data()->drainage && tp::paintTile(recolour, r).rgba != full.rgba,
          "colour reuses all structural fields");
    changed.strata.dipDeg = -25;
    const auto shifted = tp::prepare(scene, nullptr, &recolour, &changed);
    check(shifted.data()->plan != p.data()->plan && shifted.data()->drainage != p.data()->drainage,
          "dip invalidates drainage");
    auto again = tp::prepare(scene, nullptr);
    check(tp::finishStats(again).key == stats.key && tp::paintTile(again, r).rgba == full.rgba,
          "independent preparations agree");
    auto low = b.finish;
    low.quality = FinishQuality::Low;
    const auto distant = tp::prepare(scene, nullptr, &p, &low);
    check(distant.data()->plan == p.data()->plan, "LOD keeps the same stroke identities");
    bool folded = false;
    for (const auto& plate : p.data()->plan->plates) {
        for (const auto& c : plate.cracks) {
            if (c.y * (c.y + c.dy) < 0) {
                const double lip = c.x - c.dx * c.y / c.dy;
                if (lip > .1 && lip < plate.rim.back().s - .1) {
                    tp::FinishSample front{}, top{};
                    tp::plateMaterial(plate, b.finish, lip, 1e-8, .4, 1, 1. / 96, 1., front);
                    tp::plateMaterial(plate, low, lip, -1e-8, .4, 1, 1. / 32, .3, top);
                    check(front.crack > 0 && top.crack > 0, "folded stroke crosses both LODs");
                    folded = true;
                }
            }
        }
        for (const auto& point : plate.rim) {
            check(std::isfinite(point.s) && point.inset >= 0 && point.inset <= b.finish.edge.maxInsetM,
                  "bounded rim");
        }
    }
    check(folded, "fractures continue over the fold");
    for (const auto& l : p.data()->drainage->segments) {
        check(std::isfinite(l.x + l.dx + l.y + l.dy) && l.dy > 0 && l.flow >= 0, "finite downward runoff");
    }
    std::stop_source cancelled;
    cancelled.request_stop();
    check(!tp::prepare(scene, nullptr, nullptr, nullptr, cancelled.get_token()).data()->drainage,
          "cancelled before drainage");
}
} // namespace
int main() {
    document();
    cycles();
    drainage();
    limits();
    bedCuts();
    geometry();
    samples();
    return failures ? 1 : 0;
}
