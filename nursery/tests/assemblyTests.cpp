#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/procgen/vegetation/assemblyModels.hpp"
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
