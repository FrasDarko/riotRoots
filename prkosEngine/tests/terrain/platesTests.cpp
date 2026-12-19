// Checks the plates layer of the terrain generator (plates::build, plates::body, plates::ground) against
// the fingerprints recorded in its fixture.
//
//     terrain_plates_tests [--record] prkosEngine/tests/fixtures/terrain/plates-reference.json
//
// For every layout of the fixture (the seven golden cases and a few with other parameters) and every
// run (a set of options) the three functions are called as the terrain build calls them; the plates
// are written as JSON text and the FNV-1a hash of the text must be the fixture's. The plates read the
// layout and the body's node mask: the fixture carries a fingerprint of both, so that a difference
// upstream is reported as such. The outlines of the body's openings (`voids`) are inputs stored in the
// fixture. `--record` writes the fingerprints computed now into the fixture (fixture.hpp).
#include "fixture.hpp"

#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/jsFormat.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/plates.hpp"
#include "prkos/procgen/terrain/trace.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace prkos::terrain;
using terrainTest::json;

namespace {
// The open space of the runs with `open`: the bands and the disc the fixture's `open` member names.
bool openAt(double x, double y) {
    return (x > 300 && x < 420) || (x > 900 && x < 1010) || (x > 1500 && x < 1580) ||
           (x - 700) * (x - 700) + (y - 330) * (y - 330) < 8100;
}
double r3(double v) {
    return jsm::round(v * 1000) / 1000;
}
std::array<double, 2> pair(const json& v) {
    return {v.at(0).get<double>(), v.at(1).get<double>()};
}

layout::Params readParams(const json& params) {
    layout::Params p;
    const std::pair<const char*, double layout::Params::*> members[] = {
        {"seed", &layout::Params::seed},           {"width", &layout::Params::width},
        {"height", &layout::Params::height},       {"ground", &layout::Params::ground},
        {"capThick", &layout::Params::capThick},   {"capPlates", &layout::Params::capPlates},
        {"flowAngle", &layout::Params::flowAngle}, {"rubble", &layout::Params::rubble},
        {"terrace", &layout::Params::terrace},
    };
    for (const auto& item : params.items()) {
        const auto member = std::find_if(std::begin(members), std::end(members),
                                         [&](const auto& m) { return item.key() == m.first; });
        if (member == std::end(members)) {
            throw std::runtime_error("parameter '" + item.key() + "' is not known to platesTests.cpp");
        }
        p.*(member->second) = item.value().get<double>();
    }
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

// The layout summary of the golden tests (slabs, cavities, blocks, galleries, openings and a grid of
// region codes), as JSON text.
std::string layoutSummary(const layout::Layout& L) {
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
    return out.text();
}

// The body's node mask as terrain::build makes it: front rock below the cap band, after a
// morphological opening (a node stays only if it belongs to a solid 2 x 2 block).
std::vector<std::uint8_t> bodyMask(const trace::Field& F) {
    const std::size_t nx = static_cast<std::size_t>(F.nx), ny = static_cast<std::size_t>(F.ny);
    std::vector<std::uint8_t> m(F.val.size()), o(F.val.size());
    for (std::size_t k = 0; k < F.val.size(); k++) {
        m[k] = (F.val[k] & trace::CODE_MASK) == static_cast<int>(layout::Region::Front) &&
               !(F.val[k] & trace::CAP);
    }
    for (std::size_t j = 0; j + 1 < ny; j++) {
        for (std::size_t i = 0; i + 1 < nx; i++) {
            const std::size_t k = j * nx + i;
            if (m[k] && m[k + 1] && m[k + nx] && m[k + nx + 1]) {
                o[k] = o[k + 1] = o[k + nx] = o[k + nx + 1] = 1;
            }
        }
    }
    return o;
}

// The plates as JSON text: members in the order kind, z, depth, relief, ring, normal, topY, surf, sortZ?,
// shear?, holes?.
std::string platesJson(const std::vector<Plate>& list) {
    JsonWriter out;
    out.beginArray();
    for (const Plate& p : list) {
        out.beginObject();
        out.key("kind").string(name(p.kind));
        out.key("z").number(p.z);
        out.key("depth").number(p.depth);
        out.key("relief").number(p.relief);
        out.key("ring").numbers(p.ring);
        out.key("normal").beginArray().number(p.normal[0]).number(p.normal[1]).number(p.normal[2]).endArray();
        out.key("topY").number(p.topY);
        out.key("surf").number(p.surf);
        if (p.sortZ) {
            out.key("sortZ").number(*p.sortZ);
        }
        if (p.shear) {
            const auto& s = *p.shear;
            out.key("shear").beginArray().number(s[0]).number(s[1]).number(s[2]).number(s[3]).endArray();
        }
        if (!p.holes.empty()) {
            out.key("holes").beginArray();
            for (const Ring& hole : p.holes) {
                out.numbers(hole);
            }
            out.endArray();
        }
        out.endObject();
    }
    out.endArray();
    return out.text();
}

// Decoding of a run's options. A member this test does not know is an error:
// the fixture and the test must not drift apart silently.
[[noreturn]] void unknown(const std::string& where, const std::string& key) {
    throw std::runtime_error("option '" + where + "." + key + "' is not known to platesTests.cpp");
}
plates::BuildOptions buildOptions(const json& run) {
    plates::BuildOptions o;
    if (run.contains("zBody") && !run.at("zBody").is_null()) {
        o.zBody = run.at("zBody").get<double>();
    }
    if (run.value("open", false)) {
        o.open = openAt;
    }
    o.dTop = run.value("dTop", o.dTop);
    o.py = run.value("py", o.py);
    const json bedsOptions = run.value("beds", json::object());
    for (const auto& item : bedsOptions.items()) {
        if (item.key() == "under") {
            o.beds.under = item.value().get<bool>();
        } else if (item.key() == "cracks") {
            o.beds.cracks = pair(item.value());
        } else {
            unknown("beds", item.key());
        }
    }
    const json platesOptions = run.value("plates", json::object());
    for (const auto& item : platesOptions.items()) {
        if (item.key() == "course" && item.value().is_null()) {
            o.plates.course.reset();
        } else {
            unknown("plates", item.key());
        }
    }
    return o;
}
plates::BodyPlatesTable bodyStyle(const json& run) {
    plates::BodyPlatesTable s = plates::BODY_PLATES;
    const json bodyStyleOptions = run.value("bodyStyle", json::object());
    for (const auto& item : bodyStyleOptions.items()) {
        const std::string& key = item.key();
        if (key == "share") {
            s.share = item.value().get<double>();
        } else if (key == "len") {
            s.len = pair(item.value());
        } else if (key == "overlap") {
            s.overlap = item.value().get<double>();
        } else if (key == "minArea") {
            s.minArea = item.value().get<double>();
        } else if (key == "stack") {
            s.stack = item.value().get<double>();
        } else {
            unknown("bodyStyle", key);
        }
    }
    return s;
}
plates::GroundTable groundStyle(const json& run) {
    plates::GroundTable s = plates::GROUND;
    const json groundStyleOptions = run.value("groundStyle", json::object());
    for (const auto& item : groundStyleOptions.items()) {
        const std::string& key = item.key();
        if (key == "top") {
            s.top = item.value().get<double>();
        } else if (key == "len") {
            s.len = pair(item.value());
        } else if (key == "slant") {
            s.slant = item.value().get<double>();
        } else if (key == "rough") {
            s.rough = item.value().get<double>();
        } else if (key == "sort") {
            s.sort = item.value().get<double>();
        } else if (key == "relief") {
            s.relief = item.value().get<double>();
        } else {
            unknown("groundStyle", key);
        }
    }
    return s;
}

// Compare the plates of one call with the fixture's fingerprint. When the fixture carries the text
// (the first run), show where the two texts part. Recording stores the fingerprint (and the text).
bool compare(const std::string& label, const std::vector<Plate>& list, json& expected, json* text) {
    const std::string mine = platesJson(list), hash = fnv1aHex(mine);
    if (terrainTest::recording) {
        expected["hash"] = hash;
        expected["count"] = list.size();
        if (text) {
            *text = mine;
        }
        return true;
    }
    const std::string wantHash = expected.at("hash").get<std::string>();
    const std::size_t wantCount = expected.at("count").get<std::size_t>();
    if (hash == wantHash && list.size() == wantCount) {
        return true;
    }
    std::cout << "  FAIL  " << label << ": " << list.size() << " plates " << hash << ", fixture " << wantCount
              << " plates " << wantHash << '\n';
    if (text) {
        const std::string want = text->get<std::string>();
        std::size_t at = 0;
        while (at < mine.size() && at < want.size() && mine[at] == want[at]) {
            at++;
        }
        const std::size_t from = at > 60 ? at - 60 : 0;
        const auto plateNo = std::count(mine.begin(), mine.begin() + static_cast<std::ptrdiff_t>(at), '{');
        std::cout << "        first difference at character " << at << " (plate " << plateNo - 1 << ")\n"
                  << "        got       ..." << mine.substr(from, 120) << "\n"
                  << "        fixture   ..." << want.substr(from, 120) << '\n';
    }
    return false;
}
} // namespace

int main(int argc, char** argv) {
    terrainTest::takeRecordFlag(argc, argv);
    if (argc != 2) {
        std::cerr << "usage: terrain_plates_tests [--record] <plates-reference.json>\n";
        return 2;
    }
    json ref = terrainTest::readFixture(argv[1]);
    int failures = 0, runs = 0, upstream = 0;
    for (json& lay : ref.at("layouts")) {
        const std::string layoutName = lay.at("name").get<std::string>();
        const layout::Layout L = layout::generate(readCurves(lay.at("curves")), readParams(lay.at("params")));
        const trace::Field F = trace::sampleField(L, {.grid = 2, .coarse = 6, .capBand = layout::CAP_BAND});
        const std::vector<std::uint8_t> mask = bodyMask(F);
        std::string maskText(mask.size(), '0');
        for (std::size_t k = 0; k < mask.size(); k++) {
            maskText[k] = mask[k] ? '1' : '0';
        }
        if (terrainTest::recording) {
            lay["layoutHash"] = fnv1aHex(layoutSummary(L));
            lay["maskHash"] = fnv1aHex(maskText);
        }
        const bool sameLayout = fnv1aHex(layoutSummary(L)) == lay.at("layoutHash").get<std::string>();
        const bool sameMask = fnv1aHex(maskText) == lay.at("maskHash").get<std::string>();
        if (!sameLayout || !sameMask) {
            upstream++;
            std::cout << layoutName << ": UPSTREAM the " << (sameLayout ? "body mask (trace)" : "layout")
                      << " differs from the fixture; the plates cannot match\n";
        }
        const Rings voids = lay.at("voids").get<Rings>();

        for (json& run : lay.at("runs")) {
            const json& options = run.at("options");
            const std::string label = layoutName + " / " + options.at("name").get<std::string>();
            json* text = run.contains("json") ? &run.at("json") : nullptr;
            runs++;

            std::vector<Plate> built = plates::build(L, buildOptions(options));

            plates::BodyOptions bo;
            bo.mask = mask;
            bo.nx = F.nx;
            bo.ny = F.ny;
            bo.g = F.g;
            bo.y0 = F.y0;
            bo.voids = voids;
            bo.plates = built;
            plates::GroundOptions go;
            if (options.contains("zBody") && !options.at("zBody").is_null()) {
                bo.zBody = go.zBody = options.at("zBody").get<double>();
            }
            bo.py = go.py = options.value("py", bo.py);
            bo.style = bodyStyle(options);
            go.style = groundStyle(options);
            const std::vector<Plate> flakes = plates::body(L, bo).plates;
            const std::vector<Plate> strip = plates::ground(L, go);

            const bool okBuild =
                compare(label + " build", built, run.at("build"), text ? &text->at("build") : nullptr);
            const bool okBody =
                compare(label + " body", flakes, run.at("body"), text ? &text->at("body") : nullptr);
            const bool okGround =
                compare(label + " ground", strip, run.at("ground"), text ? &text->at("ground") : nullptr);
            if (okBuild && okBody && okGround) {
                std::cout << "  ok    " << label << ": " << built.size() << " + " << flakes.size() << " + "
                          << strip.size() << " plates\n";
            } else {
                failures++;
            }
        }
    }
    if (failures || upstream) {
        std::cerr << failures << " of " << runs << " run(s) differ from the fixture";
        if (upstream) {
            std::cerr << "; " << upstream << " layout(s) differ upstream of the plates";
        }
        std::cerr << '\n';
        return 1;
    }
    if (terrainTest::recording) {
        terrainTest::writeFixture(argv[1], ref);
        std::cout << "plates: " << runs << " runs recorded\n";
        return 0;
    }
    std::cout << "plates: " << runs << " runs identical to the fixture\n";
    return 0;
}
