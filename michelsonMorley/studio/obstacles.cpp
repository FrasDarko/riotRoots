#include "studio/obstacles.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace michelsonMorley {
namespace {
constexpr double pi = 3.141592653589793;
constexpr double degree = pi / 180;
/// Smallest size a handle may drag a dimension to: a millimetre, so a box never folds through zero.
constexpr double smallestM = .001;

WorldPoint rotated(WorldPoint p, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    return {p.x * c - p.y * s, p.x * s + p.y * c};
}

bool finite(WorldPoint p) {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

std::string number(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

SolidPart quad(double left, double top, double right, double bottom) {
    return {PartKind::Quad, {{left, top}, {right, top}, {right, bottom}, {left, bottom}}, 0};
}

double distanceToSegment(WorldPoint p, WorldPoint a, WorldPoint b) {
    const double ax = b.x - a.x, ay = b.y - a.y;
    const double len2 = ax * ax + ay * ay;
    const double t = len2 > 0 ? std::clamp(((p.x - a.x) * ax + (p.y - a.y) * ay) / len2, 0., 1.) : 0.;
    return std::hypot(p.x - (a.x + ax * t), p.y - (a.y + ay * t));
}

double cross(WorldPoint o, WorldPoint a, WorldPoint b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

bool onSegment(WorldPoint a, WorldPoint b, WorldPoint p) {
    return std::min(a.x, b.x) <= p.x && p.x <= std::max(a.x, b.x) && std::min(a.y, b.y) <= p.y &&
           p.y <= std::max(a.y, b.y);
}

bool segmentsCross(WorldPoint a, WorldPoint b, WorldPoint c, WorldPoint d) {
    const double d1 = cross(c, d, a), d2 = cross(c, d, b), d3 = cross(a, b, c), d4 = cross(a, b, d);
    if (((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0))) {
        return true;
    }
    // Touching or overlapping along a line also counts: the ring would not be simple.
    return (d1 == 0 && onSegment(c, d, a)) || (d2 == 0 && onSegment(c, d, b)) ||
           (d3 == 0 && onSegment(a, b, c)) || (d4 == 0 && onSegment(a, b, d));
}

/// The local box of a block, a slit wall or a grating: left, top, width, height.
struct Box {
    double left, top, width, height;
};
Box gratingBox(const Shape& s) {
    const double across = s.bars * s.barThicknessM + std::max(0, s.bars - 1) * s.spacingM + 2 * s.frameM;
    const double along = s.lengthM + 2 * s.frameM;
    const double w = s.barDirection == BarDirection::Vertical ? across : along;
    const double h = s.barDirection == BarDirection::Vertical ? along : across;
    return {-s.anchor.x * w, -s.anchor.y * h, w, h};
}
Box shapeBox(const Shape& s) {
    if (s.kind == ShapeKind::Grating) {
        return gratingBox(s);
    }
    return {-s.anchor.x * s.widthM, -s.anchor.y * s.heightM, s.widthM, s.heightM};
}

double snapped(double v, double snapM) {
    return snapM > 0 ? std::round(v / snapM) * snapM : v;
}
} // namespace

WorldPoint placePoint(const ScenePose& pose, WorldPoint local) {
    const WorldPoint r = rotated(local, pose.rotationDeg * degree);
    return {pose.position.x + r.x, pose.position.y + r.y};
}

ScenePose composePose(const ScenePose& parent, const ScenePose& child) {
    return {placePoint(parent, child.position), parent.rotationDeg + child.rotationDeg};
}

const char* shapeKindName(ShapeKind kind) {
    switch (kind) {
    case ShapeKind::Block:
        return "block";
    case ShapeKind::Disc:
        return "disc";
    case ShapeKind::Segment:
        return "segment";
    case ShapeKind::Polygon:
        return "polygon";
    case ShapeKind::Grating:
        return "grating";
    case ShapeKind::SlitWall:
        return "slitWall";
    }
    return "block";
}

std::optional<SlitLayout> slitLayout(double lengthM, int slits, double gapM, std::vector<ShapeIssue>* issues,
                                     bool alongWidth) {
    std::vector<ShapeIssue> found;
    const char* lengthField = alongWidth ? "widthM" : "heightM";
    const std::string lengthName = alongWidth ? "width" : "height";
    if (!(lengthM > 0) || !std::isfinite(lengthM)) {
        found.push_back(
            {lengthField, "the " + lengthName + " must be above 0 (got " + number(lengthM) + ")"});
    }
    if (slits < 0) {
        found.push_back(
            {"slits", "the number of slits cannot be negative (got " + std::to_string(slits) + ")"});
    }
    if (slits > 0 && (!(gapM > 0) || !std::isfinite(gapM))) {
        found.push_back({"gapM", "with slits the gap must be above 0 (got " + number(gapM) + ")"});
    }
    if (slits > 0 && gapM > 0 && lengthM > 0 && !(slits * gapM < lengthM)) {
        found.push_back({"gapM", std::to_string(slits) + " slits of " + number(gapM) + " m need " +
                                     number(slits * gapM) + " m, which must stay below the wall's " +
                                     lengthName + " of " + number(lengthM) + " m"});
    }
    if (!found.empty()) {
        if (issues) {
            issues->insert(issues->end(), found.begin(), found.end());
        }
        return std::nullopt;
    }
    // Work order 05.2: n + 1 equal parts h = (L - n g) / (n + 1); part i from i (h + g) to i (h + g) + h.
    SlitLayout layout;
    const int n = slits;
    const double g = n > 0 ? gapM : 0;
    layout.partM = (lengthM - n * g) / (n + 1);
    for (int i = 0; i <= n; ++i) {
        const double begin = i * (layout.partM + g);
        layout.parts.emplace_back(begin, begin + layout.partM);
        if (i < n) {
            layout.openings.emplace_back(begin + layout.partM, begin + layout.partM + g);
        }
    }
    return layout;
}

double ringArea2(const std::vector<WorldPoint>& ring) {
    double a = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const WorldPoint p = ring[i], q = ring[(i + 1) % ring.size()];
        a += p.x * q.y - q.x * p.y;
    }
    return a;
}

bool ringSelfIntersects(const std::vector<WorldPoint>& ring) {
    const std::size_t n = ring.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            // Neighbouring edges share a vertex by construction; only the others may not meet.
            if (j == i + 1 || (i == 0 && j == n - 1)) {
                continue;
            }
            if (segmentsCross(ring[i], ring[(i + 1) % n], ring[j], ring[(j + 1) % n])) {
                return true;
            }
        }
    }
    return false;
}

