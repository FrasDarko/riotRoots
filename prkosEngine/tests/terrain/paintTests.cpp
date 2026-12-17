// Checks the terrain painter (prkosEngine/procgen/terrainPaint).
//
//     terrain_paint_tests [--record] prkosEngine/tests/fixtures/terrain assets/materials/terrain/gen
//
// Part 1, the material: the colour rule, the automatic colours and the baked textures against the
// values recorded in paint-reference.json. Everything must match bit for bit. The inputs of the samples
// are not stored: they are drawn from a trivial generator (Inputs) in a fixed order, so a change of
// that generator or of the order changes every sample and needs the fixture recorded again. `--record`
// writes the values computed now into the fixture (fixture.hpp); part 2 has no recorded values.
//
// Part 2, the painter (golden case reference_s37, the pack's material with baked textures): the same
// request gives the same bytes (again, with a used context, from several threads at once), a picture
// painted as tiles equals the picture painted in one piece, the alpha agrees with the description
// (opaque well inside the collision outline, transparent in the open air above the terrain and through
// the see-through holes of the body), the three modes give plausible pictures, the tile's surface lit
// again with the scene's shading constants gives its picture (as terrain.frag of prkos/render lights it),
// and one line of timings. A gallery its floor curve makes a dark cave (layout::CurveParams::dark) is
// painted darker inside, the rock away from it as it was, and its surface lit again gives its picture too.
#include "fixture.hpp"

#include "prkos/procgen/terrainPaint/material.hpp"
#include "prkos/procgen/terrainPaint/painter.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"
#include "prkos/procgen/terrain/scene.hpp"

#include "prkos/procgen/terrain/jsMath.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

using namespace prkos::terrain;
using terrainTest::json;
using terrainTest::recording;
using namespace prkos::terrain::paint;

