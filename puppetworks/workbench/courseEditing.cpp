#include "workbench/courseEditing.hpp"

#include <algorithm>
#include <cmath>

namespace puppetworks {
using prkos::math::Vec2;

Polygon rectangle(double x0, double y0, double x1, double y1) {
    return {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
}

namespace {
double clamp01(double v) {
    return std::clamp(v, 0.0, 1.0);
}
// Squared distance from p to the segment a-b.
double d2seg(Vec2 p, Vec2 a, Vec2 b) {
    const double vx = b.x - a.x, vy = b.y - a.y, l = vx * vx + vy * vy;
    const double t = l != 0 ? clamp01(((p.x - a.x) * vx + (p.y - a.y) * vy) / l) : 0;
    const double dx = a.x + t * vx - p.x, dy = a.y + t * vy - p.y;
    return dx * dx + dy * dy;
}
} // namespace

Polygon simplify(std::span<const Vec2> pts, double tol) {
    if (pts.size() < 3) {
        return {pts.begin(), pts.end()};
    }
    double best = 0;
    std::size_t idx = 0;
    for (std::size_t i = 1; i + 1 < pts.size(); ++i) {
        const double d = d2seg(pts[i], pts.front(), pts.back());
        if (d > best) {
            best = d;
            idx = i;
        }
    }
    if (best <= tol * tol) {
        return {pts.front(), pts.back()};
    }
    Polygon head = simplify(pts.first(idx + 1), tol);
    head.pop_back();
    const Polygon tail = simplify(pts.subspan(idx), tol);
    head.insert(head.end(), tail.begin(), tail.end());
    return head;
}

Polygon closeFreehand(std::span<const Vec2> stroke, double zoom) {
    if (stroke.empty()) {
        return {};
    }
    const Vec2 p0 = stroke.front();
    std::size_t far = 0;
    double best = -1;
    for (std::size_t i = 0; i < stroke.size(); ++i) {
        const double d = std::hypot(stroke[i].x - p0.x, stroke[i].y - p0.y);
        if (d > best) {
            best = d;
            far = i;
        }
    }
    const double tol = std::max(0.5, 1.5 / zoom);
    Polygon a = simplify(stroke.first(far + 1), tol);
    Polygon second(stroke.begin() + std::ptrdiff_t(far), stroke.end());
    second.push_back(p0);
    Polygon b = simplify(second, tol);
    a.pop_back();
    b.pop_back();
    a.insert(a.end(), b.begin(), b.end());
    return a;
}

double polygonArea(std::span<const Vec2> p) {
    double a = 0;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        a += (p[j].x + p[i].x) * (p[j].y - p[i].y);
    }
    return std::abs(a / 2);
}

bool insidePolygon(std::span<const Vec2> p, double x, double y) {
    bool c = false;
    for (std::size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
        const Vec2 a = p[i], b = p[j];
        if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) {
            c = !c;
        }
    }
    return c;
}

double snapped(double v, bool wholeUnits) {
    // (JavaScript's Math.round: halves up)
    return wholeUnits ? std::floor(v + 0.5) : std::floor(v * 4 + 0.5) / 4;
}

void CourseEditor::setTool(Tool tool) {
    tool_ = tool;
    draft_ = {};
}

void CourseEditor::finish(Polygon points) {
    if (points.size() >= 3 && polygonArea(points) > 4) {
        for (Vec2& p : points) {
            p = {snapped(p.x, wholeUnits), snapped(p.y, wholeUnits)};
        }
        Polygons next = polygons_;
        next.push_back(std::move(points));
        change(std::move(next));
    }
    draft_ = {};
}

void CourseEditor::change(Polygons next) {
    history_.push_back(polygons_);
    if (history_.size() > historyDepth) {
        history_.erase(history_.begin());
    }
    polygons_ = std::move(next);
    ++revision_;
}

bool CourseEditor::undo() {
    if (history_.empty()) {
        return false;
    }
    polygons_ = std::move(history_.back());
    history_.pop_back();
    ++revision_;
    return true;
}

std::optional<Vec2> CourseEditor::press(Vec2 w, double zoom) {
    mouse_ = w;
    switch (tool_) {
    case Tool::Rectangle:
        draft_ = {Draft::Kind::Rectangle, w, w, {}};
        break;
    case Tool::Freehand:
        draft_ = {Draft::Kind::Freehand, {}, {}, {w}};
        break;
    case Tool::Corners:
        if (draft_.kind != Draft::Kind::Corners) {
            draft_ = {Draft::Kind::Corners, {}, {}, {w}};
        } else {
            const Vec2 f = draft_.points.front();
            if (draft_.points.size() >= 3 && std::hypot(f.x - w.x, f.y - w.y) * zoom < 10) {
                finish(draft_.points);
            } else {
                draft_.points.push_back(w);
            }
        }
        break;
    case Tool::Erase:
        for (std::size_t i = polygons_.size(); i-- > 0;) {
            if (insidePolygon(polygons_[i], w.x, w.y)) {
                Polygons next = polygons_;
                next.erase(next.begin() + std::ptrdiff_t(i));
                change(std::move(next));
                break;
            }
        }
        break;
    case Tool::PlacePlayer:
        return w;
    }
    return std::nullopt;
}

void CourseEditor::move(Vec2 w, double zoom) {
    mouse_ = w;
    if (draft_.kind == Draft::Kind::Rectangle) {
        draft_.b = w;
    } else if (draft_.kind == Draft::Kind::Freehand) {
        const Vec2 l = draft_.points.back();
        if (std::hypot(l.x - w.x, l.y - w.y) * zoom > 4) {
            draft_.points.push_back(w);
        }
    }
}

void CourseEditor::release(double zoom) {
    if (draft_.kind == Draft::Kind::Rectangle) {
        const Vec2 a = draft_.a, b = draft_.b;
        finish(rectangle(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)));
    } else if (draft_.kind == Draft::Kind::Freehand) {
        finish(closeFreehand(draft_.points, zoom));
    }
}

void CourseEditor::doubleClick() {
    if (draft_.kind == Draft::Kind::Corners) {
        draft_.points.pop_back();
        finish(draft_.points);
    }
}

void CourseEditor::enter() {
    if (draft_.kind == Draft::Kind::Corners) {
        finish(draft_.points);
    }
}

void CourseEditor::backspace() {
    if (draft_.kind == Draft::Kind::Corners) {
        draft_.points.pop_back();
        if (draft_.points.empty()) {
            draft_ = {};
        }
    }
}

void CourseEditor::escape() {
    draft_ = {};
}

Polygon CourseEditor::draftOutline(bool& closed) const {
    closed = draft_.kind != Draft::Kind::Corners;
    switch (draft_.kind) {
    case Draft::Kind::Rectangle:
        return rectangle(draft_.a.x, draft_.a.y, draft_.b.x, draft_.b.y);
    case Draft::Kind::Corners: {
        Polygon pts = draft_.points;
        pts.push_back(mouse_);
        return pts;
    }
    case Draft::Kind::Freehand:
        return draft_.points;
    case Draft::Kind::None:
        break;
    }
    return {};
}

} // namespace puppetworks
