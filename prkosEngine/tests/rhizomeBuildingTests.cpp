// Real buildings as surfaces: whole, as cast, and walkable everywhere without falling off or through.
//   rhizome_building_tests <level.json> <room>
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/buildings/shell.hpp"
#include "prkos/rhizome/buildingShape.hpp"
#include "prkos/rhizome/walk.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <cmath>
#include <random>
#include <set>

using namespace prkos;
using namespace prkos::rhizome;

namespace {
testing::Count require;
const WalkLimits limits = WalkLimits::forHeight(1.75);
Trace path;

double drawn(const Trace& t) {
    double sum = 0;
    for (std::size_t k = 1; k < t.count; ++k) {
        sum += length(t.points[k].at - t.points[k - 1].at);
    }
    return sum;
}

/// Every edge has a partner that agrees or a reason, and nothing joins what does not touch.
void whole(const Shape& shape) {
    for (const auto& problem : shape.report.problems) {
        require(false, problem);
    }
    require(shape.report.worstGapM <= limits.joinM, "twins meet");
    std::set<std::uint64_t> keys;
    for (const auto& patch : shape.patches) {
        keys.insert(patch.key);
    }
    require(keys.size() == shape.patches.size(), "every patch has a key of its own");
    bool mutual = true, reasons = true;
    for (std::uint32_t b = 0; b < shape.borders.size(); ++b) {
        const auto& border = shape.borders[b];
        if (border.twin == none) {
            reasons &= border.closed != Closed::Open && border.portal == none;
            continue;
        }
        mutual &= shape.borders[border.twin].twin == b && border.closed == Closed::Open &&
                  border.portal == shape.borders[border.twin].portal;
        const auto a = shape.patches[border.patch].role,
                   z = shape.patches[shape.borders[border.twin].patch].role;
        require(!(a == Role::Front && z == Role::Rear) && !(a == Role::Rear && z == Role::Front),
                "the front and a rear wall behind it are not joined because the view shows them together");
        require(!(a == Role::Rib && z == Role::Rear), "nor is a rib to the wall behind it");
    }
    require(mutual, "an edge and its twin agree");
    require(reasons, "an edge without a twin says why");
}

/// Ribs, frames and joints lie where the mesh of the building was cast.
void asCast(const Shape& shape, const buildings::Building& building) {
    for (const auto& window : building.windows) {
        for (std::size_t f = 0; f < window.frames.size(); ++f) {
            const auto& frame = window.frames[f];
            if (window.roof || frame.roundM <= 0) {
                continue;
            }
            const auto ribs = buildings::RibSurface::of(window, frame);
            std::vector<double> off;
            for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
                const auto& patch = shape.patches[p];
                const auto& region = shape.regions[patch.region];
                if (region.owner != window.owner || region.part != window.index * 100 + f ||
                    (patch.role != Role::Rib && patch.role != Role::Joint)) {
                    continue;
                }
                const auto test = [&](std::uint32_t cursor, Vec2 uv) {
                    const auto here = evaluate(shape, p, cursor, uv);
                    const double z = here.at.z - window.faceM;
                    const double depth = std::min(z, window.thicknessM - z);
                    // Away from the edge of an opening, where the depth says little about a steep side.
                    if (std::abs(here.normal.z) > .7) {
                        off.push_back(std::abs(ribs.depth(ribs.at({here.at.x, here.at.y})) - depth) *
                                      std::abs(here.normal.z));
                    }
                };
                if (patch.kind == PatchKind::Mesh) {
                    for (std::uint32_t t = 0; t < shape.meshes[patch.data].triangles; ++t) {
                        test(t, {1. / 3, 1. / 3});
                    }
                } else {
                    const auto& sweep = shape.sweeps[patch.data];
                    for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
                        for (std::uint32_t j = 0; j < sweep.lanes(); ++j) {
                            test(0, {i + .5, j + .5});
                        }
                    }
                }
            }
            if (off.empty()) {
                continue;
            }
            std::ranges::sort(off);
            require(off[off.size() / 2] < .001,
                    "half of a window's ribs lie within a millimetre of the cast");
            require(off[off.size() * 95 / 100] < .003, "and nearly all of them within three");
        }
    }
}

/// Moves from anywhere, any way: each covers its length or says what stopped it.
void walkable(const std::shared_ptr<const Shape>& shape) {
    Surfaces world;
    const auto instance = world.add(shape);
    std::mt19937 random(11);
    const auto share = [&] { return std::uniform_real_distribution<double>(0, 1)(random); };
    int tries = 0, deferred = 0, glass = 0;
    bool valid = true, covered = true, close = true, held = true;
    for (int k = 0; k < 4000; ++k) {
        const auto p = std::uint32_t(random() % shape->patches.size());
        const auto& patch = shape->patches[p];
        SurfaceRef from{instance, p, 0, {}};
        if (patch.kind == PatchKind::Mesh) {
            from.cursor = std::uint32_t(random() % shape->meshes[patch.data].triangles);
            from.uv = {share() * .5, share() * .5};
        } else if (patch.kind == PatchKind::Sweep) {
            const auto& sweep = shape->sweeps[patch.data];
            from.uv = {share() * sweep.steps(), share() * sweep.lanes()};
        } else {
            const auto& plane = shape->planes[patch.data];
            const Vec3 at{std::lerp(double(patch.low.x), double(patch.high.x), share()),
                          std::lerp(double(patch.low.y), double(patch.high.y), share()), 0};
            from.uv = {dot(at - plane.origin, plane.u), dot(at - plane.origin, plane.v)};
        }
        if (patch.kind != PatchKind::Mesh && !contains(*shape, p, from.uv)) {
            continue;
        }
        ++tries;
        trace(world, from, {share() - .5, share() - .5, share() - .5}, 1.5, limits, path);
        valid &= path.end != TraceEnd::Invalid;
        deferred += path.end == TraceEnd::Deferred;
        glass += path.closed == Closed::Glass;
        covered &= path.end != TraceEnd::Success || std::abs(path.lengthM - 1.5) < 1e-4;
        close &=
            path.lengthM < .05 || (drawn(path) <= path.lengthM + 1e-3 && drawn(path) > .99 * path.lengthM);
        const auto here = evaluate(world, path.at);
        held &= here.valid && std::abs(dot(path.tangent, here.normal)) < 1e-6 &&
                std::abs(length(path.tangent) - 1) < 1e-6;
    }
    require(tries > 2000, "there is something to walk on");
    require(valid, "no move meets a broken place");
    require(covered, "a move covers the length it was asked for");
    require(close, "its line is hardly shorter than the way over the surface");
    require(held, "and it ends on the surface, with a direction along it");
    require(deferred * 200 < tries, "moves rarely need a second try");
    const bool glazed = std::ranges::any_of(
        shape->borders, [](const Border& border) { return border.closed == Closed::Glass; });
    require(glazed == (glass > 0), "glass stops what comes to it, and only where there is some");
}

