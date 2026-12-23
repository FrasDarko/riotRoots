// Relief geometry in metres. Strips are generated a column at a time, never per GPU draw.
// Each pair of sections shares the same diagonal on every tile and at every LOD.
#include "surfaceGeometry.hpp"
#include "painterContact.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using core::lerp;
using core::smoothstep;
using visual::N;
using visual::U;
constexpr double units = visual::unitsPerMetre;
using Data = PreparedScene::Data;

// The two coordinates of a vertex at fixed projected x. Depth increases away from the viewer.
struct Vertex {
    double y, depth;
};
using Section = std::array<Vertex, 9>;
struct Strip {
    Section a, b;
    double t;
    double row(size_t k) const {
        return lerp(a[k].y, b[k].y, t);
    }
    // Intersection with one of the two triangles bounded by rows k and k+1.
    double depth(double y) const {
        if (y < row(0) || y > row(a.size() - 1))
            return 0;
        size_t k = 0;
        while (k + 2 < a.size() && y > row(k + 1))
            ++k;
        const double diagonal = lerp(a[k].y, b[k + 1].y, t);
        const double base = lerp(a[k].depth, b[k + 1].depth, t);
        const auto& side = y < diagonal ? b : a;
        const auto& p = side[k];
        const auto& q = side[k + 1];
        return base + (y - diagonal) * (q.depth - p.depth) / std::max(.00001, q.y - p.y);
    }
};

// A sharp step below the lip, then a long, slightly folded face and a short sunward bevel.
// Vertices on both sides of a bed boundary coincide. The projection of the riser cannot fold.
Section bed(const Finish& f, double x, int pair, int half, double dip, double rise, double limit) {
    const auto& b = f.strata;
    const auto key = 2 * pair + half;
    const double period = b.thicknessM[0] + b.thicknessM[1];
    const double mid = lerp(b.thicknessM[0], b.thicknessM[1], U(f.seed, pair, 0, 222));
    const double y = -dip * x - bedWarp(f, x) - period * pair;
    const double top = y - (half ? period : mid) + bedBreak(f, x, key + 1);
    const double bottom = y - (half ? mid : 0) + bedBreak(f, x, key);
    const double h = bottom - top;
    const auto activity = [&](int k) {
        return smoothstep(0, .39, b.continuity + .11 - N(f.seed, x / 1.76, k, 732)) *
               (.08 + .92 * N(f.seed, x / .92, k, 733));
    };
    const double upper = activity(key + 1), lower = activity(key);
    const double exposure = f.erosion.enabled ? f.erosion.exposure : 0.;
    const double hard = geologyAt(f, dip, x, .5 * (top + bottom)).hard;
    const double wear = 1 - exposure * (.27 * N(f.seed, x / .94, key, 741) + .31 * hard);
    const double cut = std::min(limit * wear, .049 * h / std::max(.1, std::abs(rise)));
    const double variation = N(f.seed, x / .43, key, 734);
    const double angle = N(f.seed, x / 1.65, key, 735);
    const double split = smoothstep(.34, .77, N(f.seed, x / 1.33, key, 736));
    const double step = std::min(.19, (.019 + .105 * angle * variation + cut * std::abs(rise)) / h);
    const double bevel = std::min(.125, (.021 + .089 * lower * variation) / h);
    const double mass = cut * (.114 + .27 * angle + .132 * variation);
    const auto point = [&](double v, double z) { return Vertex{top + h * v - rise * z, z}; };
    const double width = .169 + .247 * N(f.seed, x / 1.49, key, 737);
    const auto mouth = [&](double strength) {
        return std::min(limit * .32, .017 * b.thicknessM[0] / std::max(.1, std::abs(rise))) * (1 - strength);
    };
    const double lip = mouth(lower);
    return {{point(0, mouth(upper)), point(step, mouth(upper) + cut * upper),
             point(.267 + .09 * angle, mass + .12 * upper * cut), point(.37 + .052 * variation, mass),
             point(1 - width - .108, mass + .14 * split * lower * cut),
             point(1 - width - .053, mass * (1 - .54 * split)),
             point(1 - width, mass + .204 * split * lower * cut),
             point(1 - std::min(bevel, width - .066), lip + (1. - .67 * split) * .83 * lower * cut),
             point(1, lip)}};
}

