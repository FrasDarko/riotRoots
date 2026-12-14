#include "terrainCurves.hpp"

#include "riot/procgen/terrain/core.hpp"
#include "riot/procgen/terrain/layout.hpp"

#include <algorithm>
#include <cmath>

namespace foundry {
namespace {
using riot::WorldPoint;
using riot::organic::Ring;

// The prototype's editor measures in generator units; these are its constants in metres.
constexpr double unit = 1 / riot::terrainUnitsPerMetre;
constexpr double topMargin = 10 * unit;    // a curve keeps this far below the top of the area
constexpr double strokeAdvance = 2 * unit; // a trail point counts when it moves this far right
constexpr double shortestStroke = 30 * unit;
constexpr size_t mostStrokePoints = 24;
constexpr double spacing = riot::minimumPointSpacingM;

double perpendicular(WorldPoint p, WorldPoint a, WorldPoint b) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
    return std::abs((p.x - a.x) * dy - (p.y - a.y) * dx) / (length > 0 ? length : 1);
}

/// Ramer-Douglas-Peucker: the fewest points that stay within `epsilon` of the trail.
void simplify(const Ring& points, size_t first, size_t last, double epsilon, Ring& out) {
    size_t farthest = first;
    double distance = 0;
    for (size_t i = first + 1; i < last; ++i) {
        const double d = perpendicular(points[i], points[first], points[last]);
        if (d > distance) {
            distance = d;
            farthest = i;
        }
    }
    if (distance <= epsilon) {
        out.push_back(points[last]);
        return;
    }
    simplify(points, first, farthest, epsilon, out);
    simplify(points, farthest, last, epsilon, out);
}

Ring simplified(const Ring& points, double epsilon) {
    Ring out{points.front()};
    simplify(points, 0, points.size() - 1, epsilon, out);
    return out;
}

riot::terrain::core::MonotoneSampler sampler(const Ring& points) {
    std::vector<riot::terrain::Point> nodes;
    nodes.reserve(points.size());
    for (const WorldPoint p : points) {
        nodes.push_back({p.x, p.y});
    }
    return riot::terrain::core::MonotoneSampler(nodes);
}
} // namespace

WorldPoint clampToTerrain(const riot::TerrainBrief& brief, WorldPoint point) {
    const auto& area = brief.area;
    return {std::clamp(point.x, area.left, area.right),
            std::clamp(point.y, std::min(area.top + topMargin, brief.groundY), brief.groundY)};
}

Ring strokeToCurve(const Ring& trail, const riot::TerrainBrief& brief) {
    if (trail.size() < 2) {
        return {};
    }
    Ring forward = trail;
    if (forward.back().x < forward.front().x) {
        std::ranges::reverse(forward);
    }
    // A walkable surface is a function of x: keep only the progress to the right.
    Ring progress{forward.front()};
    for (const WorldPoint p : forward) {
        if (p.x > progress.back().x + strokeAdvance) {
            progress.push_back(p);
        }
    }
    if (progress.size() < 2 || progress.back().x - progress.front().x < shortestStroke) {
        return {};
    }
    Ring curve = simplified(progress, 5 * unit);
    for (double epsilon = 8 * unit; curve.size() > mostStrokePoints; epsilon *= 1.5) {
        curve = simplified(progress, epsilon);
    }
    // Clamping can push points at the edges onto the same X: keep the first of such a group.
    Ring result;
    for (const WorldPoint p : curve) {
        const WorldPoint q = clampToTerrain(brief, p);
        if (result.empty() || q.x >= result.back().x + spacing) {
            result.push_back(q);
        }
    }
    return result.size() >= 2 ? result : Ring{};
}

std::optional<CurvePoint> hitCurvePoint(const riot::TerrainBrief& brief, WorldPoint point, double tolerance,
                                        std::optional<size_t> preferred) {
    std::optional<CurvePoint> best;
    double nearest = tolerance;
    for (size_t c = 0; c < brief.curves.size(); ++c) {
        const auto& points = brief.curves[c].points;
        for (size_t i = 0; i < points.size(); ++i) {
            const double d =
                std::hypot(points[i].x - point.x, points[i].y - point.y) - (preferred == c ? 0.01 * unit : 0);
            if (d < nearest) {
                nearest = d;
                best = CurvePoint{c, i};
            }
        }
    }
    return best;
}

