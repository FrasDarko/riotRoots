#include "atlas/rhizome/tests/common.hpp"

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
void clearOfOpenings(Probe& t, const rz::Growth& growth, const Scene& scene, const Reference& cast) {
    for (const auto& page : growth.trail().pages()) {
        if (!scene.surfaces.valid(page.owner)) {
            continue;
        }
        std::vector<Vec3> line;
        for (const auto& point : growth.trail().pointsOf(page)) {
            line.push_back(point.at.wide());
        }
        clearOfOpenings(t, line, cast);
    }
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