std::vector<ShapeIssue> checkShape(const Shape& s) {
    std::vector<ShapeIssue> issues;
    auto positive = [&](double v, const char* field, const char* what) {
        if (!(v > 0) || !std::isfinite(v)) {
            issues.push_back({field, std::string(what) + " must be above 0 (got " + number(v) + ")"});
        }
    };
    switch (s.kind) {
    case ShapeKind::Block:
        positive(s.widthM, "widthM", "the width");
        positive(s.heightM, "heightM", "the height");
        break;
    case ShapeKind::Disc:
        positive(s.radiusM, "radiusM", "the radius");
        break;
    case ShapeKind::Segment:
        positive(s.thicknessM, "thicknessM", "the thickness");
        if (!finite(s.from) || !finite(s.to)) {
            issues.push_back({"from", "both ends must be finite points"});
        } else if (std::hypot(s.to.x - s.from.x, s.to.y - s.from.y) < 1e-9) {
            issues.push_back({"to",
                              "the ends coincide: a degenerate segment, which blocks as a disc of its "
                              "thickness",
                              false});
        }
        break;
    case ShapeKind::Polygon: {
        if (s.vertices.size() < 3) {
            issues.push_back({"vertices", "a polygon needs at least three vertices (has " +
                                              std::to_string(s.vertices.size()) + ")"});
            break;
        }
        bool allFinite = true;
        for (std::size_t i = 0; i < s.vertices.size(); ++i) {
            if (!finite(s.vertices[i])) {
                issues.push_back({"vertices/" + std::to_string(i), "not a finite point"});
                allFinite = false;
            }
        }
        if (!allFinite) {
            break;
        }
        for (std::size_t i = 0; i < s.vertices.size(); ++i) {
            const WorldPoint a = s.vertices[i], b = s.vertices[(i + 1) % s.vertices.size()];
            if (std::hypot(b.x - a.x, b.y - a.y) < 1e-9) {
                issues.push_back({"vertices/" + std::to_string((i + 1) % s.vertices.size()),
                                  "this vertex lies on the one before it"});
            }
        }
        if (std::abs(ringArea2(s.vertices)) / 2 < 1e-9) {
            issues.push_back({"vertices", "the vertices enclose no area"});
        } else if (ringSelfIntersects(s.vertices)) {
            issues.push_back({"vertices", "edges of the polygon cross: self-intersecting polygons are not "
                                          "supported"});
        }
        break;
    }
    case ShapeKind::Grating:
        if (s.bars < 1) {
            issues.push_back(
                {"bars", "a grating needs at least one bar (got " + std::to_string(s.bars) + ")"});
        }
        positive(s.barThicknessM, "barThicknessM", "the bar thickness");
        positive(s.lengthM, "lengthM", "the bar length");
        if (s.bars > 1) {
            positive(s.spacingM, "spacingM", "the spacing between bars");
        }
        if (!(s.frameM >= 0) || !std::isfinite(s.frameM)) {
            issues.push_back(
                {"frameM", "the frame must be 0 (none) or wider (got " + number(s.frameM) + ")"});
        }
        break;
    case ShapeKind::SlitWall: {
        positive(s.widthM, "widthM", "the width");
        positive(s.heightM, "heightM", "the height");
        const bool horizontal = s.slitOrientation == SlitOrientation::Horizontal;
        if (s.widthM > 0 && s.heightM > 0) {
            slitLayout(horizontal ? s.heightM : s.widthM, s.slits, s.gapM, &issues, !horizontal);
        }
        break;
    }
    }
    if (!finite(s.anchor) &&
        (s.kind == ShapeKind::Block || s.kind == ShapeKind::SlitWall || s.kind == ShapeKind::Grating)) {
        issues.push_back({"anchor", "the anchor must be a finite point"});
    }
    return issues;
}