namespace {
int failures = 0;
void fail(const std::string& what) {
    if (++failures <= 40) {
        std::cerr << "FAIL " << what << '\n';
    }
}
bool same(double a, double b) {
    return std::memcmp(&a, &b, sizeof a) == 0 || (a == 0 && b == 0); // JSON cannot carry -0
}
/// Compare a value with the fixture's; recording stores it there.
bool expect(double actual, json& expected, const std::string& what) {
    if (recording) {
        expected = actual;
        return true;
    }
    const double want = expected.get<double>();
    if (same(actual, want)) {
        return true;
    }
    std::ostringstream text;
    text.precision(17);
    text << what << ": got " << actual << ", fixture " << want;
    fail(text.str());
    return false;
}
template <class Values> void expectAll(const Values& actual, json& expected, const std::string& what) {
    if (recording) {
        expected = json::array();
        for (const double v : actual) {
            expected.push_back(v);
        }
        return;
    }
    if (actual.size() != expected.size()) {
        fail(what + ": " + std::to_string(actual.size()) + " values, fixture " +
             std::to_string(expected.size()));
        return;
    }
    int reported = 0;
    for (size_t i = 0; i < actual.size(); i++) {
        if (!expect(actual[i], expected[i], what + "[" + std::to_string(i) + "]") && ++reported >= 4) {
            return; // the first few differences of a batch are enough to locate it
        }
    }
}
std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

// 32-bit FNV-1a over raw bytes, as eight hex digits (the fixture hashes typed arrays this way).
std::string fnv(const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::uint32_t h = 0x811c9dc5u;
    for (size_t i = 0; i < size; i++) {
        h ^= bytes[i];
        h *= 0x01000193u;
    }
    char text[9];
    std::snprintf(text, sizeof text, "%08x", h);
    return text;
}
template <class T> std::string fnv(const std::vector<T>& values) {
    return fnv(values.data(), values.size() * sizeof(T));
}

// The generator of the test inputs (a linear congruential generator: the fixture depends on it).
struct Inputs {
    std::uint32_t state = 1;
    double next() {
        state = static_cast<std::uint32_t>(jsm::imul(static_cast<std::int32_t>(state), 1103515245)) + 12345u;
        return state / 4294967296.0;
    }
    int pick(size_t n) {
        return static_cast<int>(std::floor(next() * static_cast<double>(n)));
    }
};
struct Point {
    int kind, face, level;
    double wx, wy, angle;
};
Point drawPoint(Inputs& in, const Material& mat, const std::vector<double>& angles) {
    Point p{};
    p.kind = in.pick(7); // 0 = the neutral part, 6 = unknown: the body
    p.face = in.pick(5); // 4 = unknown: the front face
    p.wx = (in.next() - 0.5) * 4000;
    p.wy = (in.next() - 0.5) * 2000;
    const size_t a = static_cast<size_t>(in.pick(angles.size() + 1));
    p.angle = a < angles.size() ? angles[a] : (in.next() - 0.5) * 6;
    p.level = !mat.mips.empty() ? in.pick(mat.mips.size()) : 0;
    return p;
}
std::vector<double> facetBatch(const Material& mat, std::uint32_t seed, int count,
                               const std::vector<double>& angles) {
    Inputs in{seed};
    MaterialState state;
    std::vector<double> res;
    for (int i = 0; i < count; i++) {
        const Point p = drawPoint(in, mat, angles);
        const double nx = (in.next() - 0.5) * 1.2, ny = (in.next() - 0.5) * 1.2, nz = 0.2 + 0.8 * in.next();
        double n[3] = {nx, ny, nz};
        facetNormal(mat, state, n, p.kind, p.face, p.wx, p.wy, p.angle, p.level);
        res.insert(res.end(), {n[0], n[1], n[2], state.fv});
        state.fv = 1;
    }
    return res;
}
std::vector<double> colourBatch(const Material& mat, std::uint32_t seed, int count,
                                const std::vector<double>& angles) {
    Inputs in{seed};
    MaterialState state;
    std::vector<double> res;
    res.reserve(static_cast<size_t>(count) * 4);
    Colour col{};
    for (int i = 0; i < count; i++) {
        const Point p = drawPoint(in, mat, angles);
        const bool usual = in.next() < 0.9;
        const double v = usual ? in.next() * 1.3 : in.next() * 1.7 - 0.2;
        const bool hasAo = in.next() < 0.85;
        const double ao = 0.3 + 0.7 * in.next();
        const bool hasTop = in.next() < 0.5;
        const double dTop = in.next() * 120;
        const bool hasLight = in.next() < 0.7;
        const double l0 = 0.7 + 0.6 * in.next(), l1 = 0.7 + 0.6 * in.next(), l2 = 0.7 + 0.6 * in.next();
        const Colour light{l0, l1, l2};
        const bool hasGrey = in.next() < 0.3;
        const double grey = in.next();
        if (in.next() < 0.5) { // the facets first, as the painter does: their value goes into the colour
            const double nx = (in.next() - 0.5) * 1.2, ny = (in.next() - 0.5) * 1.2,
                         nz = 0.2 + 0.8 * in.next();
            double n[3] = {nx, ny, nz};
            facetNormal(mat, state, n, p.kind, p.face, p.wx, p.wy, p.angle, p.level);
        }
        colour(mat, state, col, v, p.kind, p.face, p.wx, p.wy, p.angle, p.level, hasAo ? ao : 1.0,
               hasTop ? dTop : -1.0, hasLight ? &light : nullptr, hasGrey ? grey : 0.0);
        res.insert(res.end(), {col[0], col[1], col[2], state.v});
    }
    return res;
}

// Recording stores the computed values in `ref`.
void checkMaterial(json& ref, const std::string& materialDir) {
    // ---- baked textures
    std::vector<Texture> textures;
    for (auto& t : ref.at("textures")) {
        const int size = t.at("size").get<int>();
        const double seed = t.at("seed").get<double>();
        if (t.at("kind") == "detail") {
            textures.push_back(bakeDetail(size, seed));
        } else {
            textures.push_back(bakeFacets(size, seed, t.at("cells").get<std::array<int, 2>>()));
        }
        if (recording) {
            t["hash"] = fnv(textures.back().rgba);
        } else if (fnv(textures.back().rgba) != t.at("hash").get<std::string>()) {
            fail("baked texture " + t.dump() + ": hash " + fnv(textures.back().rgba));
        }
    }
    // ---- materials
    const std::string genText = readText(materialDir + "/material.jsonc");
    const auto angles = ref.at("angles").get<std::vector<double>>();
    const auto scales = ref.at("scales").get<std::vector<double>>();
    std::vector<Colour> lights = ref.at("lights").get<std::vector<Colour>>();
    lights.push_back(STAIN_TINT);
    lights.push_back(CAVITY_TINT);
    std::uint32_t index = 0;
    size_t colours = 0;
    for (auto& spec : ref.at("materials")) {
        const std::string name = spec.at("name").get<std::string>();
        const Descriptor desc = parseDescriptor(
            spec.at("descriptor").is_null() ? genText : spec.at("descriptor").get<std::string>());
        const int detail = spec.at("detail").get<int>(), facets = spec.at("facets").get<int>();
        const Material mat = compile(desc, detail >= 0 ? &textures[static_cast<size_t>(detail)] : nullptr,
                                     facets >= 0 ? &textures[static_cast<size_t>(facets)] : nullptr);
        auto& c = spec.at("compiled");
        if (recording) {
            c["lut"] = fnv(mat.lut);
        } else if (fnv(mat.lut) != c.at("lut").get<std::string>()) {
            fail(name + ": ramp lookup table hash " + fnv(mat.lut));
        }
        expectAll(std::vector<double>(mat.lut.begin() + 300, mat.lut.begin() + 330), c.at("lutHead"),
                  name + ": lut");
        expectAll(mat.stone, c.at("stone"), name + ": stone");
        expectAll(std::array<double, 3>{mat.stoneTurn.angle, mat.stoneTurn.chroma, mat.stoneTurn.warm},
                  c.at("stoneTurn"), name + ": stoneTurn");
        expectAll(mat.stainTint, c.at("stainTint"), name + ": stainTint");
        expectAll(mat.cavityTint, c.at("cavityTint"), name + ": cavityTint");
        expectAll(mat.satDust, c.at("satDust"), name + ": satDust");
        expectAll(mat.stainFade, c.at("stainFade"), name + ": stainFade");
        expectAll(
            std::array<double, 5>{mat.dripAmount, mat.dripLen, mat.dripScale, mat.dripStretch, mat.dripCover},
            c.at("drips"), name + ": drips");
        expect(mat.streakAngle, c.at("streakAngle"), name + ": streakAngle");
        const auto checkChain = [&](const std::vector<MipLevel>& chain, json& want, const char* what) {
            if (recording) {
                want = json::array();
                for (const MipLevel& level : chain) {
                    want.push_back(json::array({level.w, level.h, fnv(level.px)}));
                }
                return;
            }
            if (chain.size() != want.size()) {
                fail(name + ": " + what + " has " + std::to_string(chain.size()) + " levels, fixture " +
                     std::to_string(want.size()));
                return;
            }
            for (size_t i = 0; i < chain.size(); i++) {
                if (chain[i].w != want[i][0].get<int>() || chain[i].h != want[i][1].get<int>() ||
                    fnv(chain[i].px) != want[i][2].get<std::string>()) {
                    fail(name + ": " + what + " level " + std::to_string(i) + " differs");
                }
            }
        };
        checkChain(mat.mips, c.at("mips"), "detail mip chain");
        checkChain(mat.fmips, c.at("fmips"), "facet mip chain");
        std::vector<double> levels;
        for (const double s : scales) {
            levels.push_back(mipLevel(mat, s));
        }
        expectAll(levels, c.at("mipLevels"), name + ": mipLevel");
        // automatic colours: the lights of the scene turned to this stone
        std::vector<double> turned;
        for (const Colour& light : lights) {
            for (const bool reflected : {false, true}) {
                const Colour h = harmonize(mat, light, reflected);
                turned.insert(turned.end(), h.begin(), h.end());
            }
        }
        if (recording) { // one colour per light and reflection
            json& harmonized = spec["harmonize"] = json::array();
            for (size_t i = 0; i + 2 < turned.size(); i += 3) {
                harmonized.push_back(json::array({turned[i], turned[i + 1], turned[i + 2]}));
            }
        } else {
            json wantTurned = json::array();
            for (const auto& h : spec.at("harmonize")) {
                for (const auto& x : h) {
                    wantTurned.push_back(x);
                }
            }
            expectAll(turned, wantTurned, name + ": harmonize");
        }
        // texture samples
        {
            Inputs in{1000 + index};
            std::vector<double> got;
            for (int i = 0; i < 40; i++) {
                const std::vector<MipLevel>& chain = in.pick(2) ? mat.fmips : mat.mips;
                const double u = (in.next() - 0.5) * 20, v = (in.next() - 0.5) * 20;
                if (chain.empty()) {
                    continue;
                }
                const auto s = sample(chain[static_cast<size_t>(in.pick(chain.size()))], u, v);
                got.insert(got.end(), s.begin(), s.end());
            }
            expectAll(got, spec.at("samples"), name + ": sample");
        }
        expectAll(facetBatch(mat, 2000 + index, 60, angles), spec.at("facetNormal"),
                  name + ": facetNormal (n, value)");
        json& wantColour = spec.at("colour");
        const int colourCount = static_cast<int>(wantColour.size() / 4);
        expectAll(colourBatch(mat, 3000 + index, colourCount, angles), wantColour,
                  name + ": colour (r, g, b, v')");
        colours += static_cast<size_t>(colourCount);
        const std::vector<double> batch = colourBatch(mat, 4000 + index, 20000, angles);
        if (recording) {
            spec["colourHash"] = fnv(batch);
        } else if (fnv(batch) != spec.at("colourHash").get<std::string>()) {
            fail(name + ": hash of 20000 colours " + fnv(batch) + ", fixture " +
                 spec.at("colourHash").get<std::string>());
        }
        colours += batch.size() / 4;
        index++;
    }
    std::cout << "material: " << index << " materials, " << textures.size() << " baked textures, " << colours
              << " colours " << (recording ? "recorded" : "compared with the fixture") << '\n';

    // ---- descriptor errors name the field
    const auto rejects = [](const char* text, const char* mention) {
        try {
            parseDescriptor(text);
            fail(std::string("parseDescriptor accepted ") + text);
        } catch (const MaterialError& error) {
            if (std::string(error.what()).find(mention) == std::string::npos) {
                fail(std::string("error for ") + text + " does not mention " + mention + ": " + error.what());
            }
        }
    };
    rejects("[1, 2]", "object");
    rejects("{ \"format\": \"rock-skin\" }", "format");
    rejects("{ \"ramp\": [[0, \"#000000\"], [1, \"red\"]] }", "ramp[1][1]");
    rejects("{ \"parts\": { \"body\": { \"value\": \"bright\" } } }", "parts.body.value");
    rejects("{ \"warmth\": { \"red\": [1, 2] } }", "warmth.red");
    rejects("{ \"detail\": { \"unitsPerTile\": 0 } }", "detail.unitsPerTile");
    rejects("{ \"stains\": { \"fade\": [1, 1] } }", "stains.fade");
    rejects("{ \"detail\": { \"facets\": { \"image\": 3 } } }", "detail.facets.image");
    rejects("{ \"name\": \"x\", }, 5", "JSON");
    // comments, trailing commas and nulls are fine
    try {
        const Descriptor d = parseDescriptor(
            "// header\n{ /* block */ \"name\": \"a // b\", \"stains\": { \"tint\": null, },\n"
            "  \"ramp\": [[0, \"#000000\"], [1.3, \"#ffffff\"],], }\n");
        if (d.name != "a // b" || d.ramp.size() != 2 || d.stains.tint || d.parts.body.value != 0.92) {
            fail("parseDescriptor: comments / defaults");
        }
    } catch (const MaterialError& error) {
        fail(std::string("parseDescriptor rejected JSONC: ") + error.what());
    }
    try {
        Texture odd{12, 8, std::vector<std::uint8_t>(12 * 8 * 4)};
        compile(Descriptor{}, &odd, nullptr);
        fail("compile accepted a 12 x 8 texture");
    } catch (const MaterialError&) {
    }
}

// ---- part 2: the painter ----------------------------------------------------------------------------------

Image paint(const PreparedScene& scene, double x, double y, double w, double h, double scale,
            Mode mode = Mode::Material) {
    TileRequest request;
    request.worldX = x;
    request.worldY = y;
    request.worldWidth = w;
    request.worldHeight = h;
    request.pixelsPerUnit = scale;
    request.mode = mode;
    return paintTile(scene, request);
}
// The colour of pixel `i` lit from its surface: the formula of terrain.frag in prkos/render (without lamps).
std::array<double, 3> relight(const Surface& surface, const Shading& k, size_t i) {
    const std::uint16_t* g = surface.geometry.data() + i * 4;
    const std::uint8_t *l = surface.light.data() + i * 4, *m = surface.material.data() + i * 4;
    const double ou = g[0] / 32767.5 - 1, ov = g[1] / 32767.5 - 1, oz = 1 - std::abs(ou) - std::abs(ov);
    const double fold = std::max(-oz, 0.0), ox = ou + (ou >= 0 ? -fold : fold),
                 oy = ov + (ov >= 0 ? -fold : fold);
    const double length = std::sqrt(ox * ox + oy * oy + oz * oz);
    const double nx = ox / length, ny = oy / length, nz = oz / length;
    const double factor = g[3] / 16384.0, oc = l[0] / 255.0, s = l[1] / 255.0, hole = l[2] / 255.0;
    const auto [lx, ly, lz] = k.light;
    const double lxy = std::hypot(lx, ly) != 0 ? std::hypot(lx, ly) : 1;
    double dl = std::max(0.0, nx * lx + ny * ly + nz * lz);
    if (k.toonSteps != 0) {
        const double x = dl * k.toonSteps, f = std::floor(x),
                     t = std::clamp((x - f - 0.5 + k.toonSoft / 2) / k.toonSoft, 0.0, 1.0);
        dl = (f + t * t * (3 - 2 * t)) / k.toonSteps;
    }
    const double bv = ny > 0 ? k.bounce * ny * oc : 0;
    const double rv = k.skyRim * oc * std::max(0.0, -(nx * lx + ny * ly) / lxy) *
                      std::pow(std::max(0.0, 1 - nz), k.skyRimPower);
    const double up = 1 - k.holeUp + k.holeUp * std::max(0.0, -ny), hv = k.holeSky * hole * up;
    const double v0 = k.ambient * oc + k.diffuse * dl * (1 - k.shadow * s) * (0.6 + 0.4 * oc) + bv + rv + hv;
    const double v = v0 * factor;
    if (!k.material) {
        return {std::min(255.0, v * 238), std::min(255.0, v * 230), std::min(255.0, v * 218)};
    }
    const double iv = v0 > 1e-4 ? 1 / v0 : 0,
                 ss = (k.ambient * oc * k.sky + rv) * (1 - k.holeAmbient * hole) * iv;
    Colour light;
    for (size_t c = 0; c < 3; c++) {
        light[c] = 1 + bv * iv * (k.bounceColour[c] - 1) + ss * (k.skyColour[c] - 1) +
                   hv * iv * (k.holeColour[c] - 1);
        light[c] += (k.holeColour[c] - light[c]) * std::min(1.0, k.holeCool * hole * up);
    }
    ColourTerms terms;
    terms.warmth = m[0] / 255.0;
    terms.stain = m[1] / 255.0;
    terms.saturation = m[2] / 128.0;
    terms.cavity = std::clamp((1 - oc) / 0.7, 0.0, 1.0) * k.material->cavityAmount;
    MaterialState state;
    Colour out;
    finishColour(*k.material, state, terms, out, v, &light, k.holeGrey * hole);
    const double Y = 0.299 * out[0] + 0.587 * out[1] + 0.114 * out[2], tone = (m[3] - 128) / 254.0;
    for (double& c : out) {
        c = std::clamp(c + Y * tone, 0.0, 255.0);
    }
    return out;
}
// The surface of `picture`: its coverage is the picture's alpha, its normals face the viewer, and lit again
// it gives the picture but for the rounding of its terms.
void checkSurface(const Image& picture, const Surface& surface, const Shading& constants) {
    if (surface.width != picture.width || surface.height != picture.height ||
        surface.geometry.size() != picture.rgba.size() || surface.light.size() != picture.rgba.size()) {
        fail("the surface does not have the picture's size");
        return;
    }
    size_t covered = 0, close = 0, alphaOff = 0;
    double sum = 0, worst = 0;
    for (size_t i = 0; i < picture.rgba.size() / 4; i++) {
        alphaOff += surface.light[i * 4 + 3] != picture.rgba[i * 4 + 3];
        if (picture.rgba[i * 4 + 3] < 255) {
            continue;
        }
        covered++;
        const std::array<double, 3> lit = relight(surface, constants, i);
        double off = 0;
        for (size_t c = 0; c < 3; c++) {
            off = std::max(off, std::abs(std::round(lit[c]) - picture.rgba[i * 4 + c]));
        }
        sum += off;
        worst = std::max(worst, off);
        close += off <= 3;
    }
    std::cout << "surface lit again: " << covered << " pixels, mean difference "
              << sum / std::max<size_t>(1, covered) << ", largest " << worst
              << ", within 3: " << 100.0 * close / std::max<size_t>(1, covered) << "%\n";
    if (alphaOff != 0) {
        fail("the surface's coverage differs from the picture's alpha in " + std::to_string(alphaOff) +
             " pixels");
    }
    if (covered == 0 || sum / covered > 0.6 || close < covered * 995 / 1000) {
        fail("the surface lit again differs from the picture");
    }
}
bool sameImage(const Image& a, const Image& b) {
    return a.width == b.width && a.height == b.height && a.rgba == b.rgba;
}
// Even-odd test of a point against one ring of flat coordinates.
bool insideRing(const Ring& ring, double x, double y) {
    bool in = false;
    const size_t n = ring.size() / 2;
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const double xi = ring[2 * i], yi = ring[2 * i + 1], xj = ring[2 * j], yj = ring[2 * j + 1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi) {
            in = !in;
        }
    }
    return in;
}

