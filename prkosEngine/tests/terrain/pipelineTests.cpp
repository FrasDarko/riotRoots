// Runs the whole terrain generator (layout -> description -> collider -> scene) for the inputs of
// pipeline-reference.json and compares every fingerprint with the fixture.
//
//     terrain_pipeline_tests [--record] prkosEngine/tests/fixtures/terrain/pipeline-reference.json
//
// The fixture covers what the golden cases do not: preview builds, every build option, the other rib
// styles, the older look without rib gaps, unusual parameters, a larger world and a world without
// curves. Per run: `terrain` is the hash of the description as JSON, `collision` of the collider
// sampled every 8 units, `scene` of the draw order; the counts tell where to look when a hash differs.
// `--record` writes the fingerprints computed now into the fixture (fixture.hpp).
//
// At the end the first run is built on several threads at once and must give the same text: the
// generator keeps no state between calls (Foundry and the game build terrain on worker threads).
#include "pipelineSupport.hpp"

#include "prkos/procgen/terrain/build.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>

using namespace terrainTest;

namespace {
/// Build options by the names of BuildOptions' members; an unknown name is an error.
BuildOptions readOptions(const json& options) {
    BuildOptions o;
    for (const auto& item : options.items()) {
        const std::string& key = item.key();
        const json& value = item.value();
        if (key == "grid") {
            o.grid = value.get<double>();
        } else if (key == "coarse") {
            o.coarse = value.get<double>();
        } else if (key == "refine") {
            o.refine = value.get<int>();
        } else if (key == "eps") {
            o.eps = value.get<double>();
        } else if (key == "walk") {
            o.walk = value.get<bool>();
        } else if (key == "capBand") {
            o.capBand = value.get<double>();
        } else if (key == "dTop") {
            o.dTop = value.get<double>();
        } else if (key == "struts") {
            o.struts = value.get<bool>();
        } else if (key == "windows") {
            o.windows = value.get<bool>();
        } else if (key == "bodyPlates") {
            o.bodyPlates = value.get<bool>();
        } else if (key == "groundStrip") {
            o.groundStrip = value.get<bool>();
        } else if (key == "strata") { // true = the defaults, an object overrides some of them
            strata::Options s;
            if (value.is_object()) {
                for (const auto& member : value.items()) {
                    const std::string& name = member.key();
                    if (name == "dip") {
                        s.dip = member.value().get<double>();
                    } else if (name == "spacing") {
                        s.spacing = member.value().get<double>();
                    } else if (name == "warp") {
                        s.warp = member.value().get<double>();
                    } else if (name == "hardShare") {
                        s.hardShare = member.value().get<double>();
                    } else if (name == "ribWidth") {
                        s.ribWidth = member.value().get<double>();
                    } else {
                        throw std::runtime_error("unknown strata option '" + name + "'");
                    }
                }
                o.strata = s;
            } else if (value.get<bool>()) {
                o.strata = s;
            }
        } else {
            throw std::runtime_error("unknown build option '" + key + "'");
        }
    }
    return o;
}

/// What one run produces, as the fixture stores it.
struct Fingerprint {
    std::string terrain, collision, scene;
    json counts;
    std::string text; ///< the description as JSON
    double layoutMs = 0, buildMs = 0;
};

Fingerprint fingerprint(const json& run) {
    using Clock = std::chrono::steady_clock;
    const auto ms = [](Clock::time_point from) {
        return std::chrono::duration<double, std::milli>(Clock::now() - from).count();
    };
    const layout::Params params = readParams(run.at("params"));
    const std::vector<layout::Curve> curves = readCurves(run.at("curves"));
    const BuildOptions options = readOptions(run.at("options"));

    Fingerprint f;
    auto start = Clock::now();
    const layout::Layout L = layout::generate(curves, params);
    f.layoutMs = ms(start);
    start = Clock::now();
    const Description T = build(L, options);
    f.buildMs = ms(start);

    f.text = toJson(T);
    f.terrain = fnv1aHex(f.text);
    f.collision = fnv1aHex(joined(collisionRows(Collider(T), params.width, params.height)));
    const scene::Scene S = scene::build(T);
    f.scene = fnv1aHex(sceneSummary(S));
    f.counts = {{"bodyRings", T.parts.body.rings.size()},
                {"holes", T.parts.body.holes.size()},
                {"recessRings", T.parts.recess.rings.size()},
                {"recessHoles", T.parts.recess.holes.size()},
                {"beds", T.parts.beds.size()},
                {"plates", T.parts.plates.size()},
                {"collisionRings", T.collision.rings.size()},
                {"walkLines", T.walkable.lines.size()},
                {"prisms", S.prisms.size()}};
    return f;
}
} // namespace

int main(int argc, char** argv) {
    takeRecordFlag(argc, argv);
    if (argc != 2) {
        std::cerr << "usage: terrain_pipeline_tests [--record] <pipeline-reference.json>\n";
        return 2;
    }
    int failed = 0;
    size_t identical = 0;
    try {
        json fixture = readFixture(argv[1]);
        json& runs = fixture.at("runs");
        for (json& run : runs) {
            const std::string name = run.at("name").get<std::string>();
            const Fingerprint f = fingerprint(run);
            if (recording) {
                run["terrain"] = f.terrain;
                run["collision"] = f.collision;
                run["scene"] = f.scene;
                run["counts"] = f.counts;
            }
            bool ok = true;
            std::string details;
            const auto compare = [&](const char* what, const std::string& got) {
                const std::string want = run.at(what).get<std::string>();
                if (got != want) {
                    ok = false;
                    details += std::string("    ") + what + " " + got + ", fixture " + want + '\n';
                }
            };
            compare("terrain", f.terrain);
            compare("collision", f.collision);
            compare("scene", f.scene);
            if (!ok) {
                for (const auto& count : run.at("counts").items()) {
                    const auto got = f.counts.at(count.key()).get<long long>(),
                               want = count.value().get<long long>();
                    if (got != want) {
                        details += "    " + count.key() + ": " + std::to_string(got) + ", fixture " +
                                   std::to_string(want) + '\n';
                    }
                }
            }
            std::printf("%s  %-40s layout %5.1f ms, build %6.1f ms\n", ok ? "ok  " : "FAIL", name.c_str(),
                        f.layoutMs, f.buildMs);
            std::cout << details;
            failed += ok ? 0 : 1;
            identical += ok ? 1 : 0;
        }

        // the same run on several threads at once
        const json& first = runs.at(0);
        const std::string expected = fingerprint(first).text;
        std::vector<std::string> texts(4);
        {
            std::vector<std::thread> threads;
            for (std::string& text : texts) {
                threads.emplace_back([&first, &text] { text = fingerprint(first).text; });
            }
            for (std::thread& thread : threads) {
                thread.join();
            }
        }
        bool same = true;
        for (const std::string& text : texts) {
            same = same && text == expected;
        }
        std::cout << (same ? "ok    " : "FAIL  ") << "four threads building '"
                  << first.at("name").get<std::string>() << "' at once give the same description\n";
        failed += same ? 0 : 1;

        if (recording) {
            writeFixture(argv[1], fixture);
            std::cout << runs.size() << " runs recorded\n";
        } else {
            std::cout << identical << " of " << runs.size() << " runs identical to the fixture\n";
        }
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 2;
    }
    return failed == 0 ? 0 : 1;
}
