#include "atlas/rhizomeLines.hpp"
#include "atlas/rhizome/plannedWay.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace atlas {
namespace math = prkos::math;
namespace {
namespace rz = prkos::rhizome;
using prkos::paint::LineSpan;
using prkos::paint::SurfacePoint;
using rz::Vec3;
constexpr std::array<float, 4> green{.36f, 1.f, .42f, 1.f}, white{1, 1, 1, 1}, amber{1, .7f, .2f, .85f},
    yellow{1, .92f, .3f, .8f}, orange{1, .55f, .15f, .7f}, turquoise{.2f, .95f, .9f, .9f},
    red{1, .22f, .2f, 1}, blue{.45f, .65f, 1, 1}, grey{.75f, .78f, .8f, .7f}, ice{.7f, .9f, 1, .8f},
    violet{.74f, .5f, 1, .95f}, pink{1, .35f, .75f, 1};
constexpr float lineM = .012f, thinM = .004f;

SurfacePoint pointOf(Vec3 at, Vec3 normal, double along, bool gap = false) {
    return {float(at.x),     float(at.y),     float(at.z),     float(along),
            float(normal.x), float(normal.y), float(normal.z), gap ? 1.f : 0.f};
}
} // namespace

void RhizomeLines::clear() {
    trail_.clear();
    reference_.clear();
    still_.clear();
    moving_.clear();
    stillStyles_.clear();
    spans_.clear();
    stillTopology_ = ~0ull;
}

void RhizomeLines::show(const rhizome::Experiment& experiment, const Kept& kept, const Style& style,
                        float untilM) {
    const auto& scene = experiment.scene();
    if (kept.count < 2 || !scene.surfaces.valid(kept.owner)) {
        return;
    }
    const auto& where = scene.surfaces.placement(kept.owner);
    prkos::Bounds box{1e30, -1e30, 1e30, -1e30};
    for (int corner = 0; corner < 8; ++corner) {
        const auto p = scene.drawn(
            where.toLevel({corner & 1 ? kept.high.x : kept.low.x, corner & 2 ? kept.high.y : kept.low.y,
                           corner & 4 ? kept.high.z : kept.low.z}));
        box.left = std::min(box.left, p.x);
        box.right = std::max(box.right, p.x);
        box.top = std::min(box.top, p.y);
        box.bottom = std::max(box.bottom, p.y);
    }
    const double spare = 2 * style.radiusM + .05; // and a pixel or two from afar
    LineSpan span;
    span.id = kept.id;
    span.revision = kept.revision;
    span.points = std::span(kept.points).first(kept.count);
    span.place = {where.at.x, where.at.y, where.at.z, where.turnRad};
    span.drawn = {box.left - spare, box.right + spare, box.top - spare, box.bottom + spare};
    span.colour = style.colour;
    span.radiusM = style.radiusM;
    span.untilM = untilM;
    span.dashM = style.dashM;
    span.through = style.through;
    spans_.push_back(span);
}

void RhizomeLines::stroke(const rhizome::Experiment& experiment, rz::Instance owner,
                          std::span<const std::array<Vec3, 2>> points, const Style& style) {
    if (points.size() < 2) {
        return;
    }
    if (used_ == moving_.size()) {
        moving_.emplace_back().id = (3ull << 40) + used_;
    }
    auto& kept = moving_[used_++];
    kept.owner = owner;
    kept.count = std::uint32_t(std::min(points.size(), kept.points.size()));
    kept.revision = ++serial_;
    kept.low = {1e30, 1e30, 1e30};
    kept.high = {-1e30, -1e30, -1e30};
    double along = 0;
    for (std::uint32_t k = 0; k < kept.count; ++k) {
        const auto at = points[k][0];
        along += k > 0 ? math::length(at - points[k - 1][0]) : 0;
        kept.points[k] = pointOf(at, points[k][1], along);
        kept.low = {std::min(kept.low.x, at.x), std::min(kept.low.y, at.y), std::min(kept.low.z, at.z)};
        kept.high = {std::max(kept.high.x, at.x), std::max(kept.high.y, at.y), std::max(kept.high.z, at.z)};
    }
    show(experiment, kept, style);
}