// A picture painted as nx x ny tiles of whole pixels against the same picture painted in one piece.
void checkTiles(const PreparedScene& scene, double x, double y, int width, int height, double scale, int nx,
                int ny) {
    const Image whole = paint(scene, x, y, width / scale, height / scale, scale);
    const std::string what =
        "tiles " + std::to_string(nx) + " x " + std::to_string(ny) + " at scale " + std::to_string(scale);
    if (whole.width != width || whole.height != height) {
        fail(what + ": the picture is " + std::to_string(whole.width) + " x " + std::to_string(whole.height));
        return;
    }
    long differing = 0;
    int worst = 0;
    for (int ty = 0; ty < ny; ty++) {
        for (int tx = 0; tx < nx; tx++) {
            const int px0 = width * tx / nx, px1 = width * (tx + 1) / nx, py0 = height * ty / ny,
                      py1 = height * (ty + 1) / ny;
            const Image tile = paint(scene, x + px0 / scale, y + py0 / scale, (px1 - px0) / scale,
                                     (py1 - py0) / scale, scale);
            if (tile.width != px1 - px0 || tile.height != py1 - py0) {
                fail(what + ": a tile is " + std::to_string(tile.width) + " x " +
                     std::to_string(tile.height));
                return;
            }
            for (int row = 0; row < tile.height; row++) {
                const std::uint8_t* t =
                    tile.rgba.data() + static_cast<size_t>(row) * static_cast<size_t>(tile.width) * 4;
                const std::uint8_t* w =
                    whole.rgba.data() +
                    (static_cast<size_t>(py0 + row) * static_cast<size_t>(width) + static_cast<size_t>(px0)) *
                        4;
                for (int i = 0; i < tile.width * 4; i += 4) {
                    int d = 0;
                    for (int c = 0; c < 4; c++) {
                        d = std::max(d, std::abs(t[i + c] - w[i + c]));
                    }
                    differing += d != 0;
                    worst = std::max(worst, d);
                }
            }
        }
    }
    // (scales that are a power of two put every tile on the very same sample positions: no difference at all;
    // at other scales the positions differ in the last bit, which may move a value across a rounding step)
    int exponent = 0;
    const bool exact = std::frexp(scale, &exponent) == 0.5;
    std::cout << "painter: " << width << " x " << height << " px at scale " << scale << " as " << nx << " x "
              << ny << " tiles: " << differing << " pixels differ"
              << (differing ? " by up to " + std::to_string(worst) : std::string()) << '\n';
    const long allowed = exact ? 0 : static_cast<long>(width) * height / 2000;
    if (differing > allowed || worst > (exact ? 0 : 3)) {
        fail(what + ": " + std::to_string(differing) +
             " pixels differ from the picture in one piece, by up to " + std::to_string(worst));
    }
}

