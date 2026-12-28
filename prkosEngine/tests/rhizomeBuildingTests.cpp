// Real buildings as surfaces: whole, as cast, and walkable everywhere without falling off or through.
//   rhizome_building_tests <level.json> <room>
#include "prkos/geometry/polygonBooleans.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/levelDocument.hpp"
#include "prkos/procgen/buildings/shell.hpp"
#include "prkos/rhizome/buildingShape.hpp"
#include "prkos/rhizome/growth.hpp"
#include "testing/require.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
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

/// The patches a tip came onto, one after the other.
std::vector<std::uint32_t> wentOver(const Growth& growth) {
    std::vector<std::uint32_t> out;
    for (const auto& passage : growth.passages()) {
        out.push_back(passage.to);
    }
    return out;
}
void run(Growth& growth, const Surfaces& world, double lengthM) {
    for (int k = 0; k < 20000 && growth.state() == GrowthState::Growing && growth.lengthM() < lengthM; ++k) {
        growth.tick(world);
    }
}
/// A tip that comes to a joint of three ribs along one of them and wants to one of the others takes that one.
void forks(const std::shared_ptr<const Shape>& shape) {
    Surfaces world;
    const auto instance = world.add(shape);
    Growth growth;
    int tested = 0, straight = 0, tries = 0;
    for (std::uint32_t p = 0; p < shape->patches.size() && tested < 3; ++p) {
        const auto& patch = shape->patches[p];
        std::set<std::uint32_t> ends;
        for (std::uint32_t b = patch.border; b < patch.border + patch.borders; ++b) {
            if (const auto twin = shape->borders[b].twin; twin != none) {
                ends.insert(shape->borders[twin].patch);
            }
        }
        if (patch.role != Role::Joint || ends.size() != 3 ||
            std::ranges::any_of(ends,
                                [&](std::uint32_t end) { return shape->patches[end].role != Role::Rib; })) {
            continue;
        }
        ++tested;
        for (const auto a : ends) {
            for (const auto b : ends) {
                if (a == b) {
                    continue;
                }
                const auto on = [&](std::uint32_t rib, double lane) {
                    const auto& sweep = shape->sweeps[shape->patches[rib].data];
                    return SurfaceRef{instance, rib, 0, {sweep.steps() * .5, sweep.lanes() * lane}};
                };
                for (const double lane : {.1, .6}) { // the seam of a rib lies at 0
                    GrowthRules rules;
                    rules.seed = 3 + a + b;
                    growth.setRules(rules);
                    growth.setGoal(world, on(b, 1 - lane));
                    // Towards the joint, whichever way the rib counts.
                    const auto start = on(a, lane);
                    const auto here = evaluate(world, start);
                    const auto to = (patch.low.wide() + patch.high.wide()) * .5 - here.at;
                    growth.plant(world, start, dot(to, here.du) > 0 ? here.du : -here.du);
                    run(growth, world, 40);
                    const auto way = wentOver(growth);
                    ++tries;
                    // The route counts from gate to gate: a little more than the way over the edge itself.
                    const double off = length(evaluate(world, growth.tip()).at -
                                              evaluate(world, on(b, 1 - lane)).at),
                                 there = rules.goalH * rules.heightM + 1e-6;
                    require(growth.state() == GrowthState::Reached && off <= there &&
                                growth.route().from(world, growth.tip()).distanceM <= 1.3 * there,
                            "through a joint it gets from each rib to each other");
                    // So near the goal it may stand just before the last border.
                    straight +=
                        way == std::vector<std::uint32_t>{p, b} || way == std::vector<std::uint32_t>{p};
                }
            }
        }
    }
    if (tested > 0) {
        std::printf("%d of %d straight through %d joints, ", straight, tries, tested);
        require(straight * 10 >= tries * 9, "mostly over the joint once and out by one of its ribs");
    }
}
/// Grown freely it stays on the building, whatever it comes to, and never invents a way.
void free(const std::shared_ptr<const Shape>& shape) {
    Surfaces world;
    const auto instance = world.add(shape);
    Growth growth;
    std::mt19937 random(5);
    int planted = 0, stuck = 0;
    for (int k = 0; k < 24; ++k) {
        const auto p = std::uint32_t(random() % shape->patches.size());
        const auto& patch = shape->patches[p];
        if (patch.kind != PatchKind::Sweep) {
            continue;
        }
        const auto& sweep = shape->sweeps[patch.data];
        const SurfaceRef from{instance, p, 0, {sweep.steps() * .5, sweep.lanes() * .5}};
        if (!contains(*shape, p, from.uv)) {
            continue;
        }
        ++planted;
        GrowthRules rules;
        rules.seed = std::uint64_t(k);
        rules.candidates = k % 2 ? 7 : 3;
        growth.setRules(rules);
        growth.plant(world, from, {});
        run(growth, world, 12);
        stuck += growth.state() != GrowthState::Growing;
        require(growth.state() == GrowthState::Growing || growth.state() == GrowthState::Blocked,
                "it grows, or says that nothing leads on");
        bool close = true, onIt = true;
        const auto points = growth.trail().points();
        for (std::size_t q = 0; q < points.size(); ++q) {
            const auto at = points[q].at.wide();
            const auto found = project(*shape, points[q].patch, at, points[q].normal.wide());
            onIt &= found.found && found.distanceM < .005 * 1.75;
            close &= q == 0 || length(at - points[q - 1].at.wide()) <
                                   points[q].alongM - points[q - 1].alongM + 2 * limits.joinM + 1e-4;
        }
        require(onIt, "all of its line lies on the patches it names");
        require(close, "without a jump anywhere");
    }
    require(planted > 5 && stuck * 5 <= planted, "it rarely comes to where nothing leads on");
}
/// The way that is shown: from below a window over its ribs and a joint's left arm to above it.
/// Coordinates are the level's; a building is found by its room, a patch by what lies nearest.
struct Recipe {
    const char* room;
    Vec3 from, towards, goal;
    std::uint64_t seed;
    std::vector<Role> over;
    double lengthM; ///< At most.
};
const std::vector<Recipe> recipes{
    {"tall-house",
     {54.6, -1.2, 3.8},
     {1, -.3, 0},
     {53, -13.75, 3.8},
     39,
     {Role::Joint, Role::Rib, Role::Joint, Role::Rib, Role::Joint, Role::Rib, Role::Joint, Role::Rear},
     17.5},
};
void shown(const std::shared_ptr<const Shape>& shape, const Recipe& recipe) {
    Surfaces world;
    const auto instance = world.add(shape);
    const auto at = [&](Vec3 place) {
        const auto found = projectAny(*shape, place, .1);
        require(found.found, "the recipe's places are on the building");
        return SurfaceRef{instance, found.patch, found.cursor, found.uv};
    };
    std::uint32_t rejected = 0;
    for (const int candidates : {7, 3}) {
        Growth growth;
        GrowthRules rules;
        rules.seed = recipe.seed;
        rules.candidates = candidates;
        growth.setRules(rules);
        growth.plant(world, at(recipe.from), recipe.towards);
        growth.setGoal(world, at(recipe.goal));
        run(growth, world, 40);
        std::vector<Role> over;
        for (const auto patch : wentOver(growth)) {
            over.push_back(shape->patches[patch].role);
        }
        require(growth.state() == GrowthState::Reached && growth.lengthM() < recipe.lengthM,
                "it goes the way that is shown");
        require(candidates != 7 || over == recipe.over, "over the same things as ever");
        require(growth.cost().searches == 1 && growth.cost().unpaid == 0, "on one search, owing nothing");
        rejected += std::uint32_t(growth.cost().ranked - growth.cost().tried);
        std::printf("%d candidates: %.2f m, ", candidates, growth.lengthM());
    }
    require(rejected > 0, "candidates were turned down");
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

namespace {
/// Where a support carries a slab or stands on a floor there is nothing to grow on.
void supported(const Shape& shape, const buildings::Building& building) {
    int met = 0;
    for (const auto& support : building.supports) {
        double top = 1e30, bottom = -1e30;
        for (const auto& v : support.surface) {
            top = std::min(top, double(v.y));
            bottom = std::max(bottom, double(v.y));
        }
        for (const double end : {top, bottom}) {
            double left = 1e30, right = -1e30, face = 1e30;
            for (const auto& v : support.surface) {
                if (std::abs(v.y - end) < .01) {
                    left = std::min(left, double(v.x));
                    right = std::max(right, double(v.x));
                    face = std::min(face, double(v.depth));
                }
            }
            for (const auto& v : support.surface) {
                const bool within = v.x > left + .1 && v.x < right - .1 && v.depth < face + .05;
                if (std::abs(v.y - end) < .01 && within) {
                    ++met;
                    require(!projectAny(shape, {v.x, end, v.depth + .1}, .02).found,
                            "nothing to grow on under a support");
                }
            }
        }
    }
    std::printf("%zu supports, %d places under them, ", building.supports.size(), met);
}
/// Through an open passage a tip gets from the rear wall of one room to that of the next, round the jamb that
/// stands at the back of it and by the way it knew beforehand.
void passages(const std::shared_ptr<const Shape>& shape, const buildings::Building& building) {
    Surfaces world;
    const auto instance = world.add(shape);
    int gone = 0;
    for (const auto& cut : building.openings) {
        if (cut.opening.kind != buildings::OpeningKind::Passage || cut.opening.closed) {
            continue;
        }
        const auto wallAt = [&](double x) -> std::optional<SurfaceRef> {
            for (std::uint32_t p = 0; p < shape->patches.size(); ++p) {
                const auto& patch = shape->patches[p];
                if (patch.role == Role::Rear) {
                    const auto found = project(*shape, p, {x, cut.box.bottom - .6, patch.low.z});
                    if (found.found && found.distanceM < .02) {
                        return SurfaceRef{instance, p, found.cursor, found.uv};
                    }
                }
            }
            return {};
        };
        const auto left = wallAt(cut.box.left - .6), right = wallAt(cut.box.right + .6);
        if (!left || !right) {
            continue;
        }
        for (const auto& [from, to] : {std::pair{*left, *right}, std::pair{*right, *left}}) {
            GrowthRules rules;
            rules.seed = 5;
            Growth growth;
            growth.setRules(rules);
            growth.plant(world, from, {from == *left ? 1. : -1., 0, 0});
            growth.setGoal(world, to);
            const double way = growth.route().from(world, from).distanceM;
            run(growth, world, 40);
            ++gone;
            require(growth.state() == GrowthState::Reached, "a tip gets through a passage");
            require(growth.lengthM() < 1.3 * way + .3 && growth.attempts() == 0, "and straight by its way");
        }
    }
    std::printf("%d times through passages, ", gone);
}
/// Where a floor, a wall or a ceiling runs back to a rear wall the two are joined: beside a tunnel's mouth
/// and at the way out of a room too, where the wall ends and the section runs straight on.
void backed(const Shape& shape, const buildings::Building& building) {
    double joined = 0, open = 0;
    for (const auto& patch : shape.patches) {
        if (patch.role != Role::Floor && patch.role != Role::Wall && patch.role != Role::Ceiling) {
            continue;
        }
        for (auto k = patch.border; k < patch.border + patch.borders; ++k) {
            const auto a = cornerOf(shape, shape.borders[k], false),
                       b = cornerOf(shape, shape.borders[k], true);
            const auto middle = (a + b) * .5;
            const bool wall = std::ranges::any_of(building.interior, [&](const buildings::Interior& inside) {
                std::vector<geometry::LabelledRing> rings;
                for (const auto& ring : inside.rings) {
                    rings.push_back(geometry::labelled(ring, 0));
                }
                return std::abs(a.z - inside.depthM) < 1e-6 && std::abs(b.z - inside.depthM) < 1e-6 &&
                       geometry::covers(rings, {middle.x, middle.y});
            });
            // In the corners of a doorway the cove folds over itself.
            const bool doorway = std::ranges::any_of(building.openings, [&](const buildings::Cut& cut) {
                return middle.x > cut.box.left - .7 && middle.x < cut.box.right + .7 &&
                       middle.y > cut.box.top - .7 && middle.y < cut.box.bottom + .7;
            });
            if (wall && !doorway) {
                (shape.borders[k].twin == none ? open : joined) += math::length(b - a);
            }
        }
    }
    require(joined > 1 && open < .02 * joined, "what runs back to a rear wall is joined to it");
    std::printf("%.1f m of rear walls joined, %.2f m not, ", joined, open);
}
/// From the floor of every room to that of every other of the same building, whatever lies between them.
void rooms(const std::shared_ptr<const Shape>& shape, const buildings::Building& building) {
    Surfaces world;
    const auto instance = world.add(shape);
    std::vector<SurfaceRef> floors;
    for (const auto& id : building.rooms) {
        const auto floor = std::ranges::find(building.floors, id, &Path::id);
        if (floor == building.floors.end()) {
            continue;
        }
        const auto a = floor->points.front(), b = floor->points.back();
        const auto found = projectAny(*shape, {(a.x + b.x) / 2, (a.y + b.y) / 2, 1.5}, .1);
        if (found.found) {
            floors.push_back({instance, found.patch, found.cursor, found.uv});
        }
    }
    int gone = 0;
    for (const auto& from : floors) {
        for (const auto& to : floors) {
            if (from == to) {
                continue;
            }
            GrowthRules rules;
            rules.seed = 11;
            Growth growth;
            growth.setRules(rules);
            growth.plant(world, from, {1, 0, 0});
            growth.setGoal(world, to);
            const double way = growth.route().from(world, from).distanceM;
            run(growth, world, 3 * way + 10);
            ++gone;
            require(growth.state() == GrowthState::Reached && growth.lengthM() < 1.5 * way + 1,
                    "a tip gets from any room to any other of its building");
        }
    }
    std::printf("%d times from room to room, ", gone);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "rhizome_building_tests <level.json> <room or tunnel>\n");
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
        const auto called = [&](const auto& id) { return std::string(id.begin(), id.end()) == wanted; };
        if (std::ranges::none_of(building.rooms, called) && std::ranges::none_of(building.tunnels, called)) {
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
        forks(shape);
        free(shape);
        supported(*shape, building);
        passages(shape, building);
        backed(*shape, building);
        rooms(shape, building);
        for (const auto& recipe : recipes) {
            if (wanted == recipe.room) {
                shown(shape, recipe);
            }
        }
        std::printf("%s: %zu patches, %zu KB, ", argv[2], shape->patches.size(), shape->report.bytes / 1024);
    }
    require(found, "the level has the room or the tunnel");
    std::printf("%d checks, %d failed\n", require.checks, require.failed);
    return require.failed ? 1 : 0;
}
