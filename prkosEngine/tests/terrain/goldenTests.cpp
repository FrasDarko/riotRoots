// Runs the terrain generator for the golden cases and compares the FNV-1a hash of every section with
// the golden file, hash for hash.
//
//     terrain_golden_tests [--record] prkosEngine/tests/fixtures/terrain/golden
//
// index.json lists the cases with their hashes and counts; CASE.json holds the input (curves and
// layout parameters), the hashes and counts again, and every section in full, so that a section whose
// hash differs is compared with its stored copy and the first differing values are printed. One
// function per section: `layout`, `terrain`, `collision` and `scene`, each building on the one before.
// `--record` writes the sections, hashes and counts computed now into the golden files (fixture.hpp).
// prkosEngine/procgen/terrain/DETERMINISM.md tells how to find the cause of a difference.
#include "pipelineSupport.hpp"

#include "prkos/procgen/terrain/build.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace terrainTest;

namespace {
enum class Outcome { Match, Mismatch };

/// Everything one golden case produces; later sections build on the earlier ones.
struct CaseRun {
    std::string name;
    json golden; ///< the whole CASE.json
    layout::Layout layout;
    Description terrain;
    std::size_t prisms = 0;
    double layoutMs = 0, buildMs = 0, sceneMs = 0;
};

double millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

/// Rounded to 0.001, as the layout summary stores coordinates.
double r3(double v) {
    return jsm::round(v * 1000) / 1000;
}

/// Print where two JSON values differ, depth first, at most `budget` lines.
void printDifferences(const json& actual, const json& expected, const std::string& path, int& budget) {
    if (budget <= 0 || actual == expected) {
        return;
    }
    if (actual.is_array() && expected.is_array()) {
        if (actual.size() != expected.size()) {
            std::cout << "    " << path << ": " << actual.size() << " entries, golden " << expected.size()
                      << '\n';
            budget--;
        }
        for (size_t i = 0; i < std::min(actual.size(), expected.size()); i++) {
            printDifferences(actual[i], expected[i], path + "[" + std::to_string(i) + "]", budget);
        }
        return;
    }
    if (actual.is_object() && expected.is_object()) {
        for (const auto& item : expected.items()) {
            if (!actual.contains(item.key())) {
                std::cout << "    " << path << "." << item.key() << ": missing\n";
                budget--;
            } else {
                printDifferences(actual.at(item.key()), item.value(), path + "." + item.key(), budget);
            }
        }
        return;
    }
    if (actual.is_string() && expected.is_string()) { // a row of the region grid: the first differing cell
        const std::string a = actual.get<std::string>(), e = expected.get<std::string>();
        size_t at = 0;
        while (at < a.size() && at < e.size() && a[at] == e[at]) {
            at++;
        }
        std::cout << "    " << path << " column " << at << ": got '" << a.substr(at, 12) << "', golden '"
                  << e.substr(at, 12) << "'\n";
        budget--;
        return;
    }
    std::cout << "    " << path << ": got " << actual.dump() << ", golden " << expected.dump() << '\n';
    budget--;
}

/// Compare the text of one section with the golden hash; on a mismatch print the first differences
/// against the section stored in the golden file. Recording stores the section and its hash.
Outcome compareSection(CaseRun& run, const char* section, const std::string& text) {
    const std::string hash = fnv1aHex(text);
    if (recording) {
        run.golden[section] = json::parse(text);
        run.golden["hashes"][section] = hash;
        std::cout << "  rec   " << section << " " << hash << '\n';
        return Outcome::Match;
    }
    const std::string expected = run.golden.at("hashes").at(section).get<std::string>();
    if (hash == expected) {
        std::cout << "  ok    " << section << " " << hash << '\n';
        return Outcome::Match;
    }
    std::cout << "  FAIL  " << section << " " << hash << ", golden " << expected << '\n';
    int budget = 12;
    printDifferences(json::parse(text), run.golden.at(section), section, budget);
    return Outcome::Mismatch;
}

// ---------------------------------------------------------------- sections
/// `layout`: generate, then its summary (slabs, cavities, blocks, galleries, openings and a grid of
/// region codes: x every 13, y every 7 units).
Outcome layoutSection(CaseRun& run) {
    const json& input = run.golden.at("input");
    const std::vector<layout::Curve> curves = readCurves(input.at("curves"));
    const layout::Params params = readParams(input.at("params"));
    const auto start = std::chrono::steady_clock::now();
    run.layout = layout::generate(curves, params);
    run.layoutMs = millisecondsSince(start);
    const layout::Layout& L = run.layout;

    JsonWriter out;
    out.beginObject();
    out.key("slabs").beginArray();
    for (const layout::Plate& p : L.plates) {
        out.numbers({r3(p.xa), r3(p.xb), r3(p.ya), r3(p.yb)});
    }
    out.endArray();
    out.key("voids").beginArray();
    for (const layout::Void& e : L.voids) {
        out.beginArray();
        out.number(static_cast<int>(e.kind))
            .number(r3(e.cx))
            .number(r3(e.cy))
            .number(r3(e.rx))
            .number(r3(e.ry));
        out.number(r3(e.rot)).boolean(e.through);
        out.endArray();
    }
    out.endArray();
    out.key("blocks").beginArray();
    for (const layout::Block& b : L.blocks) {
        out.numbers({r3(b.xl), r3(b.xr), r3(b.yTL), r3(b.yTR), r3(b.yb)});
    }
    out.endArray();
    out.key("galleries").beginArray();
    for (const layout::Gallery& g : L.galleries) {
        out.numbers({static_cast<double>(g.ga), static_cast<double>(g.gb)});
    }
    out.endArray();
    out.key("openings").beginArray();
    for (const layout::Void& e : L.openings) {
        out.numbers({r3(e.cx), r3(e.cy), r3(e.rx), r3(e.ry)});
    }
    out.endArray();
    out.key("regionGrid").beginObject();
    out.key("x0").number(3).key("dx").number(13).key("y0").number(100).key("dy").number(7);
    out.key("rows").beginArray();
    for (int y = 100; y < 480; y += 7) {
        std::string row;
        for (int x = 3; x < 1800; x += 13) {
            row += static_cast<char>('0' + static_cast<int>(layout::regionAt(L, x, y)));
        }
        out.string(row);
    }
    out.endArray();
    out.endObject();
    out.endObject();
    return compareSection(run, "layout", out.text());
}
/// `terrain`: the terrain description built from the layout (trace, plates, ribs, strata, build), as
/// toJson writes it.
Outcome terrainSection(CaseRun& run) {
    const auto start = std::chrono::steady_clock::now();
    run.terrain = build(run.layout);
    run.buildMs = millisecondsSince(start);
    return compareSection(run, "terrain", toJson(run.terrain));
}
/// `collision`: the collider of the terrain description sampled on a grid (the golden world is
/// 1800 x 600: 75 rows of 225 cells).
Outcome collisionSection(CaseRun& run) {
    const std::vector<std::string> rows = collisionRows(Collider(run.terrain), 1800, 600);
    const std::string hash = fnv1aHex(joined(rows));
    if (recording) {
        run.golden["collision"]["rows"] = rows;
        run.golden["hashes"]["collision"] = hash;
        std::cout << "  rec   collision " << hash << '\n';
        return Outcome::Match;
    }
    const std::string expected = run.golden.at("hashes").at("collision").get<std::string>();
    if (hash == expected) {
        std::cout << "  ok    collision " << hash << '\n';
        return Outcome::Match;
    }
    std::cout << "  FAIL  collision " << hash << ", golden " << expected << '\n';
    int budget = 6;
    printDifferences(json(rows), run.golden.at("collision").at("rows"), "collision.rows", budget);
    return Outcome::Mismatch;
}
/// `scene`: the draw order of the scene built from the terrain description.
Outcome sceneSection(CaseRun& run) {
    const auto start = std::chrono::steady_clock::now();
    const scene::Scene S = scene::build(run.terrain);
    run.sceneMs = millisecondsSince(start);
    run.prisms = S.prisms.size();
    return compareSection(run, "scene", sceneSummary(S));
}
/// What a case consists of: the numbers to look at first when a hash differs.
json counts(const CaseRun& run) {
    const layout::Layout& L = run.layout;
    const Description& T = run.terrain;
    json c = json::object();
    c["slabs"] = L.plates.size();
    c["voids"] = L.voids.size();
    c["blocks"] = L.blocks.size();
    c["plates"] = T.parts.plates.size();
    c["holes"] = T.parts.body.holes.size();
    c["recessHoles"] = T.parts.recess.holes.size();
    c["collisionRings"] = T.collision.rings.size();
    c["walkLines"] = T.walkable.lines.size();
    c["prisms"] = run.prisms;
    return c;
}
/// Write a recorded golden file or index: compact for a case, indented by one space for the index.
void writeGolden(const std::string& path, const json& value, bool indented) {
    std::ofstream file(path, std::ios::binary);
    if (!file || !(file << (indented ? value.dump(1) : stringify(value)) << '\n')) {
        throw std::runtime_error("cannot write " + path);
    }
}
} // namespace