// A level over a longer floor, its gallery open at both ends, painted as an open gallery and as a dark cave:
// inside the cave the back wall is darker, away from it nothing changes, and the cave's surface lit again
// gives its picture.
void checkCave(const Material& material) {
    layout::Params p;
    p.seed = 37;
    p.width = 2400;
    p.height = 1080;
    p.ground = 960;
    const std::vector<layout::Curve> curves{{{600, 360}, {1200, 348}, {1800, 360}},
                                            {{240, 888}, {2160, 888}}};
    std::vector<layout::CurveParams> own(2);
    const Description open = build(layout::generate(curves, p, own));
    own[1].dark = 1;
    const Description cave = build(layout::generate(curves, p, own));
    const PreparedScene openScene = prepare(scene::build(open), &material),
                        caveScene = prepare(scene::build(cave), &material);
    const double scale = 0.5, x0 = 0, y0 = 200, w = 2400, h = 800;
    const Image before = paint(openScene, x0, y0, w, h, scale), after = paint(caveScene, x0, y0, w, h, scale);
    double bx0 = INFINITY, by0 = INFINITY, bx1 = -INFINITY, by1 = -INFINITY;
    for (const Ring& r : cave.parts.caves.at(0).rings) {
        for (size_t i = 0; i + 1 < r.size(); i += 2) {
            bx0 = std::min(bx0, r[i]);
            bx1 = std::max(bx1, r[i]);
            by0 = std::min(by0, r[i + 1]);
            by1 = std::max(by1, r[i + 1]);
        }
    }
    size_t inside = 0, darker = 0, away = 0, changed = 0;
    for (int py = 0; py < before.height; py++) {
        for (int px = 0; px < before.width; px++) {
            const size_t i = (size_t(py) * size_t(before.width) + size_t(px)) * 4;
            if (before.rgba[i + 3] < 255) {
                continue;
            }
            const double x = x0 + (px + 0.5) / scale, y = y0 + (py + 0.5) / scale;
            const auto luma = [i](const Image& q) {
                return 0.299 * q.rgba[i] + 0.587 * q.rgba[i + 1] + 0.114 * q.rgba[i + 2];
            };
            bool in = false;
            for (const Ring& r : cave.parts.caves[0].rings) {
                in = in != insideRing(r, x, y);
            }
            if (in) {
                inside++;
                darker += luma(after) < 0.8 * luma(before);
            } else if (x < bx0 - 200 || x > bx1 + 200 || y < by0 - 200 || y > by1 + 200) {
                away++;
                changed += std::memcmp(&before.rgba[i], &after.rgba[i], 4) != 0;
            }
        }
    }
    std::cout << "dark cave: " << darker << " of " << inside << " pixels inside it darker, " << changed
              << " of " << away << " away from it changed\n";
    if (inside == 0 || darker < inside / 3) {
        fail("a dark cave is not painted darker inside");
    }
    if (away == 0 || changed != 0) {
        fail("a dark cave changes the rock away from it");
    }
    TileRequest request;
    request.worldX = x0;
    request.worldY = y0;
    request.worldWidth = w;
    request.worldHeight = h;
    request.pixelsPerUnit = scale;
    request.shadows = false;
    PaintContext context;
    Image plain;
    Surface surface;
    paintTile(caveScene, request, context, plain);
    paintSurface(caveScene, request, context, surface);
    checkSurface(plain, surface, shading(caveScene));
}

