#include "atlas/rhizome/tests/common.hpp"
#include "atlas/rhizome/reference.hpp"
#include "prkos/geometry/polygonBooleans.hpp"

namespace atlas::rhizome {
void clearOfOpenings(Probe& t, std::span<const Vec3> line, const Reference& cast) {
    double worst = 0;
    for (std::size_t k = 1; k < line.size(); ++k) {
        const auto way = line[k] - line[k - 1];
        const int pieces = std::max(1, int(math::length(way) / .01));
        for (int q = 0; q <= pieces; ++q) {
            const auto at = line[k - 1] + way * (double(q) / pieces);
            const double in = cast.inOpeningM(at);
            if (in > worst) {
                worst = in;
                t.look(at);
            }
        }
    }
    t.atMost("how far it reaches into an opening", worst, tolerance("opening"), "m");
}
void clearOfOpenings(Probe& t, const rz::Plant::Line& line, const Scene& scene, const Reference& cast) {
    std::vector<Vec3> points;
    for (const auto& page : line.pages) {
        if (!scene.surfaces.valid(page.owner)) {
            continue;
        }
        points.clear();
        for (const auto& point : line.points.subspan(page.first, page.count)) {
            points.push_back(point.at.wide());
        }
        clearOfOpenings(t, points, cast);
    }
}
void againstCast(Probe& t, std::span<const rz::Plant::Line> lines, const Scene& scene,
                 std::string_view building, double slackM, double inCorners) {
    const auto reference = t.library().reference(building);
    const auto* cast = t.library().cast(building);
    if (!reference || !cast) {
        t.unavailable("the cast of this level: only S1 has it");
        return;
    }
    t.onSurface(lines, scene, *reference, [&](Role role) { return offCast(role) + slackM; }, inCorners);
    std::vector<prkos::geometry::LabelledRing> solid;
    for (const auto& ring : cast->section) {
        solid.push_back(prkos::geometry::labelled(ring.ring, 0));
    }
    for (const auto& line : lines) {
        clearOfOpenings(t, line, scene, *reference);
        for (std::size_t k = 0; k + 1 < line.points.size(); ++k) {
            // Behind the rounded front edge the solid is what the section covers.
            const auto &a = line.points[k], &b = line.points[k + 1];
            const auto at = (a.at.wide() + b.at.wide()) * .5 + a.normal.wide() * .01;
            if (at.z > .3) {
                t.look(at);
                t.is("it never passes through the solid", !prkos::geometry::covers(solid, {at.x, at.y}));
            }
        }
    }
}

Ledge ledgeOf(const Scene& scene) {
    std::optional<Ledge> found;
    for (const auto& thing : scene.things) {
        const auto& shape = scene.surfaces.shape(thing.instance);
        const auto on = [&](Vec3 at, Role role, bool ofPlatform) -> std::optional<rz::SurfaceRef> {
            for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
                const auto& patch = shape.patches[p];
                if (patch.role != role || thing.ofPlatform(shape.regions[patch.region]) != ofPlatform) {
                    continue;
                }
                if (const auto here = project(shape, p, at); here.found && here.distanceM < .02) {
                    return rz::SurfaceRef{thing.instance, p, here.cursor, here.uv};
                }
            }
            return {};
        };
        for (const auto& patch : shape.patches) {
            if (found || patch.role != Role::Floor || !thing.ofPlatform(shape.regions[patch.region]) ||
                patch.high.x - patch.low.x < 2 * H) {
                continue;
            }
            const double deep = patch.high.z;
            const auto p = std::uint32_t(&patch - shape.patches.data());
            for (double share = .5; !found && share > .1; share -= .05) {
                for (const double x : {std::lerp(patch.low.x, patch.high.x, share),
                                       std::lerp(patch.low.x, patch.high.x, 1 - share)}) {
                    const auto upper = project(shape, p, {x, patch.high.y, deep / 2});
                    const double top = upper.found ? evaluate(shape, p, upper.cursor, upper.uv).at.y : 0;
                    for (double thick = .1; upper.found && !found && thick < 1; thick += .01) {
                        const auto under = on({x, top + thick, deep / 2}, Role::Ceiling, true),
                                   above = on({x, top - .4 * H, deep}, Role::Rear, false),
                                   below = on({x, top + thick + .4 * H, deep}, Role::Rear, false);
                        if (under && above && below) {
                            found = {&thing, *above, {thing.instance, p, upper.cursor, upper.uv},
                                     *under, *below, {x, top + thick / 2, deep}};
                        }
                    }
                }
            }
        }
    }
    if (!found) {
        throw CannotRun("the level has no platform with bare wall over and under it");
    }
    return *found;
}