// A cross joint cuts through the front, tapering to zero at either end. Adjacent beds
// keep the same fracture line. The sloping shoulders are much wider than its floor.
double jointDepth(const Finish& f, double x, double y, double dip, double pixel) {
    const double across = x + .59 * y;
    const int i = visual::latticeIndex(across / 1.59);
    const double dx = across - 1.59 * (i + .22 + .56 * U(f.seed, i, 0, 784));
    if (std::abs(dx) > .33)
        return 0;
    const double gate = smoothstep(.4, .78, N(f.seed, x / 1.26, y / 1.47, 781));
    if (gate == 0)
        return 0;
    const double bend =
        .25 * (N(f.seed, x / .42, y / .49, 782) - .5) + .055 * (N(f.seed, x / .115, y / .133, 783) - .5);
    const double s = dx + bend;
    const double dist = std::abs(s);
    if (dist > .175)
        return 0;
    const double arch = 1 - smoothstep(0, .175, dist);
    const double fissure = 1 - smoothstep(0, .021 + pixel, dist);
    const double pressure = N(f.seed, x, (y + dip * x) * 1.5, 785);
    return gate * (.094 * arch * pressure + .084 * fissure * std::min(1., .017 / pixel));
}

// Ease the shoulder out before it meets a building imprint. Sample in the
// unmodified face, so the guard cannot move when the relief changes.
double freeShoulder(const ContactTile& contacts, FaceInfo front, const PlateChart& c, double x) {
    if (!contacts.hasLayer())
        return 1;
    front.slot = 0;
    front.wall = false;
    constexpr double step = .05;
    const auto column = std::floor(x / step);
    double nearest = .46;
    for (int i = -9; i <= 10; ++i) {
        const double s = (column + i) * step;
        if (std::abs(s - x) >= nearest)
            continue;
        const auto r = c.at(s);
        for (double fraction : {.035, .16, .34, .54}) {
            const double y = lerp(r.top, r.bottom, fraction);
            if (contacts.at(front, s * units, y * units, front.frontZ).any())
                nearest = std::abs(s - x);
        }
    }
    return smoothstep(.071, .46, nearest);
}

// The wide shoulder belongs to the upper plate. The recessed lower stone only
// breaks along its underside.
Section plate(const PlateChart& c, const Finish& f, double x, double rise, bool lower, double clear) {
    const auto r = c.at(x);
    const double strength = f.strength * f.plateStrength.value_or(1);
    const double h = std::max(.001, r.bottom - r.top + r.overlap * strength);
    const double margin = std::min(x - c.left, c.left + c.step * (c.rim.size() - 1) - x);
    const double safe = smoothstep(.015, .116, margin) * smoothstep(.055, .185, h);
    const double k = f.strength * f.plateStrength.value_or(1) * safe;
    const double loss = f.edge.enabled ? f.edge.maxInsetM * (1 - f.edge.intact) : 0.;
    const double sheet = f.layers.enabled ? f.layers.maxRetreatM : 0.;
    const double cap = std::min(.185 * c.depth, .043 * h / std::max(.1, std::abs(rise)));
    const double split = std::min(cap, k * r.fracture);
    const double support = std::min(cap, k * sheet);
    const auto point = [&](double v, double z) { return Vertex{r.top + h * v - rise * z, z}; };
    const double facet = r.facet;
    if (lower) {
        const double base = core::clamp(1 - (.046 + .044 * facet + .6 * split) / h, .60, .902);
        const double seat = std::min(cap, k * loss * .34);
        const double depth = std::min(cap, (.26 + .74 * facet) * seat + .57 * split + .16 * support);
        const double tongue = base + (1 - base) * (.49 + .19 * facet);
        return {{point(0, .54 * seat), point(.16, .43 * seat), point(.32, .33 * seat), point(.47, .24 * seat),
                 point(base - .092, .15 * seat), point(base - .043, .06 * seat + .28 * split),
                 point(base, .024 * seat), point(tongue, depth), point(1, .41 * depth)}};
    }
    const double run = f.edge.enabled ? k * f.edge.bevelM : 0;
    const double setback = std::min({.18 * c.depth, 1.24 * h, run * (.87 + .11 * r.tilt)}) * clear;
    const double ledge = r.fold / h;
    const double lip = .095 * support + .43 * split;
    const double back = std::min(cap, k * loss * (.27 + .33 * facet) + .24 * support + .72 * split);
    const auto under = [&](double v, double z) { return point(ledge + (1 - ledge) * v, z); };
    // Two near-coplanar sections meet at a hard arris. Vary the width of the
    // exposed facets along the bed without rounding or corrugating the large face.
    const double breakAt = .068 + .034 * r.tilt;
    return {{point(0, setback),
             point(ledge * breakAt, lerp(setback, lip, .175 + .055 * r.tilt) + .07 * split),
             point(ledge, lip), under(.19, .21 * back + .29 * split), under(.43, (.26 + .26 * facet) * back),
             under(.61, .57 * back), under(.78, (.65 + .14 * facet) * back), under(.94, .92 * back),
             point(1, back)}};
}