void checkPainter(const std::string& fixtures, const std::string& materialDir) {
    const json document = json::parse(readText(fixtures + "/golden/reference_s37.json"));
    const Description terrain = fromJson(document.at("terrain").dump());
    const scene::Scene sceneData = scene::build(terrain, scene::Options{});
    const Descriptor descriptor = parseDescriptor(readText(materialDir + "/material.jsonc"));
    const Texture detail = bakeDetail(256), facets = bakeFacets(256);
    const Material material = compile(descriptor, &detail, &facets);
    const PreparedScene scene = prepare(sceneData, &material);
    const double W = terrain.world.width, H = terrain.world.height;

    // -- the same request gives the same bytes
    const Image first = paint(scene, 256, 0, 512, 512, 1);
    if (first.width != 512 || first.height != 512 || first.rgba.size() != 512u * 512u * 4u) {
        fail("a 512 x 512 unit tile at scale 1 is " + std::to_string(first.width) + " x " +
             std::to_string(first.height));
    }
    if (!sameImage(first, paint(scene, 256, 0, 512, 512, 1))) {
        fail("painting the same tile twice gives different pictures");
    }
    {
        PaintContext context; // a context that painted something else before
        Image other, again;
        TileRequest request;
        request.worldX = 700;
        request.worldY = 100;
        request.worldWidth = 200;
        request.worldHeight = 150;
        request.pixelsPerUnit = 2.5;
        request.mode = Mode::Clay;
        paintTile(scene, request, context, other);
        request = TileRequest{256, 0, 512, 512, 1};
        paintTile(scene, request, context, again);
        if (!sameImage(first, again)) {
            fail("a used context changes the picture");
        }
        if (!sameImage(first, paintTile(sceneData, material, request))) {
            fail("paintTile(scene, material, request) differs from the prepared scene");
        }
        // -- without cast shadows the picture loses its shadows and nothing else
        TileRequest unshadowed = request;
        unshadowed.shadows = false;
        Image plain;
        paintTile(scene, unshadowed, context, plain);
        size_t lighter = 0, alphaOff = 0;
        for (size_t i = 0; i < plain.rgba.size(); i += 4) {
            const auto luma = [i](const Image& p) {
                return 0.299 * p.rgba[i] + 0.587 * p.rgba[i + 1] + 0.114 * p.rgba[i + 2];
            };
            lighter += luma(plain) > luma(first) + 8;
            alphaOff += plain.rgba[i + 3] != first.rgba[i + 3];
        }
        if (alphaOff != 0 || lighter < plain.rgba.size() / 4 / 100) {
            fail("a picture without cast shadows is not the picture lit where the shadows were");
        }
        // -- the surface (no cast shadows), lit again with the scene's shading constants, gives that picture
        Surface surface;
        paintSurface(scene, request, context, surface);
        checkSurface(plain, surface, shading(scene));
    }
    {
        std::vector<Image> pictures(4);
        std::vector<std::thread> threads;
        for (Image& picture : pictures) {
            threads.emplace_back([&scene, &picture] { picture = paint(scene, 256, 0, 512, 512, 1); });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
        for (const Image& picture : pictures) {
            if (!sameImage(first, picture)) {
                fail("painting from several threads at once changes the picture");
                break;
            }
        }
    }
    for (const double bad : {0.0, -1.0, std::nan("")}) {
        try {
            paint(scene, 0, 0, 100, 100, bad);
            fail("paintTile accepted the scale " + std::to_string(bad));
        } catch (const std::invalid_argument&) {
        }
    }

    // -- tiles are independent of each other
    checkTiles(scene, 300, 40, 384, 320, 1, 2, 2);
    checkTiles(scene, 500, 120, 420, 300, 2, 3, 2);
    checkTiles(scene, 0, 0, static_cast<int>(W), static_cast<int>(H), 1, 2, 2);
    checkTiles(scene, 0, 0, static_cast<int>(W * 0.5), static_cast<int>(H * 0.5), 0.5, 4, 2);
    checkTiles(scene, 100, 20, 600, 400, 0.906, 3, 3);
    checkTiles(scene, 640, 180, 300, 240, 3.3, 2, 2);

    // -- the alpha agrees with the description (the whole world at scale 1: pixel (x, y) = world (x + .5, y +
    // .5))
    const Image world = paint(scene, 0, 0, W, H, 1);
    const auto alpha = [&world](double x, double y) {
        const int px = std::clamp(static_cast<int>(x), 0, world.width - 1),
                  py = std::clamp(static_cast<int>(y), 0, world.height - 1);
        return world
            .rgba[(static_cast<size_t>(py) * static_cast<size_t>(world.width) + static_cast<size_t>(px)) * 4 +
                  3];
    };
    const Collider collider(terrain);
    long deep = 0, deepOpaque = 0, air = 0, airClear = 0;
    std::string firstHole;
    std::vector<std::array<double, 4>>
        holeBoxes; // the holes of the body with their tunnels, 3 units to spare
    for (const Hole& hole : terrain.parts.body.holes) {
        std::array<double, 4> box{1e300, 1e300, -1e300, -1e300};
        const auto grow = [&box](const Ring& ring) {
            for (size_t i = 0; i < ring.size(); i += 2) {
                box = {std::min(box[0], ring[i] - 3), std::min(box[1], ring[i + 1] - 3),
                       std::max(box[2], ring[i] + 3), std::max(box[3], ring[i + 1] + 3)};
            }
        };
        grow(hole.ring);
        if (hole.rim) {
            for (const RimStep& step : *hole.rim) {
                grow(step.ring);
            }
        }
        box[1] -= terrain.parts.body.depth * terrain.projection.py;
        holeBoxes.push_back(box);
    }
    std::vector<double> top(static_cast<size_t>(W) + 1, H); // the highest solid point of each column
    for (int x = 0; x <= static_cast<int>(W); x++) {
        for (double y = 0; y < H; y += 1) {
            if (collider.solid(x + 0.5, y + 0.5)) {
                top[static_cast<size_t>(x)] = y;
                break;
            }
        }
    }
    for (double y = 6.5; y < H - 6; y += 5) {
        for (double x = 14.5; x < W - 14; x += 5) {
            // well inside the rock: solid, and so is everything 10 units around (the solid ground below the
            // ground line is collision only: nothing is painted there)
            bool solid = y + 10 < terrain.world.ground;
            for (const std::array<double, 4>& box :
                 holeBoxes) { // (the collision counts tafoni as solid rock)
                solid = solid && !(x > box[0] && x < box[2] && y > box[1] && y < box[3]);
            }
            for (int k = 0; k < 9 && solid; k++) {
                solid = collider.solid(x + (k % 3 - 1) * 10, y + (k / 3 - 1) * 10);
            }
            if (solid) {
                deep++;
                deepOpaque += alpha(x, y) == 255;
                if (alpha(x, y) != 255) {
                    firstHole += " (" + std::to_string(static_cast<int>(x)) + ", " +
                                 std::to_string(static_cast<int>(y)) + "): " + std::to_string(alpha(x, y));
                }
            }
            // the open air: more than 45 units above the highest rock of the columns 45 units around
            double highest = H;
            for (int column = static_cast<int>(x) - 45; column <= static_cast<int>(x) + 45; column++) {
                highest =
                    std::min(highest, top[static_cast<size_t>(std::clamp(column, 0, static_cast<int>(W)))]);
            }
            if (y < highest - 45) {
                air++;
                airClear += alpha(x, y) == 0;
            }
        }
    }
    // (not every one: the collision outline also closes the slits between the talus blocks, the foot of the
    // body and the ground strip, where the picture shows the background)
    if (deep < 500 || deepOpaque * 1000 < deep * 998) {
        fail("alpha inside the rock: " + std::to_string(deepOpaque) + " of " + std::to_string(deep) +
             " points well inside the collision outline are opaque;" + firstHole.substr(0, 200));
    }
    if (air < 500 || airClear != air) {
        fail("alpha above the terrain: " + std::to_string(airClear) + " of " + std::to_string(air) +
             " points in the open air are transparent");
    }
    // the see-through holes of the body: a hole is a tunnel of sections, every outline (the terraces, then
    // the core) cut from its depth to the next one's and drawn moved by the projection x that depth. A point
    // is see-through when its line of sight passes every section at both ends (with 2 units to spare) and no
    // plate can cover it.
    long windows = 0, windowsClear = 0;
    const Body& body = terrain.parts.body;
    const double ppx = terrain.projection.px, ppy = terrain.projection.py;
    for (const Hole& hole : body.holes) {
        if (!hole.through || hole.ring.size() < 6) {
            continue;
        }
        std::vector<const Ring*> outlines;
        std::vector<double> depths{0};
        if (hole.rim) {
            for (const RimStep& step : *hole.rim) {
                outlines.push_back(&step.ring);
                depths.push_back(step.depth);
            }
        }
        outlines.push_back(&hole.ring);
        depths.push_back(body.depth);
        double cx = 0, cy = 0;
        for (size_t i = 0; i < hole.ring.size(); i += 2) {
            cx += hole.ring[i];
            cy += hole.ring[i + 1];
        }
        // (the middle of the core, where the picture shows it at the middle of its section)
        const double middle = (depths[depths.size() - 2] + body.depth) / 2;
        const double sx = cx / static_cast<double>(hole.ring.size() / 2) + ppx * middle;
        const double sy = cy / static_cast<double>(hole.ring.size() / 2) - ppy * middle;
        bool open = true;
        for (size_t section = 0; section < outlines.size() && open; section++) {
            for (int k = 0; k < 10 && open; k++) {
                const double depth = depths[section + static_cast<size_t>(k / 5)];
                const double x = sx + (k % 5 == 1   ? 2
                                       : k % 5 == 2 ? -2
                                                    : 0),
                             y = sy + (k % 5 == 3   ? 2
                                       : k % 5 == 4 ? -2
                                                    : 0);
                open = insideRing(*outlines[section], x - ppx * depth, y + ppy * depth);
            }
        }
        for (const Plate& plate : terrain.parts.plates) {
            double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
            for (size_t i = 0; i < plate.ring.size(); i += 2) {
                x0 = std::min(x0, plate.ring[i]);
                x1 = std::max(x1, plate.ring[i]);
                y0 = std::min(y0, plate.ring[i + 1]);
                y1 = std::max(y1, plate.ring[i + 1]);
            }
            const double reach = plate.depth * (std::abs(ppx) + std::abs(ppy)) + 2;
            open = open && !(sx > x0 - reach && sx < x1 + reach && sy > y0 - reach && sy < y1 + reach);
        }
        if (open) {
            windows++;
            windowsClear += alpha(sx, sy) == 0;
        }
    }
    if (windows < 3 || windowsClear != windows) {
        fail("alpha in the holes: " + std::to_string(windowsClear) + " of " + std::to_string(windows) +
             " see-through holes of the body are transparent");
    }
    // a tile beside the world is empty
    const Image empty = paint(scene, 100, -400, 200, 200, 1);
    if (std::any_of(empty.rgba.begin(), empty.rgba.end(), [](std::uint8_t byte) { return byte != 0; })) {
        fail("a tile above the world is not empty");
    }

    // -- the three modes: the same shape, a picture each (not empty, not flat), the colours of the mode
    const Image clay = paint(scene, 0, 0, W, H, 1, Mode::Clay),
                parts = paint(scene, 0, 0, W, H, 1, Mode::Parts);
    const Image* pictures[3] = {&world, &clay, &parts};
    const char* names[3] = {"material", "clay", "parts"};
    double mean[3][3] = {};
    for (int m = 0; m < 3; m++) {
        const Image& picture = *pictures[m];
        double n = 0, sum = 0, squares = 0;
        for (size_t i = 0; i < picture.rgba.size(); i += 4) {
            if (m > 0 && (picture.rgba[i + 3] == 0) != (world.rgba[i + 3] == 0)) {
                fail(std::string(names[m]) + ": the shape differs from the material mode");
                break;
            }
            if (picture.rgba[i + 3] != 255) {
                continue;
            }
            const double luma =
                0.299 * picture.rgba[i] + 0.587 * picture.rgba[i + 1] + 0.114 * picture.rgba[i + 2];
            n++;
            sum += luma;
            squares += luma * luma;
            for (size_t c = 0; c < 3; c++) {
                mean[m][c] += picture.rgba[i + c];
            }
        }
        const double share = n / (static_cast<double>(picture.width) * picture.height),
                     average = n > 0 ? sum / n : 0;
        const double deviation = n > 0 ? std::sqrt(std::max(0.0, squares / n - average * average)) : 0;
        for (double& channel : mean[m]) {
            channel /= std::max(1.0, n);
        }
        if (share < 0.1 || share > 0.7 || average < 60 || average > 215 || deviation < 12) {
            fail(std::string(names[m]) + ": implausible picture (opaque share " + std::to_string(share) +
                 ", mean luma " + std::to_string(average) + ", deviation " + std::to_string(deviation) + ")");
        }
    }
    if (!(mean[0][0] > mean[0][1] + 15 && mean[0][1] > mean[0][2] + 15)) {
        fail("material mode: the stone of the pack is warm, the picture is not");
    }
    if (std::abs(mean[1][0] - mean[1][2]) > 30) {
        fail("clay mode: the picture is not grey");
    }
    if (sameImage(clay, parts) || sameImage(world, clay)) {
        fail("the modes give the same picture");
    }

    checkCave(material);

    // -- timings (single thread, the fastest of five; information, not a check)
    PaintContext context;
    Image tile;
    const auto fastest = [&](const TileRequest& request) {
        double best = 1e300;
        for (int run = 0; run < 5; run++) {
            const auto begin = std::chrono::steady_clock::now();
            paintTile(scene, request, context, tile);
            best = std::min(
                best,
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
        }
        return best;
    };
    const double one = fastest(TileRequest{256, 0, 512, 512, 1}),
                 two = fastest(TileRequest{256, 128, 256, 256, 2});
    // all cores: every thread paints the same tile with its own context; the time per tile is the time of the
    // whole batch over the number of tiles painted
    const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
    const int rounds = 4;
    const auto begin = std::chrono::steady_clock::now();
    {
        std::vector<std::thread> threads;
        for (unsigned t = 0; t < cores; t++) {
            threads.emplace_back([&scene] {
                PaintContext own;
                Image picture;
                for (int round = 0; round < rounds; round++) {
                    paintTile(scene, TileRequest{256, 0, 512, 512, 1}, own, picture);
                }
            });
        }
        for (std::thread& thread : threads) {
            thread.join();
        }
    }
    const double batch =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    std::cout << "painter: reference_s37, 512 x 512 px tile: " << one << " ms at scale 1 and " << two
              << " ms at scale 2 on one thread; " << batch / (cores * rounds) << " ms per tile at scale 1 on "
              << cores << " threads\n";
}
} // namespace

int main(int argc, char** argv) {
    terrainTest::takeRecordFlag(argc, argv);
    if (argc != 3) {
        std::cerr
            << "usage: terrain_paint_tests [--record] <fixtures/terrain directory> <material directory>\n";
        return 2;
    }
    const std::string fixtures = argv[1], materialDir = argv[2];
    try {
        json ref = json::parse(readText(fixtures + "/paint-reference.json"));
        checkMaterial(ref, materialDir);
        if (recording) {
            ref["generator"] = "terrain_paint_tests --record";
            terrainTest::writeFixture(fixtures + "/paint-reference.json", ref);
        }
        checkPainter(fixtures, materialDir);
    } catch (const std::exception& error) {
        std::cerr << "FAIL " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "terrain painter: all checks passed\n";
    return 0;
}
