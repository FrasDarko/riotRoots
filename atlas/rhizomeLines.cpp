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
/// Pieces of lines are packed by parts of the level so wide, metres, and once there are so many points.
constexpr float cellM = 8;
constexpr std::uint32_t settleAt = 32;

SurfacePoint pointOf(Vec3 at, Vec3 normal, double along, bool gap = false) {
    return {float(at.x),     float(at.y),     float(at.z),     float(along),
            float(normal.x), float(normal.y), float(normal.z), gap ? 1.f : 0.f};
}
std::size_t bucketOf(double share, std::size_t buckets) {
    return std::min(buckets - 1, std::size_t(std::clamp(share, 0., 1.) * double(buckets)));
}
/// A place on the line of a branch.
struct Place {
    rz::Instance owner{};
    Vec3 at{}, normal{};
};
Place placeOn(rz::Plant::Line line, double alongM) {
    for (const auto& page : line.pages) {
        const auto points = line.points.subspan(page.first, page.count);
        if (&page != &line.pages.back() && points.back().alongM < alongM) {
            continue;
        }
        std::size_t k = 1;
        while (k + 1 < points.size() && points[k].alongM < alongM) {
            ++k;
        }
        if (points.size() < 2) {
            return {page.owner, points[0].at.wide(), points[0].normal.wide()};
        }
        const auto &a = points[k - 1], &b = points[k];
        const double t =
            std::clamp((alongM - a.alongM) / std::max(double(b.alongM) - a.alongM, 1e-9), 0., 1.);
        return {page.owner, math::lerp(a.at.wide(), b.at.wide(), t), b.normal.wide()};
    }
    return {};
}
} // namespace

const std::array<float, 4>& RhizomeLines::colourOf(int depth) {
    static constexpr std::array<std::array<float, 4>, orders> colours{
        {green, {.1f, .85f, .85f, 1}, {1, .9f, .2f, 1}, {1, .5f, .1f, 1}, {.7f, .42f, 1, 1}}};
    return colours[std::size_t(std::clamp(depth, 0, int(orders) - 1))];
}

const std::array<float, 4>& RhizomeLines::colourOfWorth(double worth) {
    static constexpr std::array<std::array<float, 4>, worths> colours{{{.2f, .3f, .95f, 1},
                                                                       {.15f, .5f, 1, 1},
                                                                       {.12f, .72f, .95f, 1},
                                                                       {.2f, .85f, .7f, 1},
                                                                       {.55f, .9f, .4f, 1},
                                                                       {.9f, .9f, .25f, 1},
                                                                       {1, .75f, .15f, 1},
                                                                       {1, .5f, .08f, 1}}};
    return colours[bucketOf(worth, worths)];
}
const std::array<float, 4>& RhizomeLines::colourOfFullness(double fullness) {
    static constexpr std::array<std::array<float, 4>, fills> colours{{{.88f, .93f, 1, 1},
                                                                      {1, .84f, .88f, 1},
                                                                      {1, .66f, .8f, 1},
                                                                      {1, .46f, .7f, 1},
                                                                      {1, .26f, .58f, 1},
                                                                      {.95f, .05f, .45f, 1}}};
    return colours[bucketOf(fullness, fills)];
}