// A conchoidal break is bounded by oblique cutting planes. The ridge between
// cuts is an intersection of planes, not a row of isolated triangular dents.
double cleave(const PlateChart& c, const Finish& f, const RimPoint& r, double v, bool lower) {
    if (!f.edge.enabled || f.edge.intact >= 1 || !f.edge.density)
        return 0;
    const auto& e = f.edge;
    const double height = r.bottom - r.top + r.overlap * f.strength * f.plateStrength.value_or(1);
    const double fromBottom = height - v;
    const double fromLip = lower ? .14 - fromBottom : v - r.fold;
    if (fromLip < -.09 || fromBottom < 0 || (lower && fromBottom > .23))
        return 0;
    const double width = std::max(.08, e.widthM[1] * 1.34);
    const double a = (r.s - .34 * fromLip) / width;
    const int cell = visual::latticeIndex(a);
    double deepest = 0;
    for (int k = cell - 1; k <= cell + 1; k++) {
        if (U(c.seed, k, 1, 807) > .42 * e.density)
            continue;
        const double slope = .42 + 1.23 * U(c.seed, k, 1, 808);
        const double x =
            (a - k - .18 - .62 * U(c.seed, k, 1, 809)) * width + (1.5 * U(c.seed, k, 1, 813) - .78) * fromLip;
        const double w = .81 * lerp(e.widthM[0], e.widthM[1], U(c.seed, k, 1, 810));
        const double start = .073 * (U(c.seed, k, 1, 811) - .34);
        const double z = std::min({(x + w) * .65, (w - x) * slope, (fromLip - start + x * .24) * 1.08,
                                   (fromBottom - .24 * x) * slope,
                                   e.maxInsetM * (.63 + .28 * U(c.seed, k, 1, 812)) + .18 * x});
        deepest = std::max(deepest, z);
    }
    return deepest * (1 - e.intact) * (lower ? .21 : .89 * smoothstep(-.032, .027, fromLip));
}

// Replace shallow undulations with the longest chords inside the source profile.
// Preserve end cuts, deep recesses and the walking surface. Only material below a
// chord may be removed, and every omitted vertex must respect the erosion limit.
Ring bearingChords(const Ring& outline, double inset) {
    Ring ring;
    const size_t count = outline.size() / 2;
    for (size_t i = 0; i < count;) {
        ring.push_back(outline[2 * i]);
        ring.push_back(outline[2 * i + 1]);
        size_t end = i + 1;
        const double x = outline[2 * i], y = outline[2 * i + 1];
        for (size_t j = i + 1; j < count && j - i <= 64; j++) {
            const double dx = outline[2 * j] - x;
            if (outline[2 * j] >= outline[2 * j - 2] || dx < -2.35 * units)
                break;
            const double slope = (outline[2 * j + 1] - y) / dx;
            if (std::abs(slope) > .52)
                break;
            bool valid = true;
            for (size_t k = i + 1; k < j; k++) {
                const double retreat = outline[2 * k + 1] - y - slope * (outline[2 * k] - x);
                if (retreat < 0 || retreat > inset * units) {
                    valid = false;
                    break;
                }
            }
            if (valid)
                end = j;
        }
        i = end;
    }
    return ring;
}
} // namespace

bool exposedRib(const Data& d, const FaceInfo& face, double x, double y) {
    return face.kind == scene::KIND.RECESS && face.slot == 0 && face.code > 0 &&
           (!d.caves.w || !d.caves.at(x, y).open);
}