bool validShape(const Shape& shape) {
    for (const ShapeIssue& issue : checkShape(shape)) {
        if (issue.error) {
            return false;
        }
    }
    return true;
}

std::vector<SolidPart> localParts(const Shape& s) {
    std::vector<SolidPart> parts;
    if (!validShape(s)) {
        return parts;
    }
    switch (s.kind) {
    case ShapeKind::Block: {
        const Box b = shapeBox(s);
        parts.push_back(quad(b.left, b.top, b.left + b.width, b.top + b.height));
        break;
    }
    case ShapeKind::Disc:
        parts.push_back({PartKind::Disc, {{0, 0}}, s.radiusM});
        break;
    case ShapeKind::Segment:
        parts.push_back({PartKind::Capsule, {s.from, s.to}, s.thicknessM / 2});
        break;
    case ShapeKind::Polygon:
        parts.push_back({PartKind::Polygon, s.vertices, 0});
        break;
    case ShapeKind::Grating: {
        const Box b = shapeBox(s);
        const bool vertical = s.barDirection == BarDirection::Vertical;
        for (int i = 0; i < s.bars; ++i) {
            const double at = s.frameM + i * (s.barThicknessM + s.spacingM);
            if (vertical) {
                parts.push_back(quad(b.left + at, b.top + s.frameM, b.left + at + s.barThicknessM,
                                     b.top + s.frameM + s.lengthM));
            } else {
                parts.push_back(quad(b.left + s.frameM, b.top + at, b.left + s.frameM + s.lengthM,
                                     b.top + at + s.barThicknessM));
            }
        }
        if (s.frameM > 0) {
            const double r = b.left + b.width, bottom = b.top + b.height, f = s.frameM;
            parts.push_back(quad(b.left, b.top, r, b.top + f));
            parts.push_back(quad(b.left, bottom - f, r, bottom));
            parts.push_back(quad(b.left, b.top + f, b.left + f, bottom - f));
            parts.push_back(quad(r - f, b.top + f, r, bottom - f));
        }
        break;
    }
    case ShapeKind::SlitWall: {
        const Box b = shapeBox(s);
        const bool horizontal = s.slitOrientation == SlitOrientation::Horizontal;
        const std::optional<SlitLayout> layout =
            slitLayout(horizontal ? s.heightM : s.widthM, s.slits, s.gapM, nullptr, !horizontal);
        if (!layout) {
            break;
        }
        for (const auto& [begin, end] : layout->parts) {
            if (horizontal) {
                // Measured from the bottom of the wall upwards; the plane's y grows downwards.
                const double bottom = b.top + b.height;
                parts.push_back(quad(b.left, bottom - end, b.left + b.width, bottom - begin));
            } else {
                parts.push_back(quad(b.left + begin, b.top, b.left + end, b.top + b.height));
            }
        }
        break;
    }
    }
    return parts;
}

std::vector<SolidPart> solidParts(const Shape& shape, const ScenePose& world) {
    std::vector<SolidPart> parts = localParts(shape);
    for (SolidPart& part : parts) {
        for (WorldPoint& p : part.points) {
            p = placePoint(world, p);
        }
    }
    return parts;
}