void RhizomeLines::clear() {
    trail_.clear();
    reference_.clear();
    settled_.clear();
    ends_.clear();
    filled_.clear();
    filledFor_ = {};
    packed_.clear();
    referenceSerial_ = 0;
    tick_ = ~0ull;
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

namespace {
/// Every patch of a thing as lines over it, by how well it shows there: `line(bucket, from, to, normal)`, of
/// RhizomeLines::worths what can not be got to.
template <class Line>
void showing(const rhizome::Experiment& experiment, rz::Instance instance, const std::vector<bool>& reach,
             Line&& line) {
    constexpr double apartM = .3, pieceM = .1;
    const auto& surfaces = experiment.scene().surfaces;
    const auto& shape = surfaces.shape(instance);
    const auto& appeal = experiment.plant().habitat().appeal;
    const auto& where = surfaces.placement(instance);
    for (std::uint32_t p = 0; p < shape.patches.size(); ++p) {
        const auto& patch = shape.patches[p];
        const auto bucketAt = [&](Vec3 at, Vec3 normal) {
            return reach[p] ? bucketOf(appeal.at(patch.role, where.toLevel(at), where.turned(normal)).worth,
                                       RhizomeLines::worths)
                            : RhizomeLines::worths;
        };
        if (patch.kind == rz::PatchKind::Plane) {
            const auto& plane = shape.planes[patch.data];
            double left = 1e30, right = -1e30, low = 1e30, high = -1e30;
            for (auto b = patch.border; b < patch.border + patch.borders; ++b) {
                const auto away = cornerOf(shape, shape.borders[b], false) - plane.origin;
                const double u = math::dot(away, plane.u), v = math::dot(away, plane.v);
                left = std::min(left, u), right = std::max(right, u);
                low = std::min(low, v), high = std::max(high, v);
            }
            const auto normal = math::cross(plane.u, plane.v);
            for (double v = low + apartM / 2; v < high; v += apartM) {
                const auto at = [&](double u) { return plane.origin + plane.u * u + plane.v * v; };
                double from = left;
                std::size_t last = RhizomeLines::worths + 1; // nothing there
                for (double u = left; u < right + pieceM; u += pieceM) {
                    const double middle = u + pieceM / 2;
                    const auto now = middle < right && contains(shape, p, {middle, v})
                                         ? bucketAt(at(middle), normal)
                                         : RhizomeLines::worths + 1;
                    if (now != last) {
                        if (last <= RhizomeLines::worths) {
                            line(last, at(from), at(u), normal);
                        }
                        from = u;
                        last = now;
                    }
                }
            }
        } else if (patch.kind == rz::PatchKind::Sweep) {
            const auto& sweep = shape.sweeps[patch.data];
            const std::uint32_t every = std::max(1u, sweep.lanes() / 8);
            for (std::uint32_t j = 0; j <= sweep.lanes(); j += every) {
                for (std::uint32_t i = 0; i < sweep.steps(); ++i) {
                    const prkos::math::Vec2 from{double(i), double(j)}, to{i + 1., double(j)};
                    if (contains(shape, p, (from + to) * .5)) {
                        const auto a = evaluate(shape, p, 0, from), e = evaluate(shape, p, 0, to);
                        line(bucketAt((a.at + e.at) * .5, a.normal), a.at, e.at, a.normal);
                    }
                }
            }
        } else {
            const auto& mesh = shape.meshes[patch.data];
            for (std::uint32_t t = 0; t < mesh.triangles; ++t) {
                const auto& c = shape.triangles[mesh.triangle + t].corner;
                const auto q = shape.vertices[c[0]].wide(), r = shape.vertices[c[1]].wide(),
                           s = shape.vertices[c[2]].wide();
                const auto normal = math::normalized(math::cross(r - q, s - q));
                line(bucketAt((q + r + s) * (1. / 3), normal), q, r, normal);
            }
        }
    }
}
} // namespace
/// What only changes with the scene: borders by kind, the triangles of joints, platforms, and how surfaces
/// show.
void RhizomeLines::still(const rhizome::Experiment& experiment, const RhizomeLayers& layers) {
    const auto& surfaces = experiment.scene().surfaces;
    const bool same = layers.portals == stillFor_.portals && layers.joints == stillFor_.joints &&
                      layers.surfaces == stillFor_.surfaces && layers.platforms == stillFor_.platforms &&
                      layers.affinity == stillFor_.affinity && layers.through == stillFor_.through;
    const auto origin = experiment.origin() ? experiment.origin()->at : rz::SurfaceRef{};
    if (same && stillTopology_ == surfaces.topology() && (!layers.affinity || stillFrom_ == origin)) {
        return;
    }
    stillFrom_ = origin;
    stillFor_ = layers;
    stillTopology_ = surfaces.topology();
    still_.clear();
    stillStyles_.clear();
    platforms_ = {};
    struct Kind {
        Style style;
        Kept* open{};
    };
    constexpr std::size_t outOfReach = 9, shows = 10; // from there on by colourOfWorth()
    std::array<Kind, shows + worths> kinds{{{{turquoise, thinM, 0, layers.through}},
                                            {{red, thinM, .02f, layers.through}},
                                            {{ice, thinM, 0, layers.through}},
                                            {{orange, .002f, 0, layers.through}},
                                            {{yellow, .0025f, 0, layers.through}},
                                            {{red, .008f, .04f, layers.through}},
                                            {{violet, thinM, 0, layers.through}},
                                            {{white, .011f, 0, layers.through}},
                                            {{red, .011f, .03f, layers.through}},
                                            {{{.45f, .47f, .5f, .8f}, .006f, 0, layers.through}}}};
    for (std::size_t k = 0; k < worths; ++k) {
        kinds[shows + k].style = {colourOfWorth((double(k) + .5) / double(worths)), .008f, 0, layers.through};
    }
    const auto reach =
        layers.affinity ? rhizome::reachable(surfaces, origin) : std::vector<std::vector<bool>>{};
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
        for (std::uint32_t b = 0;
             (layers.portals || layers.platforms || layers.affinity) && b < shape.borders.size(); ++b) {
            const auto& border = shape.borders[b];
            if (border.twin != rz::none && border.twin < b) {
                continue; // drawn with the other side
            }
            const bool one = ofPlatform[border.patch],
                       other = border.twin != rz::none && ofPlatform[shape.borders[border.twin].patch];
            const bool shut = layers.affinity &&
                              (border.twin == rz::none || !surfaces.isOpen(thing.instance, border.portal));
            if (!layers.portals && !one && !other && !shut) {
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
        if (layers.affinity) {
            showing(experiment, thing.instance, reach[thing.instance.index],
                    [&](std::size_t bucket, Vec3 a, Vec3 b, Vec3 normal) {
                        add(bucket == worths ? outOfReach : shows + bucket, thing.instance, a, b, normal);
                    });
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

void RhizomeLines::add(Pack& pack, rz::Instance owner, int depth, std::span<const rz::TrailPoint> points,
                       double shift, double scale) {
    // A line longer than what is left goes on in another span, from the same point.
    while (points.size() > 1) {
        const auto cell = [](float v) { return int(std::floor(v / cellM)); };
        const int column = cell(points[1].at.x), row = cell(points[1].at.y);
        auto open = std::ranges::find_if(pack.open, [&](const Pack::Open& o) {
            return o.owner == owner && o.depth == depth && o.column == column && o.row == row;
        });
        if (open == pack.open.end()) {
            pack.open.push_back({owner, depth, column, row, std::size_t(-1)});
            open = pack.open.end() - 1;
        }
        if (open->span == std::size_t(-1) || pack.spans[open->span].count + 2 > LineSpan::most) {
            open->span = pack.used++;
            if (open->span == pack.spans.size()) {
                pack.spans.emplace_back().id = pack.base + open->span;
            }
            auto& fresh = pack.spans[open->span];
            fresh.owner = owner;
            fresh.count = 0;
            fresh.low = {1e30, 1e30, 1e30};
            fresh.high = {-1e30, -1e30, -1e30};
            if (pack.leads) {
                fresh.points[fresh.count++] = pointOf(points[0].at.wide(), {}, -1e9, true);
            }
            pack.depth.push_back(depth);
        }
        auto& kept = pack.spans[open->span];
        std::size_t taken = std::min(points.size(), LineSpan::most - kept.count);
        for (std::size_t k = 2; k < taken; ++k) { // as far as this part of the level goes, and a point more
            if (cell(points[k].at.x) != column || cell(points[k].at.y) != row) {
                taken = k + 1;
            }
        }
        for (const auto& p : points.first(taken)) {
            kept.points[kept.count++] = pointOf(p.at.wide(), p.normal.wide(), p.alongM * scale + shift);
            kept.low = {std::min<double>(kept.low.x, p.at.x), std::min<double>(kept.low.y, p.at.y),
                        std::min<double>(kept.low.z, p.at.z)};
            kept.high = {std::max<double>(kept.high.x, p.at.x), std::max<double>(kept.high.y, p.at.y),
                         std::max<double>(kept.high.z, p.at.z)};
        }
        kept.points[kept.count - 1].gap = 1;
        kept.revision = ++serial_;
        points = points.subspan(taken - 1);
    }
}

void RhizomeLines::filling(const rhizome::Experiment& experiment, const RhizomeLayers& layers) {
    const auto& plant = experiment.plant();
    const auto& surfaces = experiment.scene().surfaces;
    const Filled now{plant.planting(), plant.count().ticks, layers.affinity};
    const bool other = now.planting != filledFor_.planting || now.dots != filledFor_.dots;
    const auto time = std::chrono::steady_clock::now();
    if (plant.counting() && !(now == filledFor_) &&
        (other || time - filledAt_ > std::chrono::milliseconds(400))) {
        filledFor_ = now;
        filledAt_ = time;
        filled_.clear();
        const auto& cells = plant.habitat().cells;
        const double apartM = cells.cellM() / 2;
        for (rz::BranchId id = 0; id < plant.size(); ++id) {
            const auto line = plant.line(id);
            double dottedM = -apartM;
            for (const auto& page : line.pages) {
                if (!surfaces.valid(page.owner)) {
                    continue;
                }
                const auto& patches = surfaces.shape(page.owner).patches;
                const auto points = line.points.subspan(page.first, page.count);
                const auto fullness = [&](std::size_t k) { // of the piece that ends there
                    const auto &a = points[k - 1], &b = points[k];
                    return cells.fullness(page.owner, patches[a.patch].region,
                                          (a.at.wide() + b.at.wide()) * .5,
                                          a.normal.wide() + b.normal.wide());
                };
                for (std::size_t k = 1; k < points.size() && now.dots; ++k) {
                    // White ones on everything would only be in the way.
                    if (const double full = fullness(k);
                        bucketOf(full, fills) > 0 && points[k].alongM - dottedM > apartM) {
                        dottedM = points[k].alongM;
                        const std::array dot{points[k], points[k]};
                        add(filled_, page.owner, int(bucketOf(full, fills)), dot);
                    }
                }
                for (std::size_t from = 0, k = 1; k < points.size() && !now.dots; ++k) {
                    const auto bucket = bucketOf(fullness(k), fills);
                    if (k + 1 == points.size() || bucketOf(fullness(k + 1), fills) != bucket) {
                        add(filled_, page.owner, int(bucket), points.subspan(from, k + 1 - from));
                        from = k;
                    }
                }
            }
        }
    }
    for (std::size_t k = 0; k < filled_.used; ++k) {
        show(experiment, filled_.spans[k],
             {colourOfFullness((filled_.depth[k] + .5) / double(fills)), now.dots ? .03f : lineM * 1.1f, 0,
              layers.through});
    }
}

/// Side branches: what of them no longer changes, once; their ends, once a tick.
void RhizomeLines::branches(const rhizome::Experiment& experiment, const RhizomeLayers& layers,
                            double share) {
    const auto& plant = experiment.plant();
    if (planting_ != plant.planting()) {
        planting_ = plant.planting();
        settled_.clear();
        ends_.clear();
        packed_.clear();
        tick_ = ~0ull;
    }
    if (tick_ != plant.count().ticks || packed_.size() != plant.size()) {
        tick_ = plant.count().ticks;
        ends_.clear();
        packed_.resize(plant.size());
        for (rz::BranchId id = 1; id < plant.size(); ++id) {
            const auto* tip = plant.tip(id);
            const auto line = plant.line(id);
            auto& packed = packed_[id];
            if (!tip && packed == line.points.size()) {
                continue; // most of them, once they are done
            }
            const auto depth = plant.branch(id).depth;
            auto settled = std::uint32_t(line.points.size());
            if (tip) { // its last points may still move on, and those of the last tick are not shown at once
                settled -= std::min(settled, 3u);
                while (settled > packed && line.points[settled - 1].alongM > float(tip->shownM(0))) {
                    --settled;
                }
                settled = settled > packed + settleAt ? settled : packed;
            }
            // In shares of the last tick, so that one length to draw up to does for all tips: -1 was the end
            // before it, 0 is the end now.
            const double last = tip ? tip->lengthM() - tip->shownM(0) : 0;
            for (const auto& page : line.pages) {
                const auto piece = [&](std::uint32_t from, std::uint32_t to) {
                    from = std::max(from, page.first);
                    to = std::min(to, page.first + page.count);
                    return to > from + 1 ? line.points.subspan(from, to - from)
                                         : std::span<const rz::TrailPoint>{};
                };
                // The point where one piece ends begins the next.
                const auto done = packed > 0 ? packed - 1 : 0;
                add(settled_, page.owner, depth, settled > packed ? piece(done, settled) : piece(0, 0));
                if (tip) {
                    const double scale = last > 1e-9 ? 1 / last : 1;
                    add(ends_, page.owner, depth,
                        piece(settled > 0 ? settled - 1 : 0, page.first + page.count),
                        last > 1e-9 ? -tip->lengthM() * scale : -tip->lengthM() - 2, scale);
                }
            }
            packed = settled;
        }
    }
    const auto draw = [&](const Pack& pack, float untilM) {
        for (std::size_t k = 0; k < pack.used; ++k) {
            show(experiment, pack.spans[k], {colourOf(pack.depth[k]), lineM * .85f, 0, layers.through},
                 untilM);
        }
    };
    draw(settled_, 1e9f);
    draw(ends_, float(share - 1));
}

void RhizomeLines::tips(const rhizome::Experiment& experiment, const RhizomeLayers& layers, double share) {
    const auto& plant = experiment.plant();
    if (experiment.selected() != rz::mainStem) {
        const auto line = plant.line(experiment.selected());
        const auto place = placeOn(line, plant.shownM(experiment.selected(), share));
        const std::array<std::array<Vec3, 2>, 2> two{{{place.at, place.normal}, {place.at, place.normal}}};
        stroke(experiment, place.owner, two, {pink, .045f, 0, layers.through});
    }
    dotted_.clear();
    const auto put = [&](rz::BranchId id) {
        const auto place = placeOn(plant.line(id), plant.shownM(id, share));
        auto found = std::ranges::find(dotted_, place.owner, &std::pair<rz::Instance, Kept*>::first);
        if (found == dotted_.end()) {
            if (used_ == moving_.size()) {
                moving_.emplace_back().id = (3ull << 40) + used_;
            }
            auto& fresh = moving_[used_++];
            fresh.owner = place.owner;
            fresh.count = 0;
            fresh.revision = ++serial_;
            fresh.low = fresh.high = place.at;
            dotted_.push_back({place.owner, &fresh});
            found = dotted_.end() - 1;
        }
        auto& kept = *found->second;
        if (kept.count + 2 <= kept.points.size()) {
            kept.points[kept.count++] = pointOf(place.at, place.normal, 0);
            kept.points[kept.count++] = pointOf(place.at, place.normal, 0, true);
            kept.low = {std::min(kept.low.x, place.at.x), std::min(kept.low.y, place.at.y),
                        std::min(kept.low.z, place.at.z)};
            kept.high = {std::max(kept.high.x, place.at.x), std::max(kept.high.y, place.at.y),
                         std::max(kept.high.z, place.at.z)};
        }
    };
    for (const auto id : plant.open()) {
        const auto branch = plant.branch(id);
        if (!branch.held && branch.state == rz::GrowthState::Growing) {
            put(id);
        }
    }
    const auto state = plant.main().state();
    if (state == rz::GrowthState::Growing || state == rz::GrowthState::Paused) {
        put(rz::mainStem);
    } else {
        const auto place = placeOn(plant.line(rz::mainStem), plant.main().lengthM());
        const std::array<std::array<Vec3, 2>, 2> two{{{place.at, place.normal}, {place.at, place.normal}}};
        stroke(experiment, place.owner, two, {grey, .024f, 0, layers.through});
    }
    for (const auto& [owner, kept] : dotted_) {
        show(experiment, *kept, {white, .024f, 0, layers.through});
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
    if (layers.portals || layers.joints || layers.surfaces || layers.platforms || layers.affinity) {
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
        if (referenceSerial_ != old.serial) {
            referenceSerial_ = old.serial;
            reference_.clear();
            for (const auto& page : old.pages) {
                add(reference_, page.owner, 0, std::span(old.points).subspan(page.first, page.count));
            }
        }
        for (std::size_t k = 0; k < reference_.used; ++k) {
            show(experiment, reference_.spans[k], {amber, lineM * .7f, 0, layers.through});
        }
    }
    if (growth.state() == rz::GrowthState::Empty || trail.points().empty()) {
        return;
    }
    const double shown = growth.shownM(share);
    if (layers.saturation) {
        filling(experiment, layers);
    } else if (filled_.used > 0) {
        filled_.clear();
        filledFor_ = {};
    }
    if (layers.trail && (!layers.saturation || layers.affinity)) {
        for (std::size_t k = 0; k < trail.pages().size(); ++k) {
            const auto& page = trail.pages()[k];
            show(experiment, keep(trail_, k, 0, page, trail.pointsOf(page)),
                 {green, lineM, 0, layers.through}, float(shown));
        }
        branches(experiment, layers, share);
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
    if (layers.trail) {
        tips(experiment, layers, share);
    }
    // The rest is of the branch that is looked at closely.
    const auto* tip = experiment.plant().tip(experiment.selected());
    if (!tip) {
        return;
    }
    if (layers.normals) {
        const auto place = placeOn(experiment.plant().line(experiment.selected()), tip->shownM(share));
        line(place.owner, place.at, place.at + place.normal * .22, place.normal, blue, thinM);
        line(place.owner, place.at, place.at + tip->tangent() * .22, place.normal, yellow, thinM);
    }
    const auto& d = tip->decision();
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
    if (layers.plan && tip == &growth && growth.hasGoal() && scene.surfaces.valid(growth.tip().instance)) {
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
}
} // namespace atlas
