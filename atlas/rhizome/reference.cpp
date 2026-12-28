#include "atlas/rhizome/reference.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace atlas::rhizome {
namespace math = prkos::math;
namespace {
using math::Vec3;
/// The nearest point of a triangle.
Vec3 onTriangle(Vec3 p, Vec3 a, Vec3 b, Vec3 c) {
    const auto ab = b - a, ac = c - a, ap = p - a;
    const double d1 = math::dot(ab, ap), d2 = math::dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) {
        return a;
    }
    const auto bp = p - b;
    const double d3 = math::dot(ab, bp), d4 = math::dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) {
        return b;
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) {
        return a + ab * (d1 / (d1 - d3));
    }
    const auto cp = p - c;
    const double d5 = math::dot(ab, cp), d6 = math::dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) {
        return c;
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) {
        return a + ac * (d2 / (d2 - d6));
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    }
    const double sum = va + vb + vc;
    return sum > 0 ? a + ab * (vb / sum) + ac * (vc / sum) : a;
}
} // namespace

Reference::Reference(const prkos::buildings::Building& building, const prkos::buildings::Style& style,
                     const prkos::Perspective& view) {
    const auto mesh = prkos::buildings::extrude({&building, 1}, style, view);
    // From where it is drawn back to where it lies.
    const auto place = [&](const auto& v) {
        return Vec3{v.x, double(v.y) + mesh.rise * double(v.depth) - prkos::walkFrontM, v.depth};
    };
    const auto facing = [](const auto& v) { return Vec3{v.normal[0], v.normal[1], -v.normal[2]}; };
    for (std::size_t k = 0; k + 2 < mesh.vertices.size(); k += 3) {
        const auto &a = mesh.vertices[k], &b = mesh.vertices[k + 1], &c = mesh.vertices[k + 2];
        if (a.stuff == prkos::buildings::Stuff::Cast && a.face != prkos::buildings::Face::Support) {
            add(place(a), place(b), place(c), facing(a) + facing(b) + facing(c));
        }
    }
    for (const auto& window : building.windows) {
        if (window.roof) {
            continue;
        }
        for (std::size_t k = 0; k + 2 < window.ribs.size(); k += 3) {
            // The back mirrors the front in the middle of the wall.
            const auto back = [&](const auto& v) {
                return Vec3{v.x, v.y, 2 * window.faceM + window.thicknessM - double(v.depth)};
            };
            const auto front = [](const auto& v) { return Vec3{v.x, v.y, v.depth}; };
            const auto &a = window.ribs[k], &b = window.ribs[k + 1], &c = window.ribs[k + 2];
            const auto out = facing(a) + facing(b) + facing(c);
            add(front(a), front(b), front(c), out);
            add(back(a), back(b), back(c), {out.x, out.y, -out.z});
        }
    }
    for (const auto& window : building.windows) {
        for (const auto& frame : window.frames) {
            for (const auto& pane : frame.panes) {
                if (!window.roof && !window.blind) {
                    auto& opening = openings_.emplace_back();
                    opening.faceM = window.faceM;
                    opening.backM = window.faceM + window.thicknessM;
                    opening.glazed = window.glazed;
                    for (const auto at : pane.ring) {
                        opening.ring.push_back({at.x, at.y});
                    }
                    // Its edge between the roundings of the front and the back: the view never shows it.
                    const auto n = pane.ring.size();
                    for (std::size_t k = 0; k < n && pane.rimM.size() == n; ++k) {
                        const auto next = (k + 1) % n;
                        const auto a = pane.ring[k], b = pane.ring[next];
                        const Vec3 in{a.y - b.y, b.x - a.x, 0};
                        const Vec3 a0{a.x, a.y, window.faceM + pane.rimM[k]},
                            b0{b.x, b.y, window.faceM + pane.rimM[next]};
                        const Vec3 a1{a.x, a.y, opening.backM - pane.rimM[k]},
                            b1{b.x, b.y, opening.backM - pane.rimM[next]};
                        if (a1.z > a0.z && b1.z > b0.z) {
                            add(a0, b0, b1, in);
                            add(a0, b1, a1, in);
                        }
                    }
                }
            }
        }
    }
    depth_ = style.depthM;
    for (const auto& section : building.section) {
        const auto n = section.ring.size();
        for (std::size_t k = 0; k < n; ++k) {
            const auto a = section.ring[k], b = section.ring[(k + 1) % n];
            const double length = std::hypot(b.x - a.x, b.y - a.y);
            if (length > 1e-9) { // the solid lies on the right, seen with y down
                edges_.push_back({{a.x, a.y, 0},
                                  {b.x, b.y, 0},
                                  {(b.y - a.y) / length, -(b.x - a.x) / length, 0},
                                  k < section.depth.size() ? section.depth[k] : style.depthM});
            }
        }
    }
    index();
}