/// What only changes with the scene: borders by kind, the triangles of joints, and platforms.
void RhizomeLines::still(const rhizome::Experiment& experiment, const RhizomeLayers& layers) {
    const auto& surfaces = experiment.scene().surfaces;
    const bool same = layers.portals == stillFor_.portals && layers.joints == stillFor_.joints &&
                      layers.surfaces == stillFor_.surfaces && layers.platforms == stillFor_.platforms &&
                      layers.through == stillFor_.through;
    if (same && stillTopology_ == surfaces.topology()) {
        return;
    }
    stillFor_ = layers;
    stillTopology_ = surfaces.topology();
    still_.clear();
    stillStyles_.clear();
    platforms_ = {};
    struct Kind {
        Style style;
        Kept* open{};
    };
    std::array<Kind, 9> kinds{{{{turquoise, thinM, 0, layers.through}},
                               {{red, thinM, .02f, layers.through}},
                               {{ice, thinM, 0, layers.through}},
                               {{orange, .002f, 0, layers.through}},
                               {{yellow, .0025f, 0, layers.through}},
                               {{red, .008f, .04f, layers.through}},
                               {{violet, thinM, 0, layers.through}},
                               {{white, .011f, 0, layers.through}},
                               {{red, .011f, .03f, layers.through}}}};
    const auto add = [&](std::size_t which, rz::Instance owner, Vec3 a, Vec3 b, Vec3 normal) {
        auto& kind = kinds[which];
        const auto joins = [&] {
            const auto& last = kind.open->points[kind.open->count - 1];
            return math::length(Vec3{last.x, last.y, last.z} - a) < 1e-4;
        };
        if (!kind.open || !(kind.open->owner == owner) || kind.open->count + 2 > LineSpan::most) {
            auto& kept = still_.emplace_back();
            kept.id = (2ull << 40) + still_.size();
            kept.revision = ++serial_;
            kept.owner = owner;
            kept.low = {1e30, 1e30, 1e30};
            kept.high = {-1e30, -1e30, -1e30};
            kind.open = &kept;
            stillStyles_.push_back({&kept, kind.style});
        }
        auto& kept = *kind.open;
        double along = kept.count > 0 ? kept.points[kept.count - 1].alongM : 0;
        if (kept.count == 0 || !joins()) {
            if (kept.count > 0) {
                kept.points[kept.count - 1].gap = 1;
            }
            kept.points[kept.count++] = pointOf(a, normal, along);
        }
        kept.points[kept.count++] = pointOf(b, normal, along + math::length(b - a));
        for (const auto p : {a, b}) {
            kept.low = {std::min(kept.low.x, p.x), std::min(kept.low.y, p.y), std::min(kept.low.z, p.z)};
            kept.high = {std::max(kept.high.x, p.x), std::max(kept.high.y, p.y), std::max(kept.high.z, p.z)};
        }
    };
    for (const auto& thing : experiment.scene().things) {
        if (!surfaces.valid(thing.instance)) {
            continue;
        }
        const auto& shape = surfaces.shape(thing.instance);
        std::vector<bool> ofPlatform(shape.patches.size());
        for (std::size_t p = 0; layers.platforms && p < shape.patches.size(); ++p) {
            ofPlatform[p] = thing.ofPlatform(shape.regions[shape.patches[p].region]);
            platforms_.surfaces += ofPlatform[p];
        }
        for (const auto& portal : shape.portals) {
            platforms_.joints += ofPlatform[portal.patch[0]] != ofPlatform[portal.patch[1]];
        }
        for (std::uint32_t b = 0; (layers.portals || layers.platforms) && b < shape.borders.size(); ++b) {
            const auto& border = shape.borders[b];
            if (border.twin != rz::none && border.twin < b) {
                continue; // drawn with the other side
            }
            const bool one = ofPlatform[border.patch],
                       other = border.twin != rz::none && ofPlatform[shape.borders[border.twin].patch];
            if (!layers.portals && !one && !other) {
                continue;
            }
            const auto from = cornerOf(shape, border, false), to = cornerOf(shape, border, true);
            std::uint32_t cursor{};
            prkos::math::Vec2 uv{};
            placeOn(shape, b, .5, cursor, uv);
            const auto normal = evaluate(shape, border.patch, cursor, uv).normal;
            if (one || other) {
                const bool closed =
                    border.twin == rz::none || !surfaces.isOpen(thing.instance, border.portal);
                platforms_.closedM += closed ? math::length(to - from) : 0;
                add(closed ? 8 : one && other ? 6 : 7, thing.instance, from, to, normal);
                continue;
            }
            const std::size_t kind = border.twin == rz::none ? (border.closed == rz::Closed::Glass ? 2 : 1)
                                     : surfaces.isOpen(thing.instance, border.portal) ? 0
                                                                                      : 5;
            add(kind, thing.instance, from, to, normal);
        }
        for (const auto& patch : shape.patches) {
            if (patch.kind == rz::PatchKind::Mesh && layers.joints) {
                const auto& mesh = shape.meshes[patch.data];
                for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
                    const auto& c = shape.triangles[mesh.triangle + t].corner;
                    const auto p = shape.vertices[c[0]].wide(), q = shape.vertices[c[1]].wide(),
                               r = shape.vertices[c[2]].wide();
                    const auto normal = math::normalized(math::cross(q - p, r - p));
                    add(3, thing.instance, p, q, normal);
                    add(3, thing.instance, q, r, normal);
                }
                continue;
            }
            const auto p = std::uint32_t(&patch - shape.patches.data());
            if (patch.kind == rz::PatchKind::Sweep && (layers.surfaces || ofPlatform[p])) {
                const auto& sweep = shape.sweeps[patch.data];
                const auto line = [&](prkos::math::Vec2 from, prkos::math::Vec2 to) {
                    if (contains(shape, p, (from + to) * .5)) {
                        const auto a = evaluate(shape, p, 0, from), e = evaluate(shape, p, 0, to);
                        add(ofPlatform[p] ? 6 : 4, thing.instance, a.at, e.at, a.normal);
                    }
                };
                const std::uint32_t every = std::max(1u, sweep.lanes() / 8);
                for (std::uint32_t j = 0; j <= sweep.lanes(); j += every) {
                    if (ofPlatform[p] && (j == 0 || j == sweep.lanes())) {
                        continue; // its borders are drawn there
                    }
                    for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
                        line({double(i), double(j)}, {i + 1., double(j)});
                    }
                }
            }
        }
    }
}