std::optional<size_t> hitCurve(const riot::TerrainBrief& brief, WorldPoint point, double tolerance) {
    std::optional<size_t> best;
    double nearest = tolerance;
    for (size_t c = 0; c < brief.curves.size(); ++c) {
        const auto& points = brief.curves[c].points;
        if (points.size() < 2 || point.x < points.front().x || point.x > points.back().x) {
            continue;
        }
        const double d = std::abs(sampler(points)(point.x) - point.y);
        if (d < nearest) {
            nearest = d;
            best = c;
        }
    }
    return best;
}

void moveCurvePoint(riot::TerrainBrief& brief, CurvePoint point, WorldPoint position) {
    auto& points = brief.curves.at(point.curve).points;
    WorldPoint p = clampToTerrain(brief, position);
    if (point.index > 0) {
        p.x = std::max(p.x, points[point.index - 1].x + spacing);
    }
    if (point.index + 1 < points.size()) {
        p.x = std::min(p.x, points[point.index + 1].x - spacing);
    }
    points.at(point.index) = p;
}

std::optional<size_t> addCurvePoint(riot::TerrainBrief& brief, size_t curve, WorldPoint position) {
    auto& points = brief.curves.at(curve).points;
    const WorldPoint p = clampToTerrain(brief, position);
    const auto at = std::ranges::upper_bound(points, p.x, {}, &WorldPoint::x);
    if ((at != points.end() && at->x - p.x < spacing) ||
        (at != points.begin() && p.x - (at - 1)->x < spacing)) {
        return std::nullopt;
    }
    const auto index = at - points.begin();
    points.insert(at, p);
    return size_t(index);
}

bool removeCurvePoint(riot::TerrainBrief& brief, CurvePoint point) {
    auto& points = brief.curves.at(point.curve).points;
    if (points.size() > 2) {
        points.erase(points.begin() + std::ptrdiff_t(point.index));
        return false;
    }
    brief.curves.erase(brief.curves.begin() + std::ptrdiff_t(point.curve));
    return true;
}

std::vector<WorldPoint> joinedEnds(const riot::TerrainBrief& brief) {
    std::vector<riot::terrain::core::MonotoneSampler> samplers;
    for (const auto& curve : brief.curves) {
        samplers.push_back(sampler(curve.points));
    }
    std::vector<WorldPoint> joined;
    for (size_t a = 0; a < brief.curves.size(); ++a) {
        for (const WorldPoint end : {brief.curves[a].points.front(), brief.curves[a].points.back()}) {
            for (size_t b = 0; b < brief.curves.size(); ++b) {
                const auto& other = brief.curves[b].points;
                if (b == a || end.x < other.front().x || end.x > other.back().x) {
                    continue;
                }
                const double y = samplers[b](end.x);
                if (std::abs(y - end.y) < riot::terrain::layout::JOIN * unit) {
                    joined.push_back({end.x, y});
                }
            }
        }
    }
    return joined;
}

std::vector<Ring> collisionOutline(const riot::LevelTerrain& terrain) {
    std::vector<Ring> rings;
    rings.reserve(terrain.description.collision.rings.size());
    for (const auto& flat : terrain.description.collision.rings) {
        Ring& ring = rings.emplace_back();
        ring.reserve(flat.size() / 2);
        for (size_t i = 0; i + 1 < flat.size(); i += 2) {
            ring.push_back(terrain.toMetres(flat[i], flat[i + 1]));
        }
    }
    return rings;
}

Ring sampleCurve(const Ring& points, double step, double groundY) {
    Ring line;
    if (points.size() < 2) { // nothing to interpolate; still keep the points above the ground line
        for (const WorldPoint p : points) {
            line.push_back({p.x, std::min(groundY, p.y)});
        }
        return line;
    }
    const auto height = sampler(points);
    const double first = points.front().x, last = points.back().x;
    const auto count = size_t(std::ceil((last - first) / std::max(step, spacing)));
    line.reserve(count + 1);
    for (size_t i = 0; i < count; ++i) {
        const double x = first + (last - first) * double(i) / double(count);
        line.push_back({x, std::min(groundY, height(x))});
    }
    line.push_back({last, std::min(groundY, points.back().y)});
    return line;
}
} // namespace foundry