bool cutPlate(const Data& d, size_t index, const scene::Prism& src, scene::Prism& result) {
    if (!d.plan || !d.finish.edge.enabled || d.finish.edge.maxInsetM == 0 || d.finish.edge.intact == 1 ||
        !d.finish.paintsPlate() || index >= d.plan->plates.size() || src.front.size() != 1 ||
        src.back.size() != 1 || src.walls.size() != 1 || !src.floors.empty())
        return false;
    const auto& c = d.plan->plates[index];
    if (c.rim.empty() || src.walls.front().ring != src.front.front())
        return false;
    Ring ring;
    const auto& e = d.finish.edge;
    const double strength = d.finish.strength * d.finish.plateStrength.value_or(1);
    const auto old = bearingChords(src.front.front(), e.maxInsetM * (1 - e.intact) * strength * .75);
    for (size_t i = 0; i < old.size(); i += 2) {
        const size_t j = (i + 2) % old.size();
        const double x = old[i] / units, y = old[i + 1] / units, dx = old[j] / units - x,
                     dy = old[j + 1] / units - y;
        const bool bottom = dx < -.001 && std::abs(dy) < 2.4 * std::abs(dx);
        const int n = bottom ? std::max(1, int(std::ceil(-dx / .048))) : 1;
        for (int k = 0; k < n; ++k) {
            const double t = double(k) / n, xx = x + dx * t, yy = y + dy * t;
            const auto r = c.at(xx);
            double notch = 0;
            if (bottom && yy > r.top && std::abs(yy - r.bottom) <= e.maxInsetM + .016) {
                const double margin = std::min(xx - c.left, c.left + c.step * (c.rim.size() - 1) - xx);
                const double gate = smoothstep(.05, .24, margin) * smoothstep(.1, .31, yy - r.top);
                notch = gate * strength * (std::min(.1 * (yy - r.top), .62 * r.fracture) - r.overlap);
            }
            ring.push_back(xx * units);
            ring.push_back((yy - notch) * units);
        }
    }
    result = src;
    result.front[0] = ring;
    result.walls[0].ring = ring;
    if (src.shear) {
        for (size_t i = 0; i < ring.size(); i += 2)
            ring[i] += scene::shearAt(*src.shear, ring[i]);
    }
    result.back[0] = std::move(ring);
    return true;
}