void RhizomeLines::gather(const rhizome::Experiment& experiment, const RhizomeLayers& layers, double share) {
    spans_.clear();
    used_ = 0;
    const auto& scene = experiment.scene();
    const auto& growth = experiment.growth();
    const auto& trail = growth.trail();
    const auto keep = [&](std::deque<Kept>& into, std::size_t k, std::uint64_t base,
                          const rz::TrailPage& page, std::span<const rz::TrailPoint> points) -> const Kept& {
        if (k == into.size()) {
            into.emplace_back().id = base + k;
        }
        auto& kept = into[k];
        const auto& first = points.front();
        // A new line may count its revisions as the last one did: look at where it lies, too.
        const bool same = kept.count == points.size() && kept.owner == page.owner &&
                          kept.points[0].x == first.at.x && kept.points[0].y == first.at.y &&
                          kept.points[kept.count - 1].alongM == points.back().alongM &&
                          kept.points[kept.count - 1].x == points.back().at.x &&
                          kept.points[kept.count - 1].z == points.back().at.z;
        if (!same) {
            kept.owner = page.owner;
            kept.count = std::uint32_t(points.size());
            kept.revision = ++serial_;
            kept.low = page.low.wide();
            kept.high = page.high.wide();
            for (std::uint32_t q = 0; q < kept.count; ++q) {
                kept.points[q] = pointOf(points[q].at.wide(), points[q].normal.wide(), points[q].alongM);
            }
        }
        return kept;
    };
    if (layers.portals || layers.joints || layers.surfaces || layers.platforms) {
        still(experiment, layers);
        for (const auto& [kept, style] : stillStyles_) {
            show(experiment, *kept, style);
        }
    } else if (!still_.empty()) {
        still_.clear();
        stillStyles_.clear();
        stillTopology_ = ~0ull;
    }
    if (layers.reference && experiment.reference) {
        const auto& old = *experiment.reference;
        for (std::size_t k = 0; k < old.pages.size(); ++k) {
            const auto& page = old.pages[k];
            show(experiment,
                 keep(reference_, k, 1ull << 40, page, std::span(old.points).subspan(page.first, page.count)),
                 {amber, lineM * .7f, 0, layers.through});
        }
    }
    if (growth.state() == rz::GrowthState::Empty || trail.points().empty()) {
        return;
    }
    const double shown = growth.shownM(share);
    if (layers.trail) {
        for (std::size_t k = 0; k < trail.pages().size(); ++k) {
            const auto& page = trail.pages()[k];
            show(experiment, keep(trail_, k, 0, page, trail.pointsOf(page)),
                 {green, lineM, 0, layers.through}, float(shown));
        }
    }
    const auto dot = [&](rz::Instance owner, Vec3 at, Vec3 normal, const std::array<float, 4>& colour,
                         float radius) {
        const std::array<std::array<Vec3, 2>, 2> two{{{at, normal}, {at, normal}}};
        stroke(experiment, owner, two, {colour, radius, 0, layers.through});
    };
    const auto line = [&](rz::Instance owner, Vec3 a, Vec3 b, Vec3 normal, const std::array<float, 4>& colour,
                          float radius) {
        const std::array<std::array<Vec3, 2>, 2> two{{{a, normal}, {b, normal}}};
        stroke(experiment, owner, two, {colour, radius, 0, layers.through});
    };
    if (layers.goal && experiment.goal()) {
        if (const auto there = evaluate(scene.surfaces, *experiment.goal()); there.valid) {
            dot(experiment.goal()->instance, there.at, there.normal, red, .035f);
        }
    }
    std::uint32_t page{};
    const auto tip = trail.at(shown, &page);
    const auto owner = trail.pages()[page].owner;
    const auto at = tip.at.wide(), normal = tip.normal.wide();
    if (layers.normals) {
        line(owner, at, at + normal * .22, normal, blue, thinM);
        line(owner, at, at + growth.tangent() * .22, normal, yellow, thinM);
    }
    const auto& d = growth.decision();
    if (layers.candidates && d.number > 0) {
        const auto left = math::cross(d.normal, d.tangent);
        for (int k = 0; k < d.count; ++k) {
            const auto& c = d.candidates[std::size_t(k)];
            const auto way = d.tangent * std::cos(c.turnRad) + left * std::sin(c.turnRad);
            const bool passed =
                c.tried && (c.end == rz::TraceEnd::Success || c.end == rz::TraceEnd::Deferred);
            // Longer than the move would be, which hardly leaves the tip.
            const auto from = d.where + d.normal * .01;
            line(d.at.instance, from, from + way * (k == d.chosen ? .3 : .22), d.normal,
                 k == d.chosen ? white
                 : !c.tried    ? grey
                 : passed      ? green
                               : red,
                 k == d.chosen ? .007f : thinM);
        }
    }
    if (layers.plan && growth.hasGoal() && scene.surfaces.valid(growth.tip().instance)) {
        // All of it, seen through whatever stands before it: a line for every so many stops on one thing.
        const auto way = rhizome::plannedWay(experiment);
        std::vector<std::array<Vec3, 2>> part;
        for (std::size_t k = 0; k < way.stops.size(); ++k) {
            const auto& stop = way.stops[k];
            part.push_back({stop.at, {}});
            const bool last = k + 1 == way.stops.size();
            if (last || part.size() == LineSpan::most || !(way.stops[k + 1].instance == stop.instance)) {
                stroke(experiment, stop.instance, part, {turquoise, .012f, .09f, true});
                part.clear();
                if (!last && way.stops[k + 1].instance == stop.instance) {
                    part.push_back({stop.at, {}});
                }
            }
        }
        const auto mark = [&](rz::Instance on, Vec3 place, const std::array<float, 4>& colour, float radius) {
            const std::array<std::array<Vec3, 2>, 2> two{{{place, {}}, {place, {}}}};
            stroke(experiment, on, two, {colour, radius, 0, true});
        };
        for (const auto& crossing : way.crossings) {
            mark(crossing.instance, crossing.at, pink, .13f);
        }
        if (way.stops.size() > 1) {
            const auto& next = way.next();
            if (next.instance == way.stops.front().instance) {
                const std::array<std::array<Vec3, 2>, 2> now{{{way.stops.front().at, {}}, {next.at, {}}}};
                stroke(experiment, next.instance, now, {yellow, .014f, 0, true});
            }
            mark(next.instance, next.at, yellow, .13f);
        }
    }
    if (layers.trail) {
        dot(owner, at, normal, white, .024f);
    }
}
} // namespace atlas
