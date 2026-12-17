// Checks the strata layer of the terrain generator against the fingerprints recorded for the golden
// cases.
//
//     terrain_strata_tests [--record] prkosEngine/tests/fixtures/terrain/strata-reference.json
//
// Per run the bed model is sampled on a lattice and the hard beds are traced; both must hash to the
// fixture's values. `--record` writes the values computed now into the fixture (fixture.hpp).
#include "fixture.hpp"

#include "prkos/procgen/terrain/jsFormat.hpp"
#include "prkos/procgen/terrain/strata.hpp"

#include <iostream>
#include <string>

using namespace prkos::terrain;
using terrainTest::json;

namespace {
/// The `key` of a bed in the fixture: `'s' + set` or `'f' + set + ':' + bed`.
std::string key(strata::Kind kind, int set, double bed) {
    std::string text = kind == strata::Kind::Shelf ? "s" : "f";
    text += std::to_string(set);
    if (kind == strata::Kind::Foreset) {
        text += ':';
        appendJsNumber(text, bed + 0.0); // + 0.0: a negative zero prints as "0"
    }
    return text;
}
double number(const json& object, const char* name, double fallback) {
    return object.is_object() && object.contains(name) ? object.at(name).get<double>() : fallback;
}
} // namespace

int main(int argc, char** argv) {
    terrainTest::takeRecordFlag(argc, argv);
    if (argc != 2) {
        std::cerr << "usage: terrain_strata_tests [--record] <strata-reference.json>\n";
        return 2;
    }
    json ref = terrainTest::readFixture(argv[1]);

    Rings holes;
    for (const json& e : ref.at("holes")) {
        holes.push_back(
            core::reverseRing(core::ellipseRing(e[0].get<double>(), e[1].get<double>(), e[2].get<double>(),
                                                e[3].get<double>(), e[4].get<double>(), 28)));
    }

    int failures = 0;
    for (json& run : ref.at("runs")) {
        const std::string name = run.at("case").get<std::string>() +
                                 (run.at("variant").get<std::string>().empty() ? "" : " / ") +
                                 run.at("variant").get<std::string>();
        std::vector<layout::Curve> curves;
        for (const json& curve : run.at("curves")) {
            layout::Curve points;
            for (const json& p : curve) {
                points.push_back({p[0].get<double>(), p[1].get<double>()});
            }
            curves.push_back(std::move(points));
        }
        layout::Params params;
        const json& lp = run.at("params");
        params.seed = number(lp, "seed", params.seed);
        params.width = number(lp, "width", params.width);
        params.height = number(lp, "height", params.height);
        params.ground = number(lp, "ground", params.ground);
        params.flowAngle = number(lp, "flowAngle", params.flowAngle);
        const layout::Layout L = layout::generate(curves, params);

        strata::Options options;
        const json& mo = run.at("model");
        options.dip = number(mo, "dip", options.dip);
        options.spacing = number(mo, "spacing", options.spacing);
        options.hardShare = number(mo, "hardShare", options.hardShare);
        if (mo.is_object() && mo.contains("protrude")) {
            options.protrude = {mo.at("protrude")[0].get<double>(), mo.at("protrude")[1].get<double>()};
        }
        const strata::Model M(L, options);

        // The bed model on a lattice.
        std::string text;
        for (int y = 100; y < 480; y += 7) {
            for (int x = 3; x < 1800; x += 13) {
                double bedding = 0;
                const double d = layout::depthAt(L, x, y, &bedding);
                const auto s =
                    d >= layout::CAP_BAND ? M.sample(x, y, d, layout::CAP_BAND, bedding) : std::nullopt;
                if (!s) {
                    text += '-';
                    continue;
                }
                text += key(s->kind, s->set, s->bed);
                text += s->hard ? '#' : '.';
                appendJsNumber(text, s->protrude);
                text += ';';
            }
        }
        const std::string samples = fnv1aHex(text);

        // The traced hard beds.
        const json& bo = run.at("beds_options");
        strata::BedsOptions bedsOptions{.band = layout::CAP_BAND, .holes = holes};
        bedsOptions.grid = number(bo, "grid", bedsOptions.grid);
        bedsOptions.steps = static_cast<int>(number(bo, "steps", bedsOptions.steps));
        bedsOptions.eps = number(bo, "eps", bedsOptions.eps);
        const std::vector<strata::Bed> beds = strata::beds(L, M, bedsOptions);
        JsonWriter out;
        out.beginArray();
        for (const strata::Bed& b : beds) {
            out.beginArray();
            out.string(key(b.kind, b.set, b.bed));
            out.string(b.kind == strata::Kind::Shelf ? "shelf" : "foreset");
            out.number(b.protrude);
            out.beginArray();
            for (const Ring& r : b.rings) {
                out.numbers(r);
            }
            out.endArray();
            out.endArray();
        }
        out.endArray();
        const std::string bedsHash = fnv1aHex(out.text());
        if (terrainTest::recording) {
            run["samples"] = samples;
            run["beds"] = bedsHash;
            run["count"] = beds.size();
        }

        const bool ok = samples == run.at("samples").get<std::string>() &&
                        bedsHash == run.at("beds").get<std::string>() &&
                        static_cast<int>(beds.size()) == run.at("count").get<int>();
        failures += !ok;
        std::cout << (ok ? "ok    " : "FAIL  ") << name << ": samples " << samples << ", beds " << bedsHash
                  << " (" << beds.size() << ")";
        if (!ok) {
            std::cout << "; fixture " << run.at("samples").get<std::string>() << ", "
                      << run.at("beds").get<std::string>() << " (" << run.at("count").get<int>() << ")";
        }
        std::cout << '\n';
    }
    if (terrainTest::recording) {
        terrainTest::writeFixture(argv[1], ref);
        std::cout << "strata: all runs recorded\n";
        return 0;
    }
    if (failures) {
        std::cerr << failures << " strata run(s) differ from the fixture\n";
        return 1;
    }
    std::cout << "strata: all runs identical to the fixture\n";
    return 0;
}
