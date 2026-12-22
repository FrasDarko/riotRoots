#include "studio/studio.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace prkos::vegetation;
void check(bool valid, const char* message) {
    if (!valid) {
        throw std::runtime_error(message);
    }
}
void checkFrames(const nursery::Specimen& specimen) {
    const auto& f = *specimen.selection.best();
    for (double contact : {-1.6, 0., 1.6}) {
        for (int i = 0; i <= 100; ++i) {
            auto pose = animate(f, {i * .01, i * .143, .75, contact});
            for (const auto& v : specimen.mesh) {
                Vec2 p = deform(v, pose);
                check(std::isfinite(p.x) && std::isfinite(p.y), "non-finite vertex");
                if (i == 0) {
                    check(prkos::math::length(p) < .001, "hidden part escaped seed");
                }
                if (v.arc == 0 && i >= 10) {
                    check(prkos::math::length(p - Vec2{v.x, v.y}) < .001, "loose root");
                }
                if (v.group != 0 && v.x == 0 && v.y == 0) {
                    auto socket = v;
                    socket.group = 0;
                    check(prkos::math::length(p - deform(socket, pose)) <= .002, "detached organ");
                }
                for (auto& o : specimen.habitat.obstacles) {
                    check(clearance(p, p, o) > .0001, "plant entered obstacle");
                }
            }
        }
    }
}
void checkFile(nursery::Studio& studio, const std::filesystem::path& dir) {
    const auto path = dir / "roundtrip.plant.json";
    const auto saved = studio.plants[2].selection.best()->meshId;
    save(studio.species, path);
    studio.open(path);
    check(studio.plants[2].selection.best()->meshId == saved, "round trip");
    studio.selected = 2;
    studio.exportSelected(dir / "derived.mesh.json");
    check(std::filesystem::file_size(dir / "derived.mesh.json") > 1000, "empty exported mesh");
    std::ifstream input(path);
    std::string valid((std::istreambuf_iterator<char>(input)), {});
    input.close();
    auto invalid = [&](const std::string& field, const std::string& change) {
        auto text = valid;
        text.replace(text.find(field), field.size(), change);
        return text;
    };
    for (const auto& text : std::vector<std::string>{
             "{}", "{\"schemaVersion\":-1}", "[]", invalid("\"upright\"", "\"unknown\""),
             invalid("\"low\"", "\"left\""), invalid("\"required\": true", "\"required\": false"),
             invalid("\"heightM\": 1.2", "\"heightM\": -1")}) {
        std::ofstream(path) << text;
        bool refused = false;
        try {
            studio.open(path);
        } catch (const std::runtime_error&) {
            refused = true;
        }
        check(refused && studio.plants[2].selection.best()->meshId == saved, "lost last valid species");
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 3, "fixture and scratch folder required");
        nursery::Studio st;
        st.open(argv[1]);
        check(st.species.seed == 241 && st.species.petals == 9, "v4 fixture");
        const Shape shapes[] = {Shape::Upright, Shape::Right, Shape::Right, Shape::Low};
        for (int i = 0; i < 4; ++i) {
            auto& p = st.plants[i];
            auto* best = p.selection.best();
            check(p.selection.candidates.size() == 12 && best && best->shape == shapes[i],
                  "wrong habitat form");
            auto copy = st.species;
            std::reverse(copy.variants.begin(), copy.variants.end());
            auto again = resolve(copy, p.habitat);
            check(again.best() && *again.best() == *best, "order-dependent resolution");
            checkFrames(p);
        }
        check(st.plants[1].selection.best()->left < st.plants[1].selection.best()->right, "symmetric wall");
        auto& platform = st.plants[2];
        auto& f = *platform.selection.best();
        check(std::abs(f.arc.back() - 1.416) < .001 && std::abs(f.clearance - .131) < .001,
              "platform geometry");
        auto shortStem = st.species;
        shortStem.maxArc = 1.2;
        auto limited = resolve(shortStem, platform.habitat);
        check(limited.candidates[6].status == Status::TooLong, "arc length ignored");
        auto h = platform.habitat;
        h.obstacles.front().z = 1;
        auto open = resolve(st.species, h);
        check(open.best() && *open.best() == *st.plants[0].selection.best(), "disjoint depth");
        h.pending = true;
        check(resolve(st.species, h).status == Status::PendingData, "pending treated as empty");
        h.pending = false;
        h.supportHeights[1] = .04;
        check(resolve(st.species, h).status == Status::NoSupport, "bad support");
        h = {};
        h.light.reset();
        h.moisture.reset();
        auto unknown = resolve(st.species, h);
        check(unknown.density == 1 && std::abs(unknown.candidates[0].score - 1) < 1e-8,
              "unknown light penalty");
        h.obstacles.push_back({-.1, .1, .05, 1, 0, .1, Status::ReservedPath});
        check(!resolve(st.species, h).best(), "passage blocked");
        for (double left : {0., 3., 28., 30.}) {
            double previous = -1;
            for (int i = -90; i <= 90; ++i) {
                double a = limitedAngle(i * degree, left * degree, 28 * degree);
                check(a >= previous && a >= -left * degree && a <= 28 * degree, "invalid contact clamp");
                previous = a;
            }
        }
        // Removing the first branch must leave the later node channels intact.
        const auto& original = *st.plants[0].selection.best();
        const auto& first = original.branches.front();
        auto at = point(original, original.axis, first.arc) + first.reach * .39;
        Habitat trim;
        trim.obstacles.push_back({at.x - .01, at.x + .01, at.y - .01, at.y + .01});
        auto reduced = resolve(st.species, trim);
        const auto& trimmed = reduced.candidates[0].form.branches;
        check(trimmed.size() == original.branches.size() - 1 &&
                  std::equal(trimmed.begin(), trimmed.end(), original.branches.begin() + 1),
              "node identity after pruning");
        Species protectedPlant = st.species;
        protectedPlant.optional &= ~1u;
        check(resolve(protectedPlant, trim).candidates[0].status == Status::RequiredOrganBlocked,
              "required leaf lost");
        auto before = st.revision;
        st.advance(.1);
        check(st.revision == before, "wind regenerated forms");
        const auto form = *st.plants[2].selection.best();
        st.species.petal[0] = .5f;
        st.recolour();
        check(*st.plants[2].selection.best() == form, "pigment changed mesh key");
        std::filesystem::create_directories(argv[2]);
        checkFile(st, argv[2]);
        std::cout << "4 habitats, 12 candidates per site, 101 growth steps at 3 contact settings passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