void sculpt(const Data& d, const Target& target, double scale, double ox, double oy,
            const ContactTile& contacts) {
    const auto& f = d.finish;
    if (!d.plan)
        return;
    const auto& plan = *d.plan;
    const bool cliffs = f.paintsRock() && f.strata.enabled;
    const bool caps =
        f.paintsPlate() && (f.edge.enabled || f.layers.enabled || f.cracks.enabled || f.fragments.enabled);
    if (!cliffs && !caps)
        return;
    const double dip = plan.dip, rise = d.proj.py;
    const auto& b = f.strata;
    const double period = b.thicknessM[0] + b.thicknessM[1];
    const double limit = (f.erosion.enabled ? std::min(f.erosion.limitM, f.erosion.intensityM) : .038) *
                         f.strength * f.rockStrength.value_or(1);
    for (int col = 0; col < target.w; col++) {
        const double wx = ox + (col + .5) / scale, x = plan.frame.xM(wx);
        constexpr double pitch = 1. / 22.;
        const double left = std::floor(x / pitch) * pitch;
        const double t = (x - left) / pitch;
        Strip strata{}, wedge{};
        int owner = -1, bedId = 0;
        bool ready = false;
        for (int row = 0; row < target.h; row++) {
            Pixel& pixel = target.px[size_t(row) * size_t(target.w) + size_t(col)];
            if (!pixel.face)
                continue;
            const auto& face = d.faces[pixel.face];
            const double wy = oy + (row + .5) / scale;
            const bool isPlate = face.kind == scene::KIND.CAP || face.kind == scene::KIND.CAP_LOW;
            if (caps && isPlate && (face.slot == 0 || (face.wall && rise > .06)) &&
                owner != int(face.owner)) {
                const auto& c = plan.plates[face.owner];
                if (c.rim.empty())
                    continue;
                const auto column = [&](double s) {
                    const double u = s - plan.frame.originXM;
                    const bool lower = face.kind == scene::KIND.CAP_LOW;
                    return plate(c, f, u, rise, lower, lower ? 1. : freeShoulder(contacts, face, c, u));
                };
                wedge = {column(left), column(left + pitch), t};
                owner = int(face.owner);
            }
            if (face.wall && caps && isPlate && rise > .06) {
                const auto& c = plan.plates[face.owner];
                const double z = (pixel.z - face.frontZ) / units;
                double u = (wx - d.proj.px * z * units) / units;
                if (c.shear) {
                    const double px = u;
                    for (int step = 0; step < 3; step++)
                        u = px - scene::shearAt(*c.shear, u * units) * z / (units * c.depth);
                }
                const auto r = c.at(u);
                if (std::abs(wy / units + rise * z - r.top) > .012 ||
                    (target.ay && target.ay[size_t(row) * size_t(target.w) + size_t(col)] > -.35f))
                    continue;
                const double safe = smoothstep(.01, .12, std::min(r.s, c.rim.back().s - r.s)) *
                                    smoothstep(0, .08, c.depth - z);
                const auto uv = unfold(r, c.depth, -rise * z, rise);
                const double h = plateCut(c, f, r.s, uv.v, 1 / (scale * units), uv.rise);
                // Intersect the top with the same strip as the front. Refer depth to
                // its interpolated crease even near a sheared or tapering end.
                const double crest = lerp(wedge.a.front().depth, wedge.b.front().depth, t);
                const double bevel =
                    z < crest ? std::max(0., wedge.depth(wedge.row(0) + rise * (crest - z)) - z) : 0.;
                if ((h == 0 && bevel == 0) || (contacts.faces() && contacts.at(face, wx, wy, pixel.z).any()))
                    continue;
                const double dz = core::clamp(
                    bevel + safe * h / rise * f.strength * f.plateStrength.value_or(1), -z, c.depth - z);
                pixel.z += static_cast<float>(units * core::clamp(dz, -.19 * c.depth, .19 * c.depth));
                continue;
            }
            if (face.slot != 0 || face.thicknessM <= .025)
                continue;
            double offset = 0;
            if (caps && isPlate) {
                const auto& c = plan.plates[face.owner];
                const auto rim = c.at(wx / units);
                const double v = wy / units - rim.top;
                const double safe = smoothstep(.01, .12, std::min(rim.s, c.rim.back().s - rim.s)) *
                                    smoothstep(.055, .185, rim.bottom - rim.top);
                const auto uv = unfold(rim, c.depth, v, rise);
                const double chipped = plateCut(c, f, rim.s, uv.v, 1 / (scale * units), uv.rise) / uv.rise;
                const double chippedEdge = cleave(c, f, rim, v, face.kind == scene::KIND.CAP_LOW);
                offset = wedge.depth(std::min(wy / units, wedge.row(8))) +
                         safe * (chipped + chippedEdge) * f.strength * f.plateStrength.value_or(1);
            } else if (cliffs && (face.kind == scene::KIND.BODY || exposedRib(d, face, wx, wy))) {
                const double y = plan.frame.yM(wy);
                if (!ready || y < strata.row(0) || y > strata.row(8)) {
                    const double q = -y - dip * x - lerp(bedWarp(f, left), bedWarp(f, left + pitch), t);
                    const int pair = visual::latticeIndex(q / period);
                    const double mid = lerp(b.thicknessM[0], b.thicknessM[1], U(f.seed, pair, 0, 222));
                    const int key = 2 * pair + int(q - pair * period >= mid);
                    for (int delta : {0, -1, 1}) {
                        const int k = key + delta, i = static_cast<int>(std::floor(k * .5));
                        const auto column = [&](double s) {
                            return bed(f, s, i, k - 2 * i, dip, rise, limit);
                        };
                        strata = {column(left), column(left + pitch), t};
                        bedId = k;
                        if (y >= strata.row(0) && y <= strata.row(8))
                            break;
                    }
                    ready = true;
                }
                offset =
                    std::min(limit, strata.depth(y) + limit * jointDepth(f, x, y, dip, 1 / (scale * units)));
                if (face.kind == scene::KIND.RECESS) {
                    const bool upper = y - strata.row(0) < strata.row(8) - y;
                    const double above = strata.row(upper ? 0 : 8) - y;
                    const auto cut = cutInBed(f, bedId + int(upper), x, above);
                    offset += limit * bedJoint(f, x, y, dip, 1 / (scale * units)).depth;
                    offset += cut.depth * f.strength * f.rockStrength.value_or(1) *
                              (1 - smoothstep(.34, .485, std::abs(above) / (strata.row(8) - strata.row(0))));
                }
            }
            if (offset <= 0)
                continue;
            if (contacts.faces() && contacts.at(face, wx, wy, face.frontZ).any())
                continue;
            pixel.z += static_cast<float>(std::min(.19 * face.thicknessM, offset) * units);
        }
    }
}
} // namespace prkos::terrain::paint
