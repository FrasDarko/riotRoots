#include "prkos/level/levelDocument.hpp"
#include "prkos/render/grass.hpp"
#include "prkos/sokrat/grass.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>

namespace {
using namespace prkos::grass;
void check(bool condition, const char* why) {
    if (!condition) {
        throw std::runtime_error(why);
    }
}
Patch flat() {
    Patch p;
    p.bed.id = "test";
    p.bed.walk = "walk";
    p.bed.right = 32;
    p.bed.depth = 4;
    p.surface.line = {{0, 0}, {32, 0}};
    p.rebuild();
    return p;
}
Stroke box(unsigned id, double l, double r, double a, double b, bool erase = false) {
    auto s = stamp(id, {}, 0, 0);
    s.polygon = true;
    s.erase = erase;
    s.path = {{l, a}, {r, a}, {r, b}, {l, b}};
    return s;
}
void same(const Patch& a, const Patch& b) {
    check(a.mask.hash() == b.mask.hash() && a.mask.pages.size() == b.mask.pages.size(), "union differs");
    for (auto& [key, p] : a.mask.pages) {
        auto& z = b.mask.pages.at(key);
        check(p.bits == z.bits && p.distance == z.distance, "page or halo differs");
    }
    check(a.slices.size() == b.slices.size(), "slice count");
    for (auto& [key, s] : a.slices) {
        auto& t = b.slices.at(key);
        check(s.pixels == t.pixels && s.base.vertices == t.base.vertices, "base seam");
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 2; ++j) {
                auto& x = s.strips[i][j];
                auto& y = t.strips[i][j];
                check(x.vertices == y.vertices && x.indices == y.indices, "strip seam or height");
                for (auto index : x.indices) {
                    check(index < x.vertices.size(), "bad triangle index");
                }
            }
        }
    }
}
void masks() {
    auto p = flat();
    check(p.mask.pages.empty() && p.slices.empty() && !p.components(), "empty surface");
    auto a = stamp(1, {3, 1, 0, 0}, 6, 2), b = stamp(2, {3, 1, 0, 0}, 10, 2);
    p.append(a);
    auto one = p;
    p.append(a);
    same(p, one);
    p = one;
    p.append(b);
    auto rev = flat();
    rev.append(b);
    rev.append(a);
    same(p, rev);
    check(p.components() == 2, "separate ellipses");
    p.append(stamp(3, {2.2, .6, 0, 0}, 8, 2));
    check(p.components() == 1 && p.mask.pages.size() == 4, "four-page bridge");
    for (int x = 116; x <= 140; ++x) {
        check(std::abs(p.mask.distance(x, 32) - p.style.edgeWidth) < .0001, "interior dip");
    }
    auto whole = p;
    whole.rebuild();
    same(p, whole);
    for (int side = 0; side < 2; ++side) {
        const auto& left = p.slices.at(0).strips[1][side];
        const auto& right = p.slices.at(1).strips[1][side];
        check(left.vertices.size() > 1 && right.vertices.size() > 1, "truncated row");
        auto lastRoot = std::ranges::max_element(left.vertices, {}, &Vertex::s);
        auto firstRoot = std::ranges::min_element(right.vertices, {}, &Vertex::s);
        check(lastRoot->s < 8 && firstRoot->s >= 8 && firstRoot->s - lastRoot->s < .75,
              "missing or duplicated root at seam");
    }
    prkos::paint::GrassObject owner;
    owner.patch = p;
    owner.x = 3;
    owner.y = 4;
    auto revision = p.mask.revision;
    owner.x += 12;
    same(p, owner.patch);
    check(owner.patch.mask.revision == revision, "movement invalidated patch");
    p.append(box(4, 7.85, 8.15, 0, 4, true));
    check(p.components() == 2, "erased neck");
    whole = p;
    whole.rebuild();
    same(p, whole);
    auto old = p.slices.at(0).revision;
    p.append(stamp(5, {}, 25, 2));
    check(p.slices.at(0).revision == old, "distant edit regenerated page");
    p.bed.strokes.pop_back();
    p.rebuild();
    same(p, whole);
    prkos::LevelDocument doc;
    doc.vegetation.patches.push_back(p.bed);
    auto reloaded = prkos::LevelDocument::parse(doc.serialize());
    whole.bed = reloaded.vegetation.patches.front();
    whole.rebuild();
    same(p, whole);
    auto corner = flat();
    corner.append(box(1, 0, .25, 0, .25));
    corner.append(box(2, .25, .5, .25, .5));
    check(corner.components() == 1, "valid diagonal");
    corner.bed.gaps = {{0, .25, .25, .5}, {.25, .5, 0, .25}};
    corner.rebuild();
    check(corner.components() == 2, "forbidden diagonal");
    auto touch = flat();
    touch.append(box(1, .75, 1, 0, .5));
    touch.append(box(2, 1.0625, 1.3, 0, .5));
    touch.append(box(3, .99, 1.04, .25, .265625));
    touch.append(box(4, 1.03, 1.08, .25, .265625));
    check(touch.mask.coverage(16, 4) == 64 && touch.components() == 1, "Subpixel contact lost");
    touch.append(box(5, 1.015625, 1.03125, 0, .5, true));
    check(touch.components() == 2, "Subpixel contact spread through an erased channel");
    auto ring = flat();
    ring.append(stamp(1, {4, 2.6, 0, 0}, 8, 2));
    auto hole = stamp(2, {2, 1.2, 0, 0}, 8, 2);
    hole.erase = true;
    ring.append(hole);
    check(!ring.mask.coverage(128, 32) && ring.components() == 1, "empty ring centre");
    for (auto& [key, slice] : ring.slices) {
        for (auto& lod : slice.strips) {
            for (auto& mesh : lod) {
                for (size_t k = 0; k < mesh.indices.size(); k += 3) {
                    auto v = mesh.vertices[mesh.indices[k]], w = mesh.vertices[mesh.indices[k + 1]];
                    for (int i = 0; i <= 16; ++i) {
                        double t = i / 16., ds = std::lerp(v.s, w.s, t) - 8,
                               dd = std::lerp(v.depth, w.depth, t) * 4 - 2;
                        check(ds * ds + dd * dd / .36 > .87, "chord crosses ring centre");
                    }
                }
            }
        }
    }
    auto swept = flat();
    auto stroke = stamp(11, {.4, .4, 0, .1}, .5, .5);
    stroke.path.push_back({30, 2, 1.6, 40});
    swept.bed.fine = true;
    swept.append(stroke);
    check(swept.mask.resolution == 32 && swept.components() == 1, "continuous variable brush");
    swept.bed.gaps = {{9, 10, 0, 4}};
    swept.rebuild();
    check(swept.components() == 2, "stroke crossed foundation");
    swept.append(box(12, 0, 32, 0, 4, true));
    check(swept.mask.pages.empty() && swept.slices.empty(), "empty pages not retired");
}
void crowns(const Style& style) {
    for (bool fine : {false, true}) {
        auto patch = flat();
        patch.style = style;
        patch.bed.fine = fine;
        patch.rebuild();
        patch.append(box(1, 6, 8.125, .25, 3.75));
        patch.append(box(2, 8, 10, .25, 3.75));
        auto full = patch;
        full.rebuild();
        same(patch, full);
        auto& left = patch.slices.at(0);
        auto& right = patch.slices.at(1);
        check(left.rows == right.rows && left.pixels.size() == size_t(4 * left.pitch * left.rows),
              "incomplete ground mask");
        bool shade = false, touch = false;
        for (int y = 0; y < left.rows; ++y) {
            auto a = left.pixels.begin() + 4 * ((y + 1) * left.pitch - 2);
            auto b = right.pixels.begin() + 4 * y * right.pitch;
            check(std::equal(a, a + 8, b), "ground gutter mismatch");
            shade |= a[2] > 0;
            touch |= a[3] > 0;
        }
        check(shade && touch, "missing canopy or contact at page boundary");
        for (int lod = 0; lod < 3; ++lod) {
            bool overhang = false;
            std::set<float> depths;
            for (auto& [page, slice] : patch.slices) {
                for (int front : {0, 1}) {
                    auto& mesh = slice.strips[lod][front];
                    for (auto& v : mesh.vertices) {
                        int r = patch.mask.resolution;
                        check(patch.mask.occupied(int(v.s * r), int(v.depth * 4 * r)), "root outside mask");
                        check((v.depth < .5f) == bool(front) && int(v.s / 8) == page, "wrong crown owner");
                        if (v.s > 7 && v.s < 9 && v.height > .6) {
                            depths.insert(v.depth);
                        }
                        overhang |= v.x + v.offsetX < 5.94 || v.x + v.offsetX > 10.06;
                    }
                }
            }
            check(overhang && depths.size() == size_t(3 - lod), "missing overhang or interior growth");
        }
        patch.append(box(3, 7.875, 8.0625, 0, 4, true));
        full = patch;
        full.rebuild();
        same(patch, full);
        check(patch.components() == 2, "crown changed connectivity");
    }
}
void profiles(const std::filesystem::path& folder, const std::filesystem::path& scratch) {
    auto p = flat();
    p.append(stamp(1, {}, 2, 1));
    auto hash = p.mask.hash();
    for (auto name : {"meadow", "moss", "wild"}) {
        Atlas a;
        auto style = load(folder / (std::string(name) + ".grass.json"), &a);
        check(a == bake(style), "prepared atlas");
        p.style = style;
        p.rebuild();
        check(hash == p.mask.hash(), "style changed footprint");
        save(style, scratch);
        check(load(scratch) == style, "profile round trip");
    }
    auto fan = load(folder / "meadow.grass.json");
    check(fan == Style{}, "new brushes must match the default meadow");
    crowns(fan);
    auto atlas = bake(fan);
    check(atlas.size() == atlasBytes, "missing RGBA layers or mips");
    constexpr auto stride = atlasBytes / atlasLayers;
    for (int layer = 0; layer < atlasLayers; ++layer) {
        auto tile = std::span(atlas).subspan(layer * stride, stride);
        for (int earlier = 0; earlier < layer; ++earlier) {
            check(!std::equal(tile.begin(), tile.end(), atlas.begin() + earlier * stride),
                  "repeated grass layer");
        }
        int soft = 0, shaded = 0;
        for (size_t i = 0; i < tile.size(); i += 4) {
            check(std::max({tile[i + 1], tile[i + 2], tile[i + 3]}) <= tile[i], "material exceeds coverage");
            soft += tile[i] > 0 && tile[i] < 255;
            shaded += tile[i] == 255 && tile[i + 2] > 0 && tile[i + 3] > 0;
        }
        check(soft > 1000 && shaded > 1000, "missing edge coverage or material");
    }
    for (auto parameter : {&Style::fanSpread, &Style::tipDrop, &Style::undergrowth}) {
        auto variant = fan;
        variant.*parameter = 0;
        check(bake(variant) != atlas, "fan control ignored");
    }
    p.style.fanSpread = p.style.tipDrop = p.style.undergrowth = 0;
    auto strips = p;
    strips.rebuild();
    same(p, strips);
    save(p.style, scratch);
    check(load(scratch) == p.style, "zero curvature round trip");
    p.style = Style{};
    p.rebuild();
    auto original = p;
    p.style.bladesPerRepeat /= 2;
    p.rebuild();
    same(p, original);
    check(bake(p.style) != bake(original.style), "density did not change atlas");
    p.style.rootColor = 0;
    p.style.frequency = 0;
    p.style.baseStrength = 0;
    p.style.soilColor = 0x997744;
    p.style.tileSize = 1.8;
    p.style.contactShadow = p.style.lowGrowth = p.style.edgeBreakup = 0;
    auto ground = p;
    ground.rebuild();
    same(p, ground);
    save(p.style, scratch);
    check(load(scratch) == p.style, "explicit zero lost");
    p.style.tileSize = 0;
    bool invalidGround = false;
    try {
        save(p.style, scratch);
    } catch (const std::runtime_error&) {
        invalidGround = true;
    }
    check(invalidGround && load(scratch) == ground.style, "invalid ground replaced last valid profile");
    p.style = ground.style;
    p.style.height = NAN;
    bool rejected = false;
    try {
        save(p.style, scratch);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    check(rejected && load(scratch).height == Style{}.height, "invalid profile replaced last valid one");
    prkos::sokrat::GrassVisibility proof;
    prkos::Bounds view{0, 16, 0, 9};
    check(proof.visible({1, 3, 2, 4}, view, 80, .5) && !proof.visible({18, 21, 0, 1}, view, 80, .5),
          "Grass frustum or missing proof");
    auto lod = prkos::sokrat::grassLod;
    check(lod(28, -1, false) == 0 && lod(9, -1, false) == 1 && lod(3, -1, false) == 2 &&
              lod(2.99, -1, false) == 3,
          "LOD thresholds");
    check(lod(27, 0, false) == 0 && lod(29, 1, false) == 1 && lod(50, -1, true) == 1, "LOD hysteresis");
}
} // namespace
int main(int argc, char** argv) {
    if (argc != 3) {
        return 1;
    }
    try {
        masks();
        profiles(argv[1], argv[2]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
