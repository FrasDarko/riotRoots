// Runs the terrain generator for the golden cases of the JavaScript reference and compares the
// FNV-1a hash of every section with the reference, hash for hash.
//
//     terrain_golden_tests riotEngine/tests/fixtures/terrain/golden
//
// The golden files come from terrainGen (tests/golden, written by tools/golden.html; their format is
// described in its README.md). A section whose hash differs is compared with the copy stored in the
// golden file and the first differing values are printed. One function per section: `layout` is
// ported; `terrain`, `collision` and `scene` are reported as skipped until their layers are.
// See riotEngine/procgen/terrain/PORTING.md for how to find the cause of a mismatch.
#include "riot/procgen/terrain/jsFormat.hpp"
#include "riot/procgen/terrain/layout.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using nlohmann::json;
using namespace riot::terrain;

namespace {
enum class Outcome { Match, Mismatch, Skipped };

/// Everything one golden case produces; later sections build on the earlier ones.
struct CaseRun {
    std::string name;
    json golden; ///< the whole CASE.json
    layout::Layout layout;
    double layoutMs = 0;
};

json readJson(const std::string& path) {
    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("cannot open " + path);
    }
    return json::parse(file);
}

/// `Math.round(v * 1000) / 1000` of the golden page.
double r3(double v) {
    return jsm::round(v * 1000) / 1000;
}

layout::Params readParams(const json& params) {
    layout::Params p;
    const auto read = [&](const char* key, double& field) {
        if (params.contains(key)) {
            field = params.at(key).get<double>();
        }
    };
    read("seed", p.seed);
    read("width", p.width);
    read("height", p.height);
    read("ground", p.ground);
    read("capThick", p.capThick);
    read("capPlates", p.capPlates);
    read("arches", p.arches);
    read("legs", p.legs);
    read("struts", p.struts);
    read("ribGaps", p.ribGaps);
    read("ribStyle", p.ribStyle);
    read("archSize", p.archSize);
    read("holeDensity", p.holeDensity);
    read("holeSize", p.holeSize);
    read("throughRatio", p.throughRatio);
    read("flowAngle", p.flowAngle);
    read("undercut", p.undercut);
    read("slabLen", p.slabLen);
    read("rubble", p.rubble);
    read("erosion", p.erosion);
    read("terrace", p.terrace);
    read("clearance", p.clearance);
    read("hang", p.hang);
    read("backOpen", p.backOpen);
    return p;
}
std::vector<layout::Curve> readCurves(const json& curves) {
    std::vector<layout::Curve> list;
    for (const json& curve : curves) {
        layout::Curve points;
        for (const json& point : curve) {
            points.push_back({point.at(0).get<double>(), point.at(1).get<double>()});
        }
        list.push_back(std::move(points));
    }
    return list;
}

/// Print where two JSON values differ, depth first, at most `budget` lines.
void printDifferences(const json& actual, const json& expected, const std::string& path, int& budget) {
    if (budget <= 0 || actual == expected) {
        return;
    }
    if (actual.is_array() && expected.is_array()) {
        if (actual.size() != expected.size()) {
            std::cout << "    " << path << ": " << actual.size() << " entries, reference " << expected.size()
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
        std::cout << "    " << path << " column " << at << ": got '" << a.substr(at, 12) << "', reference '"
                  << e.substr(at, 12) << "'\n";
        budget--;
        return;
    }
    std::cout << "    " << path << ": got " << actual.dump() << ", reference " << expected.dump() << '\n';
    budget--;
}

/// Compare the text of one section with the reference hash; on a mismatch print the first differences
/// against the section stored in the golden file.
Outcome compareSection(const CaseRun& run, const char* section, const std::string& text) {
    const std::string hash = fnv1aHex(text),
                      expected = run.golden.at("hashes").at(section).get<std::string>();
    if (hash == expected) {
        std::cout << "  ok    " << section << " " << hash << '\n';
        return Outcome::Match;
    }
    std::cout << "  FAIL  " << section << " " << hash << ", reference " << expected << '\n';
    int budget = 12;
    printDifferences(json::parse(text), run.golden.at(section), section, budget);
    return Outcome::Mismatch;
}
Outcome skipped(const char* section) {
    std::cout << "  skip  " << section << " (not ported yet)\n";
    return Outcome::Skipped;
}

// ---------------------------------------------------------------- sections
/// `layout`: generate, then the summary of tools/golden.html (slabs, cavities, blocks, galleries,
/// openings and a grid of region codes: x every 13, y every 7 units).
Outcome layoutSection(CaseRun& run) {
    const json& input = run.golden.at("input");
    const std::vector<layout::Curve> curves = readCurves(input.at("curves"));
    const layout::Params params = readParams(input.at("params"));
    const auto start = std::chrono::steady_clock::now();
    run.layout = layout::generate(curves, params);
    run.layoutMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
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
/// `terrain`: the terrain description built from the layout (trace, plates, ribs, strata, terrain).
Outcome terrainSection(CaseRun&) {
    return skipped("terrain");
}
/// `collision`: the collider of the terrain description sampled on a grid.
Outcome collisionSection(CaseRun&) {
    return skipped("collision");
}
/// `scene`: the draw order of the scene built from the terrain description.
Outcome sceneSection(CaseRun&) {
    return skipped("scene");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: terrain_golden_tests <golden dir>\n";
        return 2;
    }
    const std::string dir = argv[1];
    int matched = 0, mismatched = 0, skippedCount = 0;
    try {
        const json index = readJson(dir + "/index.json");
        for (const json& entry : index.at("cases")) {
            CaseRun run;
            run.name = entry.at("case").get<std::string>();
            run.golden = readJson(dir + "/" + run.name + ".json");
            std::cout << run.name << '\n';
            for (const Outcome outcome :
                 {layoutSection(run), terrainSection(run), collisionSection(run), sceneSection(run)}) {
                matched += outcome == Outcome::Match;
                mismatched += outcome == Outcome::Mismatch;
                skippedCount += outcome == Outcome::Skipped;
            }
            std::printf("  generate %.1f ms\n", run.layoutMs);
        }
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 2;
    }
    std::cout << matched << " sections match, " << mismatched << " differ, " << skippedCount << " skipped\n";
    return mismatched == 0 ? 0 : 1;
}
