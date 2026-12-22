#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/procgen/vegetation/assemblyModels.hpp"
#include "prkos/procgen/vegetation/motion.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <set>
#include <stdexcept>
namespace {
using namespace prkos::vegetation;
void check(bool valid, const char* why) {
    if (!valid) {
        throw std::runtime_error(why);
    }
}
template <typename F> void reject(F f) {
    try {
        f();
    } catch (const std::exception&) {
        return;
    }
    throw std::runtime_error("Invalid assembly accepted");
}
void equal(const Mesh& a, const Mesh& b) {
    check(a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Vertex)) == 0,
          "Original geometry changed");
}
void test(const std::filesystem::path& source, const std::filesystem::path& output) {
    auto r = loadAssembly(source);
    auto stem = stemModel();
    check(stem.joints.size() == 5 && stem.triangleCount() > 0, "Skinned stem sections");
    check(roundModel(48).triangleCount() > roundModel(14).triangleCount(), "Centre resolution");
    auto a = assemble(r), b = assemble(r, true);
    equal(a.mesh, bake(r.species, a.form));
    equal(b.mesh, bakeReduced(r.species, b.form));
    check(a.organs.size() == 30 && b.organs.size() == 30, "Aster composition");
    std::set<std::string> seen;
    size_t next = 0;
    for (const auto& n : a.organs) {
        check(n.first == next && n.count % 3 == 0, "Disjoint triangle ranges");
        next += n.count;
        check((n.parent.empty() ? n.id == "stem" : seen.contains(n.parent)) && seen.insert(n.id).second,
              "Invalid parent");
        auto reduced = b.find(n.id);
        check(reduced && n.parent == reduced->parent && n.anchor.arc == reduced->anchor.arc,
              "LOD lost joint");
        for (double growth : {0., .39, .89, 1.}) {
            for (double wind : {-1., 1.}) {
                auto pose = animate(a.form, {growth, 1.2, wind, wind * .28});
                auto joint = deform(n.anchor, pose), coarse = deform(reduced->anchor, pose);
                check(std::hypot(joint.x - coarse.x, joint.y - coarse.y) < 1e-6, "LOD moves attachment");
                if (n.kind == OrganKind::Petal || n.kind == OrganKind::Centre || n.kind == OrganKind::Head) {
                    auto end = deform(a.find("stem")->tip, pose);
                    check(std::hypot(joint.x - end.x, joint.y - end.y) < 1e-6, "Head detached from stem");
                }
            }
        }
    }
    check(next == a.mesh.size(), "Unowned triangles");
    auto& e = r.edits["petal.4"];
    e.angle = 5;
    e.length = 1.28;
    e.width = 1.27;
    e.pigment = Rgb{1, .38, .55};
    using M = prkos::construction::Modifier;
    check(a.florets.size() == 38 && b.florets.empty(), "Disc resolution");
    e.surface = r.petals;
    e.surface->order = {M::Bend, M::Depth, M::Twist};
    e.surface->twist = -28;
    e.surface->material = "orchid";
    r.leaves.grain = .17f;
    saveAssembly(r, output);
    auto copy = loadAssembly(output);
    check(copy.edits == r.edits && copy.petals == r.petals && copy.leaves == r.leaves,
          "Sparse edits round trip");
    auto invalid = copy;
    invalid.petals.order = {M::Bend, M::Bend};
    reject([&] { saveAssembly(invalid, output); });
    check(loadAssembly(output).edits == r.edits, "Failed save damaged previous document");
    auto edited = assemble(copy);
    auto& petal = *edited.find("petal.4");
    for (size_t i = 0; i < a.mesh.size(); ++i) {
        if (i < petal.first || i >= petal.first + petal.count) {
            check(std::memcmp(&a.mesh[i], &edited.mesh[i], sizeof(Vertex)) == 0,
                  "An edit moved another organ");
        }
    }
    auto pose = animate(edited.form, {});
    auto p = deform(petal.anchor, pose), q = deform(petal.tip, pose);
    auto hit = edited.pick(p + (q - p) * .86, pose);
    check(hit && hit->id == petal.id, "Cannot pick edited petal");
    r.edits["leaf.2"].visible = false;
    check(assemble(r).find("leaf.2")->count == 0, "Hidden leaf");
    r.edits["stem"].visible = false;
    reject([&] { assemble(r); });
    r.edits.clear();
    r.edits["petal.33"] = {};
    reject([&] { assemble(r); });
    r.edits.clear();
    r.edits["head"].width = -1;
    reject([&] { assemble(r); });

    auto poppy = loadAssembly(source.parent_path() / "poppy.assembly.json");
    auto bloom = assemble(poppy);
    const auto materials =
        prkos::construction::loadMaterials(source.parent_path().parent_path() / "materials/surfaces.json");
    prkos::vegetation::Motion motion;
    Frame frame{1, 1.31, .86, .27};
    const prkos::model::JointMatrix base{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    size_t slot = size_t(bloom.find("leaf.4") - bloom.organs.data());
    motion.advance(bloom, frame, 3000);
    auto moved = motion.palette(slot, base, 1, 600);
    check(moved.front() == base && moved.back() != base, "Anchored spring");
    motion.advance(bloom, frame, 3000);
    check(motion.palette(slot, base, 1, 600) == moved, "Paused spring drift");
    const auto& petalStage = *bloom.find("petal.3");
    auto before = prkos::vegetation::develop(petalStage, animate(bloom.form, {.65, 0, 0, 0}));
    auto bud = prkos::vegetation::develop(petalStage, animate(bloom.form, {.84, 0, 0, 0}));
    auto partway = prkos::vegetation::develop(petalStage, animate(bloom.form, {.92, 0, 0, 0}));
    auto mature = animate(bloom.form, {1, .8, .42, 0});
    auto open = prkos::vegetation::develop(petalStage, mature);
    check(std::hypot(before.reach.x, before.reach.y) == 0 && bud.reach.y > 0 && bud.open < partway.open &&
              partway.open < open.open,
          "Petal development");
    check(open.reach == deform(petalStage.tip, mature) - deform(petalStage.anchor, mature),
          "Mature pose changed");
    auto posed = moved;
    prkos::vegetation::unfurl(posed, open, 1);
    check(posed == moved, "Unexpected changes after flowering");
    prkos::vegetation::unfurl(posed, bud, 1);
    check(posed != moved && posed[0][3] == 0 && posed[0][7] == 0 && posed[0][11] == 0, "Bud detached");
    auto farPose = motion.palette(slot, base, 1, 70);
    check(farPose.back() == base, "Distant spring detail");
    frame.seconds = 5;
    motion.advance(bloom, frame, 3000);
    frame.seconds = 1.31;
    motion.advance(bloom, frame, 3000);
    check(motion.palette(slot, base, 1, 600) == moved, "Nonrepeatable seek");
    frame.wind = frame.contact = 0;
    for (int i = 0; i < 240; ++i) {
        frame.seconds += 1. / 120;
        motion.advance(bloom, frame, 3000);
    }
    check(std::abs(motion.palette(slot, base, 1, 600).back()[1]) < .001, "Undamped spring");
    auto flat = assemble(poppy, true, materials);
    auto unpainted = assemble(poppy, true);
    auto* blade = flat.find("leaf.4");
    check(blade && blade->count && flat.mesh.size() == unpainted.mesh.size() &&
              flat.mesh[blade->first].colour != unpainted.mesh[blade->first].colour,
          "Missing 2D surface tint");
    check(blade->pigment == bloom.find("leaf.4")->pigment, "Leaf tint changed across detail levels");
    equal(flat.mesh, assemble(poppy, true, materials).mesh);
    const auto& upper = poppy.edits.at("leaf.7").surface;
    check(std::ranges::find(poppy.leaves.order, M::Lobes) != poppy.leaves.order.end() && upper &&
              upper->lobes.depth < poppy.leaves.lobes.depth,
          "Poppy leaf profiles");
    check(poppy.species.petals == 4 && bloom.find("petal.4") && !bloom.find("petal.5"), "Poppy ring");
    check(poppy.edits.at("petal.2").surface && !poppy.edits.at("petal.1").surface,
          "Local and shared petal surfaces");
    saveAssembly(poppy, output);
    auto restored = loadAssembly(output);
    check(restored.petals == poppy.petals && restored.leaves == poppy.leaves &&
              restored.edits == poppy.edits && restored.centre == poppy.centre,
          "Poppy round trip");
    equal(bloom.mesh, assemble(restored).mesh);
    check(poppy.centre && bloom.florets.empty(), "Unexpected legacy florets");
    auto c = *poppy.centre;
    const auto layout = stamenLayout(c, 518);
    check(layout.size() == size_t(c.stamens) && layout.front().tip.x == stamenLayout(c, 518).front().tip.x,
          "Stamen count or reproducibility");
    const auto full = centreModel(c, 518, {1, 1, 1}, false);
    const auto small = centreModel(c, 518, {1, 1, 1}, true);
    check(full.triangleCount() > small.triangleCount() && full.joints.size() == 1, "Centre detail");
    poppy.centre->stamens = 65;
    reject([&] { assemble(poppy); });
    poppy.centre->stamens = 1;
    poppy.centre->pistil = .93;
    reject([&] { assemble(poppy); });

    for (auto name : {"tulip", "daisy", "rose"}) {
        auto sample = loadAssembly(source.parent_path() / (std::string(name) + ".assembly.json"));
        auto model = assemble(sample);
        check(sample.bloom && model.find("petal." + std::to_string(sample.species.petals)),
              "Missing layered organ");
        saveAssembly(sample, output);
        auto reloaded = loadAssembly(output);
        check(reloaded.bloom == sample.bloom, "Lost bloom shape");
        equal(model.mesh, assemble(reloaded).mesh);
        ++sample.bloom->layers.front().count;
        reject([&] { assemble(sample); });
    }
    auto iris = loadAssembly(source.parent_path() / "iris.assembly.json");
    const auto flower = assemble(iris);
    check(iris.species.petals == 6 && iris.centre && iris.centre->stamens == 3, "Iris composition");
    int up = 0, down = 0, leaves = 0;
    for (const auto& organ : flower.organs) {
        if (organ.kind == OrganKind::Petal) {
            up += organ.tip.y > 0;
            down += organ.tip.y < 0;
        }
        if (organ.kind == OrganKind::Leaf && organ.visible) {
            ++leaves;
        }
    }
    check(up == 3 && down == 3 && leaves == 8, "Iris standards, falls and foliage");
    saveAssembly(iris, output);
    const auto saved = loadAssembly(output);
    check(saved.edits == iris.edits && saved.leaves == iris.leaves && saved.petals == iris.petals &&
              saved.centre == iris.centre,
          "Iris round trip");
    equal(assemble(iris, true).mesh, assemble(saved, true).mesh);
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected aster and scratch paths");
        test(argv[1], argv[2]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