std::vector<int> parts(const rz::Shape& shape) {
    std::vector<int> part(shape.patches.size(), -1);
    int next = 0;
    std::vector<std::uint32_t> open;
    for (std::uint32_t p = 0; p < part.size(); ++p) {
        if (part[p] >= 0) {
            continue;
        }
        part[p] = next;
        open.assign(1, p);
        while (!open.empty()) {
            const auto here = open.back();
            open.pop_back();
            for (const auto q : neighbours(shape, here)) {
                if (part[q] < 0) {
                    part[q] = next;
                    open.push_back(q);
                }
            }
        }
        ++next;
    }
    return part;
}
std::set<std::uint32_t> neighbours(const rz::Shape& shape, std::uint32_t patch) {
    std::set<std::uint32_t> out;
    const auto& own = shape.patches[patch];
    for (auto b = own.border; b < own.border + own.borders; ++b) {
        if (const auto twin = shape.borders[b].twin; twin != none) {
            out.insert(shape.borders[twin].patch);
        }
    }
    return out;
}
double fromBorder(const rz::Shape& shape, std::uint32_t patch, Vec3 at) {
    double nearest = 1e30;
    const auto& own = shape.patches[patch];
    for (auto k = own.border; k < own.border + own.borders; ++k) {
        const auto& border = shape.borders[k];
        const auto from = cornerOf(shape, border, false), to = cornerOf(shape, border, true);
        const double square = math::dot(to - from, to - from);
        const double share = square > 0 ? std::clamp(math::dot(at - from, to - from) / square, 0., 1.) : 0;
        nearest = std::min(nearest, math::length(at - (from + (to - from) * share)));
    }
    return nearest;
}

double soundBorders(Probe& t, const Scene& scene, rz::Instance it) {
    const auto& shape = scene.surfaces.shape(it);
    const auto& where = scene.surfaces.placement(it);
    double worst = 0;
    std::uint64_t pairs = 0;
    for (std::uint32_t k = 0; k < shape.borders.size(); ++k) {
        const auto& border = shape.borders[k];
        if (border.twin == none) {
            t.is("a border that leads nowhere says why", border.closed != Closed::Open);
            continue;
        }
        const auto& twin = shape.borders[border.twin];
        t.is("the twin of a border's twin is the border", twin.twin == k);
        t.is("both sides name the same portal",
             border.portal != none && border.portal == twin.portal && border.portal < shape.portals.size());
        ++pairs;
        for (const double share : {0., .25, .5, .75, 1.}) {
            std::uint32_t a{}, b{};
            Vec2 ua{}, ub{};
            placeOn(shape, k, share, a, ua);
            placeOn(shape, border.twin, 1 - share, b, ub);
            const auto here = evaluate(shape, border.patch, a, ua),
                       there = evaluate(shape, twin.patch, b, ub);
            t.look(where.toLevel(here.at), where.turned(here.normal));
            if (t.is("the surface goes right up to its border", here.valid && there.valid)) {
                const double gap = math::length(here.at - there.at);
                worst = std::max(worst, gap);
                t.atMost("crack between two patches", gap, tolerance("seam"), "m");
            }
        }
    }
    if (shape.patches.size() > 1) {
        t.atLeast("borders looked at", double(pairs), 1, "");
    }
    return worst;
}

Fork forkOf(const Scene& scene) {
    Fork out;
    const auto *lower = scene.anchor("P2"), *left = scene.anchor("P3"), *right = scene.anchor("P4");
    if (!lower || !left || !right) {
        return out;
    }
    out = {none, lower->at.patch, left->at.patch, right->at.patch};
    const auto& shape = scene.surfaces.shape(lower->at.instance);
    const auto a = neighbours(shape, out.left), b = neighbours(shape, out.right);
    for (const auto p : neighbours(shape, out.lower)) {
        if (a.contains(p) && b.contains(p) && shape.patches[p].role == Role::Joint) {
            out.joint = p;
        }
    }
    return out;
}
} // namespace atlas::rhizome
