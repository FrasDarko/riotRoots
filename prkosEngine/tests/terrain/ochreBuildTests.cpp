// The whole OchreV1 look, from the layout to the painted rock, where a level can take it:
//
//     terrain_ochre_build_tests
//
// - on one thread, on three, on seven and on all the machine has it is the same terrain to the byte: the
//   description, the outlines of the peeled rock and the picture (with glibc only: the generators start as
//   many threads as std::thread::hardware_concurrency() says, which asks get_nprocs(), and that is answered
//   here);
// - far from the level's origin, also far to its left and above it, the rock has the openings, the bedding
//   and the peeled rock it has near it, and nothing jumps where the lattices of the noise pass 0.
#include "prkos/procgen/terrainPaint/painter.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/layout.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

#ifdef __GLIBC__
#include <sys/sysinfo.h>
#include <unistd.h>
/// The number of processors the generators are told; 0: those of the machine.
static int processorsTold = 0;
extern "C" int get_nprocs() noexcept {
    return processorsTold > 0 ? processorsTold : static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));
}
#endif

using namespace prkos::terrain;
using namespace prkos::terrain::paint;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL %s\n", what.c_str());
        failures++;
    }
}
/// The specification's test world (section 9 A) with its left top corner at a point of the level, metres.
Description describe(std::uint32_t seed, std::array<double, 2> originM) {
    layout::Params p;
    p.seed = seed;
    p.width = 2400;
    p.height = 1440;
    p.ground = 1320;
    const std::vector<layout::Curve> curves{
        {{96, 720}, {480, 720}}, {{696, 240}, {2256, 240}}, {{720, 840}, {2184, 840}}};
    BuildOptions o;
    o.visual = VisualParamsV2{};
    o.worldOriginM = originM;
    o.surfaceIds = {11, 22, 33};
    return build(layout::generate(curves, p), o);
}
PreparedScene prepared(const Description& d) {
    scene::Options options;
    options.look.emplace();
    return prepare(scene::build(d, options), nullptr);
}
Image paintAt(const PreparedScene& scene, double x, double y, double size, double scale, Mode mode,
              MaskView mask = MaskView::PeelHeight) {
    TileRequest r;
    r.worldX = x;
    r.worldY = y;
    r.worldWidth = r.worldHeight = size;
    r.pixelsPerUnit = scale;
    r.mode = mode;
    r.mask = mask;
    return paintTile(scene, r);
}

// ---- threads
struct Result {
    std::string description;
    PeelStats peels;
    std::vector<std::uint8_t> picture, height;
    bool operator==(const Result& o) const {
        return description == o.description && peels.candidates == o.peels.candidates &&
               peels.patches == o.peels.patches && picture == o.picture && height == o.height;
    }
};
Result all() {
    const Description d = describe(5, {-130, 40});
    const PreparedScene scene = prepared(d);
    return {toJson(d), peelStats(scene), paintAt(scene, 1500, 280, 400, 1, Mode::Material).rgba,
            paintAt(scene, 1500, 280, 400, 1, Mode::Mask).rgba};
}
void threads() {
    const Result usual = all();
#ifdef __GLIBC__
    for (const int count : {1, 3, 7}) {
        processorsTold = count;
        const unsigned told = std::thread::hardware_concurrency();
        const bool same = all() == usual;
        processorsTold = 0;
        check(told == static_cast<unsigned>(count), "the generators are told " + std::to_string(count) +
                                                        " processors, not " + std::to_string(told));
        check(same, "the same terrain on " + std::to_string(count) + " threads");
    }
    std::printf("the same on 1, 3, 7 and %u threads\n", std::thread::hardware_concurrency());
#else
    check(all() == usual, "the same terrain twice");
    std::puts("threads: their number is not varied with this C library");
#endif
}

// ---- far from the origin
void farAway() {
    struct Place {
        double openings = 0, patches = 0, bare = 0;
    };
    const auto at = [](std::array<double, 2> originM) {
        Place p;
        constexpr std::uint32_t seeds = 4;
        for (std::uint32_t seed = 0; seed < seeds; seed++) {
            const Description d = describe(seed, originM);
            const PreparedScene scene = prepared(d);
            p.openings += static_cast<double>(d.parts.body.holes.size()) / seeds;
            p.patches += static_cast<double>(peelStats(scene).patches) / seeds;
            const Image m = paintAt(scene, 1100, 250, 800, 1, Mode::Mask, MaskView::Pigment);
            double cut = 0, rock = 0;
            for (std::size_t i = 0; i < m.rgba.size(); i += 4) {
                cut += m.rgba[i + 2] / 255.0;
                rock += m.rgba[i + 3] == 255;
            }
            p.bare += cut / rock / seeds;
        }
        return p;
    };
    // (a place differs from another by about 15 %: its zones are as wide as a fifth of the test world)
    Place home;
    constexpr std::array<std::array<double, 2>, 4> near{{{0, 0}, {410, -260}, {-620, 130}, {240, 570}}};
    for (const std::array<double, 2>& origin : near) {
        const Place p = at(origin);
        home.openings += p.openings / near.size();
        home.patches += p.patches / near.size();
        home.bare += p.bare / near.size();
    }
    for (const std::array<double, 2> origin :
         {std::array<double, 2>{-100000, -65536}, {100000, 65536}, {-50, -30}}) { // (the last: 0 inside it)
        const Place away = at(origin);
        const std::string where =
            " at " + std::to_string(origin[0]) + ", " + std::to_string(origin[1]) + " m";
        std::printf("openings %.0f, patches %.0f, bare %.3f%s (near the origin %.0f, %.0f, %.3f)\n",
                    away.openings, away.patches, away.bare, where.c_str(), home.openings, home.patches,
                    home.bare);
        check(std::abs(away.openings / home.openings - 1) < 0.40, "as many openings" + where);
        check(std::abs(away.patches / home.patches - 1) < 0.40, "as many patches" + where);
        check(away.bare > 0.02 && away.bare < 0.07, "as much bare rock" + where);
    }
    // the pigment does not jump at the line where the level's coordinates change their sign
    const PreparedScene scene = prepared(describe(5, {-50, -30}));
    const double scale = 2, zero = 50 * visual::unitsPerMetre; // (x = 0 m of the level)
    for (const MaskView view : {MaskView::Pigment, MaskView::Exposure, MaskView::Compactness}) {
        const Image m = paintAt(scene, zero - 100, 300, 200, scale, Mode::Mask, view);
        double seam = 0, other = 0;
        int seamCount = 0, otherCount = 0;
        for (int y = 0; y < m.height; y++) {
            for (int x = 0; x + 1 < m.width; x++) {
                const std::size_t i = (static_cast<std::size_t>(y) * m.width + x) * 4;
                if (m.rgba[i + 3] != 255 || m.rgba[i + 7] != 255) {
                    continue;
                }
                double jump = 0;
                for (std::size_t c = 0; c < 3; c++) {
                    jump += std::abs(m.rgba[i + c] - m.rgba[i + 4 + c]);
                }
                const bool here = x + 1 == m.width / 2;
                (here ? seam : other) += jump;
                (here ? seamCount : otherCount)++;
            }
        }
        check(seamCount > 50 && seam / seamCount <= 2 * other / otherCount + 1,
              "no jump where the coordinates change their sign: " + std::to_string(seam / seamCount) +
                  " against " + std::to_string(other / otherCount));
    }
}
} // namespace

int main() {
    threads();
    farAway();
    if (failures > 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::puts("terrain ochre build: ok");
    return 0;
}