bool partContains(const SolidPart& part, WorldPoint p) {
    switch (part.kind) {
    case PartKind::Quad: {
        bool anyPositive = false, anyNegative = false;
        for (std::size_t i = 0; i < 4; ++i) {
            const double c = cross(part.points[i], part.points[(i + 1) % 4], p);
            anyPositive = anyPositive || c > 0;
            anyNegative = anyNegative || c < 0;
        }
        return !(anyPositive && anyNegative);
    }
    case PartKind::Disc: {
        const double dx = p.x - part.points[0].x, dy = p.y - part.points[0].y;
        return dx * dx + dy * dy <= part.radiusM * part.radiusM;
    }
    case PartKind::Capsule:
        return distanceToSegment(p, part.points[0], part.points[1]) <= part.radiusM;
    case PartKind::Polygon:
        return prkos::insidePolygon(p, part.points);
    }
    return false;
}

double partDistance(const SolidPart& part, WorldPoint p) {
    if (partContains(part, p)) {
        return 0;
    }
    switch (part.kind) {
    case PartKind::Disc:
        return std::max(0., std::hypot(p.x - part.points[0].x, p.y - part.points[0].y) - part.radiusM);
    case PartKind::Capsule:
        return std::max(0., distanceToSegment(p, part.points[0], part.points[1]) - part.radiusM);
    case PartKind::Quad:
    case PartKind::Polygon: {
        double d = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < part.points.size(); ++i) {
            d = std::min(d, distanceToSegment(p, part.points[i], part.points[(i + 1) % part.points.size()]));
        }
        return d;
    }
    }
    return std::numeric_limits<double>::infinity();
}

prkos::aether::PlaneRect partBounds(const SolidPart& part) {
    prkos::aether::PlaneRect r{
        std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
        -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const WorldPoint& p : part.points) {
        r.left = std::min(r.left, p.x - part.radiusM);
        r.top = std::min(r.top, p.y - part.radiusM);
        r.right = std::max(r.right, p.x + part.radiusM);
        r.bottom = std::max(r.bottom, p.y + part.radiusM);
    }
    return r;
}

prkos::aether::PlaneRect partsBounds(const std::vector<SolidPart>& parts) {
    if (parts.empty()) {
        return {};
    }
    prkos::aether::PlaneRect all = partBounds(parts.front());
    for (const SolidPart& part : parts) {
        const prkos::aether::PlaneRect r = partBounds(part);
        all = {std::min(all.left, r.left), std::min(all.top, r.top), std::max(all.right, r.right),
               std::max(all.bottom, r.bottom)};
    }
    return all;
}

bool hitParts(const std::vector<SolidPart>& parts, WorldPoint p, double toleranceM) {
    return std::any_of(parts.begin(), parts.end(),
                       [&](const SolidPart& part) { return partDistance(part, p) <= toleranceM; });
}

double gapCells(double gapM, double cellM) {
    return cellM > 0 ? gapM / cellM : 0;
}

std::optional<double> narrowestOpening(const Shape& s) {
    if (s.kind == ShapeKind::SlitWall && s.slits > 0) {
        return s.gapM;
    }
    if (s.kind == ShapeKind::Grating && s.bars > 1) {
        return s.spacingM;
    }
    return std::nullopt;
}

