#include "prkos/level/levelTerrain.hpp"

#include "prkos/procgen/terrain/build.hpp"
#include "prkos/procgen/terrain/merge.hpp"
#include "prkos/procgen/terrain/plates.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <set>
#include <stdexcept>
#include <thread>

namespace prkos {
namespace {
using terrain::layout::PARAM_FIELDS;

/// The highest extent the generator is given, metres: it holds a rock of
/// terrainMaximumRiseM with its headroom, depth and rounding.
constexpr double maximumHeightM = 150;

const TerrainControl& control(std::string_view name) {
    for (const TerrainControl& c : terrainControls) {
        if (c.name == name) {
            return c;
        }
    }
    throw std::invalid_argument("unknown terrain parameter '" + std::string(name) + "'");
}
/// The control of a parameter a curve may set.
const TerrainControl& curveControl(std::string_view name) {
    for (const TerrainControl& c : terrainCurveControls) {
        if (c.name == name) {
            return c;
        }
    }
    throw std::invalid_argument("'" + std::string(name) + "' is not a terrain parameter a curve may set");
}
/// The member of the generator's parameter block behind a name.
double terrain::layout::Params::* field(std::string_view name) {
    for (const terrain::layout::ParamField& f : PARAM_FIELDS) {
        if (f.name == name) {
            return f.field;
        }
    }
    throw std::invalid_argument("unknown terrain parameter '" + std::string(name) + "'");
}

double millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

/// A generator ring `[x0, y0, x1, y1, ...]` as metric vertices.
Ring metricRing(const LevelTerrain& T, const terrain::Ring& ring) {
    Ring points;
    points.reserve(ring.size() / 2);
    for (size_t i = 0; i + 1 < ring.size(); i += 2) {
        points.push_back(T.toMetres(ring[i], ring[i + 1]));
    }
    return points;
}

/// The collision outlines as solid regions: every ring that encloses rock
/// becomes an exterior, every ring that encloses air (negative area) a hole of
/// the smallest exterior around it.
std::vector<SolidRegion> solidRegions(const LevelTerrain& T) {
    struct Outer {
        double area;
        Ring ring;
        std::vector<Ring> holes;
    };
    std::vector<Outer> outers;
    std::vector<Ring> holes;
    for (const terrain::Ring& ring : T.description.collision.rings) {
        if (ring.size() < 6) {
            continue;
        }
        const double area = terrain::core::ringArea(ring);
        if (area > 0) {
            outers.push_back({area, metricRing(T, ring), {}});
        } else if (area < 0) {
            holes.push_back(metricRing(T, ring));
        }
    }
    for (Ring& hole : holes) {
        Outer* owner = nullptr;
        for (Outer& outer : outers) {
            if ((!owner || outer.area < owner->area) && insidePolygon(hole.front(), outer.ring)) {
                owner = &outer;
            }
        }
        if (owner) {
            owner->holes.push_back(std::move(hole));
        }
    }
    std::vector<SolidRegion> regions;
    regions.reserve(outers.size());
    for (Outer& outer : outers) {
        regions.push_back(solidRegion(std::move(outer.ring), std::move(outer.holes)));
    }
    // a stable order, so a region keeps its key while its neighbours change
    std::ranges::stable_sort(regions, [](const SolidRegion& a, const SolidRegion& b) {
        return a.bounds.left != b.bounds.left ? a.bounds.left < b.bounds.left : a.bounds.top < b.bounds.top;
    });
    return regions;
}

/// A walkable line of the generator as a level path: metres, strictly
/// increasing X. The generator bridges short risers, which may be vertical;
/// such a step becomes a steep piece of the path.
Ring walkPath(const LevelTerrain& T, const terrain::Polyline& line) {
    Ring points;
    for (size_t i = 0; i + 1 < line.size(); i += 2) {
        const WorldPoint p = T.toMetres(line[i], line[i + 1]);
        if (points.empty() || p.x >= points.back().x + minimumPointSpacingM) {
            points.push_back(p);
        } else if (points.size() > 1) {
            points.back().y = p.y; // the top of a riser replaces its foot
        }
    }
    return mergeCollinear(points);
}

Id numbered(std::u16string_view prefix, size_t number) {
    Id id(prefix);
    for (const char c : std::to_string(number)) {
        id += static_cast<char16_t>(c);
    }
    return id;
}

/// The stretch the rock of a curve may take, metres: from its first point to its
/// last, with room for the benches of a free end high above the ground
/// (terrain::layout::TIERS), and its highest point.
struct Span {
    double left, right, top;
};
Span curveSpan(const TerrainBrief& brief, const Path& curve) {
    Span span{INFINITY, -INFINITY, INFINITY};
    for (const WorldPoint p : curve.points) {
        span.top = std::min(span.top, p.y);
    }
    if (curve.points.empty()) {
        return span;
    }
    const double share = brief.curveParameter(curve.id, "tiers");
    const auto reach = [&](WorldPoint end) {
        const double drop = (brief.groundY - end.y) * terrainUnitsPerMetre;
        const double units = terrain::layout::tierReach(drop, share);
        return units > 0 ? (units + terrain::layout::TIERS.edge) / terrainUnitsPerMetre : 0.0;
    };
    const auto [first, last] = std::ranges::minmax(curve.points, {}, &WorldPoint::x);
    span.left = first.x - reach(first);
    span.right = last.x + reach(last);
    return span;
}
double blockDown(double v) {
    return std::floor(v / terrainBlockM) * terrainBlockM;
}
double blockUp(double v) {
    return std::ceil(v / terrainBlockM) * terrainBlockM;
}

/// Where the pieces of a terrain lie and which curves each holds (see
/// TerrainPiece): the groups of curves whose rock may touch, and the plain
/// ground between them, from left to right across the extent.
struct PiecePlan {
    Bounds box;
    std::vector<size_t> curves;
};
std::vector<PiecePlan> planPieces(const TerrainBrief& brief, const Bounds& extent) {
    struct Group {
        double left, right, top;
        std::vector<size_t> curves;
    };
    std::vector<Group> groups;
    for (size_t c = 0; c < brief.curves.size(); c++) {
        const Span span = curveSpan(brief, brief.curves[c]);
        if (span.left <= span.right) {
            groups.push_back({span.left, span.right, span.top, {c}});
        }
    }
    std::ranges::stable_sort(groups, {}, &Group::left);
    // a group's world: terrainMarginM of ground beyond its rock on both sides, in whole blocks; groups
    // whose worlds would overlap are one
    const auto boxOf = [&](const Group& g) {
        return Bounds{.left = blockDown(g.left - terrainMarginM),
                      .right = blockUp(g.right + terrainMarginM),
                      .top = blockDown(std::min(g.top, brief.groundY) - terrainHeadroomM),
                      .bottom = extent.bottom};
    };
    std::vector<Group> merged;
    for (Group& g : groups) {
        if (!merged.empty() && boxOf(g).left < boxOf(merged.back()).right) {
            Group& m = merged.back();
            m.right = std::max(m.right, g.right);
            m.top = std::min(m.top, g.top);
            m.curves.insert(m.curves.end(), g.curves.begin(), g.curves.end());
        } else {
            merged.push_back(std::move(g));
        }
    }
    std::vector<PiecePlan> plans;
    const double groundTop = blockDown(brief.groundY - terrainHeadroomM);
    double x = extent.left;
    const auto ground = [&](double right) {
        if (right > x) {
            plans.push_back({{.left = x, .right = right, .top = groundTop, .bottom = extent.bottom}, {}});
        }
    };
    for (Group& g : merged) {
        const Bounds box = boxOf(g);
        ground(box.left);
        std::ranges::sort(g.curves);
        plans.push_back({box, std::move(g.curves)});
        x = box.right;
    }
    ground(extent.right);
    return plans;
}

/// The brief of a piece: the terrain's seed and parameters, its curves and theirs.
TerrainBrief pieceBrief(const TerrainBrief& brief, const PiecePlan& plan) {
    TerrainBrief piece;
    piece.seed = brief.seed;
    piece.groundY = brief.groundY;
    piece.parameters = brief.parameters;
    piece.look = brief.look.forBuild(); // the colours of a rock are none of its pieces' business
    for (const size_t c : plan.curves) {
        const Path& curve = brief.curves[c];
        piece.curves.push_back(curve);
        if (const auto own = brief.curveParameters.find(curve.id); own != brief.curveParameters.end()) {
            piece.curveParameters.insert(*own);
        }
    }
    return piece;
}

/// Generate one piece in its own world.
TerrainPiece generatePiece(TerrainBrief brief, const Bounds& box, double rise, TerrainDetail detail) {
    TerrainPiece piece{std::move(brief), box, rise, detail, {}};
    const TerrainBrief& b = piece.brief;
    terrain::layout::Params params;
    for (const auto& [name, value] : b.parameters) {
        params.*field(name) = value;
    }
    params.seed = b.seed;
    params.width = (box.right - box.left) * terrainUnitsPerMetre;
    params.height = (box.bottom - box.top) * terrainUnitsPerMetre;
    params.ground = (b.groundY - box.top) * terrainUnitsPerMetre;
    std::vector<terrain::layout::Curve> curves;
    std::vector<terrain::layout::CurveParams> own(b.curves.size());
    curves.reserve(b.curves.size());
    for (const Path& path : b.curves) {
        terrain::layout::Curve curve;
        curve.reserve(path.points.size());
        for (const WorldPoint p : path.points) {
            curve.push_back(
                {(p.x - box.left) * terrainUnitsPerMetre, (p.y - box.top) * terrainUnitsPerMetre});
        }
        if (const auto set = b.curveParameters.find(path.id); set != b.curveParameters.end()) {
            for (const terrain::layout::CurveParamField& f : terrain::layout::CURVE_PARAM_FIELDS) {
                if (const auto value = set->second.find(std::string(f.name)); value != set->second.end()) {
                    own[curves.size()].*f.field = value->second;
                }
            }
        }
        curves.push_back(std::move(curve));
    }
    const terrain::layout::Layout layout = terrain::layout::generate(curves, params, own);
    terrain::BuildOptions options =
        detail == TerrainDetail::Preview ? terrain::previewOptions() : terrain::BuildOptions{};
    // The walkable plates show walkFrontM of their top face in front of the walk line.
    static_assert(terrain::BuildOptions{}.dTop / 2 / terrainUnitsPerMetre == walkFrontM);
    options.projection.py = rise;
    // The look is tied to the level's world: the piece's corner in metres and the curves' identities.
    options.visual = b.look.params;
    options.worldOriginM = {box.left, box.top};
    options.surfaceIds.reserve(b.curves.size());
    for (const Path& path : b.curves) {
        options.surfaceIds.push_back(terrainSurfaceId(path.id));
    }
    piece.rock = terrain::build(layout, options);
    return piece;
}

/// Run `work(0)` to `work(count - 1)` on up to as many threads as the machine
/// has, each index once; rethrow the first exception one of them threw.
template <class Work> void inParallel(size_t count, const Work& work) {
    const size_t threads = std::min<size_t>(count, std::max(1u, std::thread::hardware_concurrency()));
    if (threads <= 1) {
        for (size_t i = 0; i < count; i++) {
            work(i);
        }
        return;
    }
    std::atomic<size_t> next{0};
    std::exception_ptr failure;
    std::atomic_flag failed;
    {
        std::vector<std::jthread> pool;
        pool.reserve(threads);
        for (size_t t = 0; t < threads; t++) {
            pool.emplace_back([&] {
                for (size_t i = next++; i < count; i = next++) {
                    try {
                        work(i);
                    } catch (...) {
                        if (!failed.test_and_set()) {
                            failure = std::current_exception();
                        }
                    }
                }
            });
        }
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
}
} // namespace

std::uint64_t terrainSurfaceId(const Id& curve) {
    std::uint64_t hash = 14695981039346656037ull; // FNV-1a, 64 bit
    constexpr std::uint64_t prime = 1099511628211ull;
    for (const char16_t unit : curve) {
        hash = (hash ^ (unit & 0xffu)) * prime;
        hash = (hash ^ (unit >> 8)) * prime;
    }
    return hash;
}

double TerrainBrief::parameter(std::string_view name) const {
    const auto member = field(control(name).name);
    const auto authored = parameters.find(std::string(name));
    return authored != parameters.end() ? authored->second : terrain::layout::DEFAULTS.*member;
}

void TerrainBrief::setParameter(std::string_view name, double value) {
    const auto member = field(control(name).name);
    if (value == terrain::layout::DEFAULTS.*member) {
        parameters.erase(std::string(name));
    } else {
        parameters[std::string(name)] = value;
    }
}

bool TerrainBrief::setsCurveParameter(const Id& curve, std::string_view name) const {
    const auto own = curveParameters.find(curve);
    return own != curveParameters.end() && own->second.contains(std::string(name));
}

double TerrainBrief::curveParameter(const Id& curve, std::string_view name) const {
    curveControl(name); // throws for a name that is not a curve control
    if (const auto own = curveParameters.find(curve); own != curveParameters.end()) {
        if (const auto value = own->second.find(std::string(name)); value != own->second.end()) {
            return value->second;
        }
    }
    // a parameter only a curve has: the rock as the rest of the terrain has it (holes and tiers 1, an
    // open gallery: dark 0)
    const bool shared =
        std::ranges::find(terrainControls, name, &TerrainControl::name) != terrainControls.end();
    return shared ? parameter(name) : name == "dark" ? 0 : 1;
}

void TerrainBrief::setCurveParameter(const Id& curve, std::string_view name, double value) {
    curveControl(name);
    curveParameters[curve][std::string(name)] = value;
}

void TerrainBrief::validate() const {
    finish.validate();
    const auto fail = [](const std::string& what) { throw std::invalid_argument("terrain: " + what); };
    if (!isResolvableCoordinate(groundY)) {
        fail("the ground line must be a finite coordinate");
    }
    std::set<Id> ids;
    for (const Path& curve : curves) {
        const std::string name = idText(curve.id);
        if (curve.id.empty() || !ids.insert(curve.id).second) {
            fail("every curve needs an identifier of its own ('" + name + "')");
        }
        if (curve.points.size() < 2) {
            fail("curve '" + name + "' needs at least two points");
        }
        for (size_t i = 0; i < curve.points.size(); i++) {
            const WorldPoint p = curve.points[i];
            if (!isResolvableCoordinate(p.x) || !isResolvableCoordinate(p.y)) {
                fail("curve '" + name + "' has a point that is not a finite coordinate");
            }
            if (i > 0 && !(p.x >= curve.points[i - 1].x + minimumPointSpacingM)) {
                fail("the points of curve '" + name + "' must run from left to right");
            }
            if (!(p.y >= groundY - terrainMaximumRiseM)) {
                fail("curve '" + name + "' rises more than 120 metres above the ground line");
            }
        }
    }
    for (const auto& [name, value] : parameters) {
        const TerrainControl& c = control(name);
        if (!(value >= c.minimum && value <= c.maximum)) {
            fail("parameter '" + name + "' is outside its range");
        }
    }
    if (look.params.visualVersion != terrain::legacyVisualVersion &&
        look.params.visualVersion != terrain::ochreVisualVersion) {
        fail("the look has a version that is not known");
    }
    if (look.isOchre()) {
        for (const LookControl& c : terrainLookControls) {
            if (!(look.params.*c.field >= c.minimum && look.params.*c.field <= c.maximum)) {
                fail("look parameter '" + std::string(c.name) + "' is outside its range");
            }
        }
        if (look.params.paletteId >= terrain::PALETTES.size()) {
            fail("the palette is not one of the presets");
        }
    }
    for (const auto& [curve, own] : curveParameters) {
        if (!ids.contains(curve)) {
            fail("there is no curve '" + idText(curve) + "' to set parameters for");
        }
        for (const auto& [name, value] : own) {
            const TerrainControl& c = curveControl(name);
            if (!(value >= c.minimum && value <= c.maximum)) {
                fail("parameter '" + name + "' of curve '" + idText(curve) + "' is outside its range");
            }
        }
    }
}

Bounds terrainExtent(const TerrainBrief& brief, const std::optional<Bounds>& content) {
    double left = INFINITY, right = -INFINITY, top = brief.groundY, bottom = brief.groundY;
    for (const Path& curve : brief.curves) {
        const Span span = curveSpan(brief, curve);
        left = std::min(left, span.left), right = std::max(right, span.right), top = std::min(top, span.top);
    }
    if (content) {
        left = std::min(left, content->left), right = std::max(right, content->right);
        bottom = std::max(bottom, content->bottom);
    }
    if (!(left <= right)) {
        left = right = 0;
    }
    return {.left = blockDown(left - terrainMarginM),
            .right = blockUp(right + terrainMarginM),
            .top = blockDown(top - terrainHeadroomM),
            .bottom = blockUp(bottom + terrainDepthM)};
}

bool LevelTerrain::solid(WorldPoint point) const {
    const Bounds& a = extent;
    if (!(point.x >= a.left && point.x <= a.right && point.y >= a.top && point.y <= a.bottom)) {
        return false;
    }
    const terrain::Point p = toUnits(point);
    return collider.solid(p.x, p.y);
}

std::shared_ptr<const LevelTerrain> generateTerrain(const TerrainBrief& brief, TerrainDetail detail,
                                                    const LevelTerrain* previous, const Perspective& view,
                                                    const std::optional<Bounds>& content) {
    brief.validate();
    const Bounds extent = terrainExtent(brief, content);
    const auto metres = [](double v) { return std::to_string(int(std::lround(v))); };
    if (!(extent.right - extent.left <= terrainMaximumWidthM)) {
        throw std::invalid_argument("terrain: the rock and the level around it would be " +
                                    metres(extent.right - extent.left) + " metres wide; at most " +
                                    metres(terrainMaximumWidthM) + " are possible");
    }
    if (!(extent.bottom - extent.top <= maximumHeightM)) {
        throw std::invalid_argument("terrain: the rock and the level below it would be " +
                                    metres(extent.bottom - extent.top) +
                                    " metres high; at most 150 are possible");
    }
    if (!view.valid()) {
        throw std::invalid_argument("The view's rise or sun angle is outside its range");
    }
    auto result = std::make_shared<LevelTerrain>();
    LevelTerrain& T = *result;
    T.brief = brief;
    T.extent = extent;
    T.view = view;
    T.detail = detail;

    // the pieces: taken over from the terrain this one replaces where nothing about them changed (a Full
    // piece serves a Preview too), the others generated, on several threads at once
    auto start = std::chrono::steady_clock::now();
    const std::vector<PiecePlan> plans = planPieces(brief, extent);
    std::vector<std::shared_ptr<const TerrainPiece>> pieces(plans.size());
    std::vector<TerrainBrief> briefs;
    std::vector<size_t> missing;
    for (size_t p = 0; p < plans.size(); p++) {
        briefs.push_back(pieceBrief(brief, plans[p]));
        if (previous) {
            for (const std::shared_ptr<const TerrainPiece>& old : previous->pieces) {
                if (old->box == plans[p].box && old->rise == view.rise && old->brief == briefs[p] &&
                    (old->detail == detail || old->detail == TerrainDetail::Full)) {
                    pieces[p] = old;
                    break;
                }
            }
        }
        if (!pieces[p]) {
            missing.push_back(p);
        }
    }
    inParallel(missing.size(), [&](size_t m) {
        const size_t p = missing[m];
        pieces[p] =
            std::make_shared<const TerrainPiece>(generatePiece(briefs[p], plans[p].box, view.rise, detail));
    });
    T.pieces = std::move(pieces);
    T.piecesBuilt = missing.size();
    T.piecesMs = millisecondsSince(start);

    start = std::chrono::steady_clock::now();
    std::vector<terrain::Placed> placed;
    for (const std::shared_ptr<const TerrainPiece>& piece : T.pieces) {
        placed.push_back({&piece->rock, (piece->box.left - extent.left) * terrainUnitsPerMetre,
                          (piece->box.top - extent.top) * terrainUnitsPerMetre});
    }
    T.description = terrain::merge(placed, {.width = (extent.right - extent.left) * terrainUnitsPerMetre,
                                            .height = (extent.bottom - extent.top) * terrainUnitsPerMetre,
                                            .ground = (brief.groundY - extent.top) * terrainUnitsPerMetre});
    terrain::scene::Options lighting;
    lighting.lightAngle = view.sunDeg;
    // the colours of the look reach the painter through the scene (the pieces keep only what built them)
    lighting.look = brief.look.params;
    lighting.colours = brief.look.colours;
    T.scene = terrain::scene::build(T.description, lighting);
    if (!brief.unsupportedFinish) {
        T.scene.finish = brief.finish;
        T.scene.finishFrame = {extent.left, extent.top};
    }
    // The walkable plates' fronts differ by a unit or two: the middle one. Without any, where the rock's
    // own convention puts them, just in front of the body.
    std::vector<double> fronts;
    for (const terrain::Plate& plate : T.description.parts.plates) {
        if (plate.kind == terrain::PlateKind::Cap) {
            fronts.push_back(plate.z);
        }
    }
    T.frontZ = terrain::BODY.z - *terrain::plates::BEDS.lip;
    if (!fronts.empty()) {
        std::ranges::nth_element(fronts, fronts.begin() + std::ptrdiff_t(fronts.size() / 2));
        T.frontZ = fronts[fronts.size() / 2];
    }
    T.collider = terrain::Collider(T.description);
    T.joinMs = millisecondsSince(start);

    if (detail == TerrainDetail::Full) {
        start = std::chrono::steady_clock::now();
        size_t number = 0;
        for (SolidRegion& region : solidRegions(T)) {
            const Id key = numbered(u"terrain-", ++number);
            std::shared_ptr<const SolidRegion> shared;
            if (previous) {
                const auto old = previous->ground.solids.find(key);
                if (old != previous->ground.solids.end() && *old->second == region) {
                    shared = old->second;
                }
            }
            T.ground.solids[key] = shared ? shared : std::make_shared<const SolidRegion>(std::move(region));
        }
        number = 0;
        for (const terrain::Polyline& line : T.description.walkable.lines) {
            Ring points = walkPath(T, line);
            if (points.size() >= 2) {
                T.ground.walks.push_back({numbered(u"terrain-walk-", ++number), std::move(points)});
            }
        }
        T.surveyMs = millisecondsSince(start);
    }
    return result;
}
} // namespace prkos