/// A joint of three ribs lets something through from each of them to each other one, whichever side of the
/// rib it comes along, and out of nothing but the ends of its ribs.
void joints(const std::shared_ptr<const Shape>& shape) {
    Surfaces world;
    const auto instance = world.add(shape);
    int forks = 0;
    for (std::uint32_t p = 0; p < shape->patches.size(); ++p) {
        const auto& patch = shape->patches[p];
        if (patch.role != Role::Joint) {
            continue;
        }
        std::set<std::uint32_t> ends;
        bool ribs = true;
        for (std::uint32_t b = patch.border; b < patch.border + patch.borders; ++b) {
            if (const auto twin = shape->borders[b].twin; twin != none) {
                ends.insert(shape->borders[twin].patch);
                ribs &= shape->patches[shape->borders[twin].patch].role == Role::Rib;
            }
        }
        if (!ribs || ends.size() != 3) {
            continue;
        }
        ++forks;
        std::set<std::pair<std::uint32_t, std::uint32_t>> passed;
        bool whole = true;
        for (std::uint32_t b = patch.border; b < patch.border + patch.borders; ++b) {
            const auto twin = shape->borders[b].twin;
            if (twin == none) {
                continue;
            }
            SurfaceRef from{instance, p, 0, {}};
            placeOn(*shape, b, .5, from.cursor, from.uv);
            const auto here = evaluate(world, from);
            const auto edge = normalized(cornerOf(*shape, shape->borders[b], true) -
                                         cornerOf(*shape, shape->borders[b], false));
            const auto in = cross(here.normal, edge); // the patch lies on the left of its edges
            for (const double angle : {-1.2, -.8, -.4, 0., .4, .8, 1.2}) {
                auto at = from;
                auto way = in * std::cos(angle) + edge * std::sin(angle);
                auto exit = p;
                for (int k = 0; k < 40 && exit == p; ++k) {
                    trace(world, at, way, .05, limits, path);
                    whole &= path.end != TraceEnd::Invalid;
                    for (const auto& point : path.line()) { // a short rib may be behind it already
                        if (exit == p) {
                            exit = point.patch;
                        }
                    }
                    at = path.at;
                    way = path.tangent;
                    if (path.end == TraceEnd::Boundary) {
                        break;
                    }
                }
                if (exit != p) {
                    require(ends.contains(exit), "a joint is left by one of its ribs");
                    passed.insert({shape->borders[twin].patch, exit});
                }
            }
        }
        require(whole, "a joint is whole");
        std::size_t through = 0;
        for (const auto& [a, b] : passed) {
            through += a != b;
        }
        require(through == 6, "straight lines lead from each of three ribs to each other");
    }
    if (std::ranges::any_of(shape->patches, [](const Patch& patch) { return patch.role == Role::Joint; })) {
        require(forks > 0, "some joint has three ribs");
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "rhizome_building_tests <level.json> <room>\n");
        return 2;
    }
    const auto document = LevelDocument::load(argv[1]);
    std::shared_ptr<const LevelTerrain> terrain;
    if (document.terrain) {
        terrain = generateTerrain(*document.terrain, TerrainDetail::Full, nullptr, document.perspective,
                                  document.contentBounds());
    }
    const auto built = castBuildings(document, terrain);
    const std::string wanted = argv[2];
    bool found = false;
    for (const auto& building : built) {
        if (std::ranges::none_of(building.rooms, [&](const auto& id) {
                return std::string(id.begin(), id.end()) == wanted;
            })) {
            continue;
        }
        found = true;
        const auto shape = shapeOf(building, document.buildingStyle);
        const auto again = shapeOf(building, document.buildingStyle);
        bool same = shape->patches.size() == again->patches.size() &&
                    shape->borders.size() == again->borders.size() &&
                    shape->ways.size() == again->ways.size();
        for (std::size_t p = 0; same && p < shape->patches.size(); ++p) {
            same = shape->patches[p].key == again->patches[p].key &&
                   shape->patches[p].low.x == again->patches[p].low.x;
        }
        require(same, "described again it is the same");
        whole(*shape);
        asCast(*shape, building);
        walkable(shape);
        joints(shape);
        std::printf("%s: %zu patches, %zu KB, ", argv[2], shape->patches.size(), shape->report.bytes / 1024);
    }
    require(found, "the level has the room");
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