std::vector<ShapeHandle> shapeHandles(const Shape& s, const ScenePose& pose, double rotateReachM) {
    std::vector<ShapeHandle> handles;
    handles.push_back({HandleKind::Move, -1, pose.position});
    const prkos::aether::PlaneRect local = partsBounds(localParts(s));
    const double top = local.empty() && local.top == 0 ? 0 : local.top;
    handles.push_back({HandleKind::Rotate, -1, placePoint(pose, {0, std::min(top, 0.) - rotateReachM})});
    switch (s.kind) {
    case ShapeKind::Block:
    case ShapeKind::SlitWall: {
        const Box b = shapeBox(s);
        const double side = s.anchor.x < 1 ? b.left + b.width : b.left;
        const double end = s.anchor.y < 1 ? b.top + b.height : b.top;
        handles.push_back({HandleKind::Width, -1, placePoint(pose, {side, b.top + b.height / 2})});
        handles.push_back({HandleKind::Height, -1, placePoint(pose, {b.left + b.width / 2, end})});
        break;
    }
    case ShapeKind::Grating: {
        const Box b = shapeBox(s);
        const bool vertical = s.barDirection == BarDirection::Vertical;
        const WorldPoint at =
            vertical ? WorldPoint{b.left + b.width / 2, s.anchor.y < 1 ? b.top + b.height : b.top}
                     : WorldPoint{s.anchor.x < 1 ? b.left + b.width : b.left, b.top + b.height / 2};
        handles.push_back({HandleKind::Height, -1, placePoint(pose, at)});
        break;
    }
    case ShapeKind::Disc:
        handles.push_back({HandleKind::Radius, -1, placePoint(pose, {s.radiusM, 0})});
        break;
    case ShapeKind::Segment: {
        handles.push_back({HandleKind::End, 0, placePoint(pose, s.from)});
        handles.push_back({HandleKind::End, 1, placePoint(pose, s.to)});
        const double dx = s.to.x - s.from.x, dy = s.to.y - s.from.y, len = std::hypot(dx, dy);
        const WorldPoint normal = len > 1e-12 ? WorldPoint{-dy / len, dx / len} : WorldPoint{0, -1};
        const WorldPoint mid{(s.from.x + s.to.x) / 2 + normal.x * s.thicknessM / 2,
                             (s.from.y + s.to.y) / 2 + normal.y * s.thicknessM / 2};
        handles.push_back({HandleKind::Thickness, -1, placePoint(pose, mid)});
        break;
    }
    case ShapeKind::Polygon:
        for (std::size_t i = 0; i < s.vertices.size(); ++i) {
            handles.push_back({HandleKind::Vertex, int(i), placePoint(pose, s.vertices[i])});
        }
        break;
    }
    return handles;
}

bool dragHandle(Shape& s, ScenePose& pose, const ShapeHandle& handle, WorldPoint to, double snapM) {
    if (!finite(to)) {
        return false;
    }
    // The point in the shape's own frame: undo the pose.
    const WorldPoint d{to.x - pose.position.x, to.y - pose.position.y};
    const WorldPoint local = rotated(d, -pose.rotationDeg * degree);
    const Shape before = s;
    const ScenePose posed = pose;
    auto size = [&](double v) { return std::max(smallestM, snapped(v, snapM)); };
    switch (handle.kind) {
    case HandleKind::Move:
        pose.position = {snapped(to.x, snapM), snapped(to.y, snapM)};
        break;
    case HandleKind::Rotate:
        if (std::hypot(d.x, d.y) > 1e-9) {
            // The handle sits on the local "up" (-y), which a turn by r carries to (sin r, -cos r).
            pose.rotationDeg = std::atan2(d.x, -d.y) / degree;
        }
        break;
    case HandleKind::Width:
        s.widthM = size(s.anchor.x < 1 ? local.x / (1 - s.anchor.x) : -local.x / s.anchor.x);
        break;
    case HandleKind::Height:
        if (s.kind == ShapeKind::Grating) {
            const bool vertical = s.barDirection == BarDirection::Vertical;
            const double a = vertical ? s.anchor.y : s.anchor.x;
            const double v = vertical ? local.y : local.x;
            const double box = a < 1 ? v / (1 - a) : -v / a;
            s.lengthM = size(box - 2 * s.frameM);
        } else {
            s.heightM = size(s.anchor.y < 1 ? local.y / (1 - s.anchor.y) : -local.y / s.anchor.y);
        }
        break;
    case HandleKind::Radius:
        s.radiusM = size(std::hypot(local.x, local.y));
        break;
    case HandleKind::Vertex:
        if (handle.index >= 0 && std::size_t(handle.index) < s.vertices.size()) {
            s.vertices[std::size_t(handle.index)] = {snapped(local.x, snapM), snapped(local.y, snapM)};
        }
        break;
    case HandleKind::End:
        (handle.index == 0 ? s.from : s.to) = WorldPoint{snapped(local.x, snapM), snapped(local.y, snapM)};
        break;
    case HandleKind::Thickness: {
        const double ax = s.to.x - s.from.x, ay = s.to.y - s.from.y, len = std::hypot(ax, ay);
        const double across = len > 1e-12
                                  ? std::abs((local.x - s.from.x) * ay - (local.y - s.from.y) * ax) / len
                                  : std::hypot(local.x - s.from.x, local.y - s.from.y);
        s.thicknessM = size(2 * across);
        break;
    }
    }
    if (!validShape(s)) {
        // A drag never leaves an invalid shape behind (a vertex dragged across an edge, a slit wall whose
        // slits no longer fit): the last valid state stays.
        s = before;
        pose = posed;
        return false;
    }
    return !(s == before) || !(pose == posed);
}
} // namespace michelsonMorley
