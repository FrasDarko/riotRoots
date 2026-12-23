// The peeled rock of a scene (peel.hpp) for the painter: the surfaces it grows on, and which patch every
// pixel of a tile lies in or beside.
#include "painterInternal.hpp"
#include "surfaceFinish.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using Data = PreparedScene::Data;
constexpr double perM = visual::unitsPerMetre;

/// The joint of the drawn plates (the shingles of step 2c) nearest to a point of a face of this kind.
peel::Crack crackAt(const scene::Shingles& plates, int kind, double ribAngle, double x, double y) {
    const double a = ribAngle * jsm::PI / 180 * plates.turn, c = jsm::cos(a), s = jsm::sin(a);
    const double u = x * c + y * s, v = -x * s + y * c;
    ShingleGrid grid;
    shingleGrid(grid, plates, shingleSalt(kind), u, u, v, v);
    const ShingleJoint joint = shingleJoint(grid, plates, u, v);
    if (!joint.plate) {
        return {};
    }
    // (along the joint: its normal turned by a right angle, back in the world)
    const double tu = -joint.gv, tv = joint.gu;
    return {joint.distance / perM, {tu * c - tv * s, tu * s + tv * c}};
}
} // namespace

void preparePeels(Data& d, const scene::Scene& scene, const Data* previous) {
    peel::Site body{FaceInfo::bodyPeels, {}, {}, {}}, gallery{FaceInfo::galleryPeels, {}, {}, {}};
    for (const scene::Prism& p : scene.prisms) {
        if (p.kind == scene::KIND.BODY && p.relief > 0) {
            body.faces.push_back(&p.front);
            for (const Ring& r : p.front) { // (the back wall shows through the openings only)
                if (r.size() >= 6 && core::ringArea(r) < 0) {
                    gallery.within.push_back(&r);
                }
            }
        } else if (p.kind == scene::KIND.RECESS && p.relief > 0) {
            gallery.faces.push_back(&p.front);
        }
    }
    std::uint64_t cracks = 0;
    if (scene.style.shingles) {
        const scene::Shingles& plates = *scene.style.shingles;
        for (const double v : {plates.size[0], plates.size[1], plates.turn, plates.jitter, d.ribAngle}) {
            cracks = (cracks ^ std::bit_cast<std::uint64_t>(v)) * 0x100000001b3ull;
        }
        const auto cracksOf = [&](int kind) -> std::function<peel::Crack(double, double)> {
            if (!d.volumeKind[static_cast<size_t>(kind)]) {
                return {};
            }
            cracks += static_cast<std::uint64_t>(kind) + 1;
            return [&plates, kind, angle = d.ribAngle](double x, double y) {
                return crackAt(plates, kind, angle, x, y);
            };
        };
        body.crack = cracksOf(scene::KIND.BODY);
        gallery.crack = cracksOf(scene::KIND.RECESS);
    }
    std::vector<peel::Site> sites{std::move(body)};
    if (!gallery.within.empty()) {
        sites.push_back(std::move(gallery));
    }
    peel::Input input{.worldSeed = scene.worldSeed,
                      .noiseSeed = scene.noiseSeed,
                      .amount = scene.visual.params.peel,
                      .bedding = &d.bedding,
                      .frame = {scene.visual.originM[0], scene.visual.originM[1]}};
    if (!d.ochre) {
        input.amount = 0;
    }
    std::vector<std::array<double, 2>> tips;
    if (d.plan && d.finish.spalling.enabled && d.finish.rockStrength.value_or(1) > 0) {
        input.finish = &d.finish;
        input.frame = d.plan->frame;
        // Only the fractures that reach the lower rim can seed a loss on the rock below.
        for (const auto& plate : d.plan->plates) {
            for (const auto& stroke : plate.cracks) {
                for (const double t : {0., 1.}) {
                    const double s = stroke.x + t * stroke.dx, v = stroke.y + t * stroke.dy;
                    const auto rim = std::ranges::lower_bound(plate.rim, s, {}, &RimPoint::s);
                    if (s < 0 || rim == plate.rim.end() || v < 0 || v + .08 < rim->bottom - rim->top) {
                        continue;
                    }
                    tips.push_back(
                        {input.frame.originXM + plate.left + plate.step * (rim - plate.rim.begin()),
                         input.frame.originYM + rim->bottom});
                }
            }
        }
        std::ranges::sort(tips);
        input.geology = [&](double x, double y) {
            const auto g = geologyAt(d.finish, d.plan->dip, x, y);
            double tip = 1e9;
            for (auto it = std::ranges::lower_bound(tips, x - .2, {}, [](const auto& p) { return p[0]; });
                 it != tips.end() && (*it)[0] < x + .2; it++) {
                tip = std::min(tip, std::hypot((*it)[0] - x, (*it)[1] - y));
            }
            const auto& wear = d.finish.erosion;
            const double loss =
                wear.enabled ? std::min(wear.limitM, wear.intensityM * jsm::pow(1 - g.hard, 1.4)) : 0;
            return std::array{std::max(0., g.hard - 1.6 * loss),
                              d.finish.strata.enabled ? std::abs(g.boundary) : 1e9, tip};
        };
        cracks ^= d.finishStats.key;
    }
    if (!(input.amount > 0) && !input.finish) {
        return;
    }
    d.peelsKey = peel::key(input, sites, cracks);
    if (previous && previous->peels && previous->peelsKey == d.peelsKey) {
        d.peels = previous->peels;
        d.peelStats = previous->peelStats;
        d.peelStats.milliseconds = 0;
        d.peelStats.reused = true;
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    d.peels = std::make_shared<const peel::Field>(peel::grow(input, sites));
    d.peelStats = {
        d.peels->kept, static_cast<int>(d.peels->patches.size()), d.peels->bytes(),
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(), false};
}

void peelField(const Data& d, PaintContext::Buffers& b, double S, double ox, double oy, int w, int h) {
    const size_t stride = static_cast<size_t>(w), n = stride * static_cast<size_t>(h);
    b.peelPatch.assign(n, 0);
    b.peelEdge.assign(n, 0);
    b.peelInside.assign(n, 0);
    b.peelDist.assign(n, NO_DISTANCE);
    const double pixelM = 1 / (S * perM), vx1 = ox + w / S, vy1 = oy + h / S;
    const peel::Field& field = *d.peels;
    for (size_t k = 0; k < field.patches.size(); k++) {
        const peel::Patch& p = field.patches[k];
        if (p.bbox[2] + 2 * perM < ox || p.bbox[0] - 2 * perM > vx1 || p.bbox[3] + 2 * perM < oy ||
            p.bbox[1] - 2 * perM > vy1 || peel::seen(p, pixelM) == 0) {
            continue;
        }
        const std::array<double, 2> reach = peel::reach(p, pixelM);
        const double out = reach[0] * perM, in = reach[1] * perM, most = std::max(out, in);
        const auto mine = [&](size_t i) { return d.faces[b.gb[i].face].peels == p.site; };
        const auto id = static_cast<std::uint32_t>(k + 1);
        b.scanner.begin();
        for (const Ring& r : p.rings) {
            b.scanner.addRing(r.data(), r.size(), ox, oy, S);
        }
        b.scanner.scan(0.5, 1, h, false, [&](int row, double xa, double xb) {
            const int xs = raster::centreStart(xa, w), xe = raster::centreStart(xb, w);
            for (int x = xs; x < xe; x++) {
                const size_t i = static_cast<size_t>(row) * stride + static_cast<size_t>(x);
                if (mine(i)) {
                    b.peelPatch[i] = id;
                    b.peelInside[i] = 1;
                    b.peelEdge[i] = 0; // (a neighbouring patch may have reached here from outside)
                    b.peelDist[i] = NO_DISTANCE;
                }
            }
        });
        for (std::uint32_t e = p.edgeBegin; e < p.edgeEnd; e++) {
            const peel::Edge& edge = field.edges[e];
            const double ax = edge.ax, ay = edge.ay, dx = edge.bx - ax, dy = edge.by - ay,
                         l = dx * dx + dy * dy;
            const int x0 = std::max(0, static_cast<int>((std::min(ax, ax + dx) - most - ox) * S)),
                      x1 = std::min(w - 1, static_cast<int>((std::max(ax, ax + dx) + most - ox) * S)),
                      y0 = std::max(0, static_cast<int>((std::min(ay, ay + dy) - most - oy) * S)),
                      y1 = std::min(h - 1, static_cast<int>((std::max(ay, ay + dy) + most - oy) * S));
            for (int y = y0; y <= y1; y++) {
                const double py = oy + (y + 0.5) / S - ay;
                for (int x = x0; x <= x1; x++) {
                    const double px = ox + (x + 0.5) / S - ax;
                    const double t = l > 0 ? core::clamp((px * dx + py * dy) / l, 0, 1) : 0;
                    const double ex = px - t * dx, ey = py - t * dy, dist = std::sqrt(ex * ex + ey * ey);
                    const size_t i = static_cast<size_t>(y) * stride + static_cast<size_t>(x);
                    const bool inside = b.peelInside[i] != 0;
                    if (dist >= b.peelDist[i] || dist > (inside ? in : out) ||
                        (inside ? b.peelPatch[i] != id : !mine(i))) {
                        continue;
                    }
                    b.peelPatch[i] = id;
                    b.peelEdge[i] = e + 1;
                    b.peelDist[i] = static_cast<float>(dist);
                }
            }
        }
    }
}

PeelPixel peelPixel(const Data& d, const PaintContext::Buffers& b, size_t j, double S, double wx, double wy) {
    PeelPixel out;
    const peel::Patch& patch = d.peels->patches[b.peelPatch[j] - 1];
    const double pixelM = 1 / (S * perM);
    double gx = 0, gy = 0;
    if (b.peelEdge[j]) {
        const peel::Edge& e = d.peels->edges[b.peelEdge[j] - 1];
        const double dx = e.bx - e.ax, dy = e.by - e.ay, l = std::sqrt(dx * dx + dy * dy);
        const double t = l > 0 ? core::clamp(((wx - e.ax) * dx + (wy - e.ay) * dy) / (l * l), 0, 1) : 0;
        double ix = wx - e.ax - t * dx, iy = wy - e.ay - t * dy;
        const double dist = std::sqrt(ix * ix + iy * iy), sign = b.peelInside[j] ? 1 : -1;
        if (dist > 1e-9) { // into the patch
            ix *= sign / dist;
            iy *= sign / dist;
        }
        out.distanceM = sign * dist / perM;
        out.relief = peel::reliefAt(patch, out.distanceM, core::lerp(e.sa, e.sb, t), pixelM);
        const double way = l > 0 ? (e.sb < e.sa ? -1 : 1) * out.relief.along / l : 0;
        gx = out.relief.across * ix + way * dx;
        gy = out.relief.across * iy + way * dy;
    } else {
        out.distanceM = peel::reach(patch, pixelM)[1];
        out.relief = peel::reliefAt(patch, out.distanceM, 0, pixelM);
        out.relief.along = out.relief.across = 0;
    }
    if (out.relief.cut > 0) {
        const peel::Roughness rough = peel::floorAt(d.bedding.at(wx, wy), patch.depthM, pixelM);
        out.relief.height += rough.height * out.relief.cut;
        gx += rough.slopeX * out.relief.cut;
        gy += rough.slopeY * out.relief.cut;
    }
    if (patch.spall) {
        const double scale = d.finish.strength * d.finish.rockStrength.value_or(1);
        gx *= scale;
        gy *= scale;
        out.relief.cut *= scale;
        out.relief.height *= scale;
        out.relief.lip *= scale;
    }
    const double g = std::sqrt(gx * gx + gy * gy), k = g > peel::maxSlope ? peel::maxSlope / g : 1;
    out.slopeX = gx * k;
    out.slopeY = gy * k;
    return out;
}
} // namespace prkos::terrain::paint