void Reference::add(Vec3 a, Vec3 b, Vec3 c, Vec3 normal) {
    if (math::length(math::cross(b - a, c - a)) > 1e-12 && math::length(normal) > 1e-9) {
        faces_.push_back({a, b, c, math::normalized(normal)});
    }
}
Reference::Sample Reference::triangle(std::size_t k) const {
    const auto& f = faces_[k];
    return {(f.a + f.b + f.c) * (1. / 3), f.normal, math::length(math::cross(f.b - f.a, f.c - f.a)) / 2};
}
double Reference::inOpeningM(Vec3 p) const {
    double deepest = 0;
    for (const auto& opening : openings_) {
        if (p.z < opening.faceM || p.z > opening.backM) {
            continue;
        }
        bool inside = false;
        double nearest = 1e30;
        const auto& ring = opening.ring;
        for (std::size_t k = 0, last = ring.size() - 1; k < ring.size(); last = k++) {
            const auto a = ring[last], b = ring[k];
            if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) {
                inside = !inside;
            }
            const double dx = b.x - a.x, dy = b.y - a.y, square = dx * dx + dy * dy;
            const double share =
                square > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / square, 0., 1.) : 0;
            nearest = std::min(nearest, std::hypot(p.x - a.x - share * dx, p.y - a.y - share * dy));
        }
        if (inside) {
            deepest = std::max(deepest, nearest);
        }
    }
    return deepest;
}
std::int64_t Reference::cellOf(double x, double y) const {
    const auto column = std::clamp(std::int64_t((x - left_) / cellM), std::int64_t(0), columns_ - 1);
    const auto row = std::clamp(std::int64_t((y - top_) / cellM), std::int64_t(0), rows_ - 1);
    return row * columns_ + column;
}
void Reference::index() {
    double right = -1e30, bottom = -1e30;
    left_ = top_ = 1e30;
    const auto cover = [&](Vec3 p) {
        left_ = std::min(left_, p.x);
        top_ = std::min(top_, p.y);
        right = std::max(right, p.x);
        bottom = std::max(bottom, p.y);
    };
    for (const auto& face : faces_) {
        cover(face.a), cover(face.b), cover(face.c);
    }
    for (const auto& edge : edges_) {
        cover(edge.a), cover(edge.b);
    }
    columns_ = std::max<std::int64_t>(1, std::int64_t((right - left_) / cellM) + 1);
    rows_ = std::max<std::int64_t>(1, std::int64_t((bottom - top_) / cellM) + 1);
    const auto fill = [&](std::size_t count, const auto& box, std::vector<std::uint32_t>& first,
                          std::vector<std::uint32_t>& list) {
        first.assign(std::size_t(columns_ * rows_) + 2, 0);
        const auto each = [&](std::size_t k, const auto& visit) {
            const auto [lx, ly, hx, hy] = box(k);
            const auto from = cellOf(lx - reachM, ly - reachM), to = cellOf(hx + reachM, hy + reachM);
            for (auto row = from / columns_; row <= to / columns_; ++row) {
                for (auto column = from % columns_; column <= to % columns_; ++column) {
                    visit(std::size_t(row * columns_ + column));
                }
            }
        };
        for (std::size_t k = 0; k < count; ++k) {
            each(k, [&](std::size_t cell) { ++first[cell + 2]; });
        }
        for (std::size_t c = 2; c < first.size(); ++c) {
            first[c] += first[c - 1];
        }
        list.resize(first.back());
        for (std::size_t k = 0; k < count; ++k) {
            each(k, [&](std::size_t cell) { list[first[cell + 1]++] = std::uint32_t(k); });
        }
    };
    fill(
        faces_.size(),
        [&](std::size_t k) {
            const auto& f = faces_[k];
            return std::array{std::min({f.a.x, f.b.x, f.c.x}), std::min({f.a.y, f.b.y, f.c.y}),
                              std::max({f.a.x, f.b.x, f.c.x}), std::max({f.a.y, f.b.y, f.c.y})};
        },
        first_, inCell_);
    fill(
        edges_.size(),
        [&](std::size_t k) {
            const auto& e = edges_[k];
            return std::array{std::min(e.a.x, e.b.x), std::min(e.a.y, e.b.y), std::max(e.a.x, e.b.x),
                              std::max(e.a.y, e.b.y)};
        },
        firstEdge_, edgeInCell_);
}

Reference::Found Reference::nearest(Vec3 point, Vec3 normal) const {
    Found out;
    double best = reachM;
    if (point.x < left_ - reachM || point.y < top_ - reachM) {
        return out;
    }
    // The view looks down a little: a rounding that turns down is drawn only as far as it can be seen, both
    // at the front edge and in the cove to the rear wall.
    if ((normal.y > .3 && point.z < .35) || (normal.y > .05 && point.z > depth_ - .5 && point.z < depth_)) {
        return out;
    }
    const auto cell = std::size_t(cellOf(point.x, point.y));
    const auto take = [&](Vec3 on, Vec3 facing) {
        const double distance = math::length(point - on);
        if (distance < best) {
            best = distance;
            out = {true, distance, math::dot(point - on, facing)};
        }
    };
    for (auto k = first_[cell]; k < first_[cell + 1]; ++k) {
        const auto& face = faces_[inCell_[k]];
        if (math::dot(face.normal, normal) > .3) {
            take(onTriangle(point, face.a, face.b, face.c), face.normal);
        }
    }
    for (auto k = firstEdge_[cell]; k < firstEdge_[cell + 1]; ++k) {
        const auto& edge = edges_[edgeInCell_[k]];
        // Not where its front edge is rounded, nor where it runs into the rear wall in a cove: the section
        // says nothing of either.
        if (math::dot(edge.normal, normal) > .3 && point.z >= .1 && point.z <= edge.depthM - .5) {
            const auto along = edge.b - edge.a;
            const Vec3 flat{point.x, point.y, 0};
            const double share =
                std::clamp(math::dot(flat - edge.a, along) / math::dot(along, along), 0., 1.);
            auto on = edge.a + along * share;
            on.z = std::clamp(point.z, 0., edge.depthM);
            take(on, edge.normal);
        }
    }
    // What it found lies beside the point and not under it: that is the end of what the cast says.
    const double aside = std::sqrt(std::max(0., out.distanceM * out.distanceM - out.outM * out.outM));
    out.covered = out.covered && !(aside > .003 && aside > std::abs(out.outM));
    return out;
}
} // namespace atlas::rhizome