int main(int argc, char** argv) {
    takeRecordFlag(argc, argv);
    if (argc != 2) {
        std::cerr << "usage: terrain_golden_tests [--record] <golden dir>\n";
        return 2;
    }
    const std::string dir = argv[1];
    int matched = 0, mismatched = 0;
    try {
        json index = readFixture(dir + "/index.json");
        for (json& entry : index.at("cases")) {
            CaseRun run;
            run.name = entry.at("case").get<std::string>();
            const std::string path = dir + "/" + run.name + ".json";
            run.golden = readFixture(path);
            std::cout << run.name << '\n';
            for (const Outcome outcome :
                 {layoutSection(run), terrainSection(run), collisionSection(run), sceneSection(run)}) {
                matched += outcome == Outcome::Match;
                mismatched += outcome == Outcome::Mismatch;
            }
            std::printf("  layout %.1f ms, description %.1f ms, scene %.2f ms\n", run.layoutMs, run.buildMs,
                        run.sceneMs);
            if (recording) {
                run.golden["counts"] = counts(run);
                entry["hashes"] = run.golden.at("hashes");
                entry["counts"] = run.golden.at("counts");
                writeGolden(path, run.golden, false);
            }
        }
        if (recording) {
            index["generator"] = "terrain_golden_tests --record";
            writeGolden(dir + "/index.json", index, true);
            std::cout << index.at("cases").size() << " golden cases recorded\n";
            return 0;
        }
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 2;
    }
    std::cout << matched << " sections match, " << mismatched << " differ\n";
    return mismatched == 0 ? 0 : 1;
}
