// The pigment of the OchreV1 look (ochre.hpp): masks from the noise of the level's world and the layers of
// the rock, mapped through the palette in linear light. Numbers follow DETERMINISM.md of procgen/terrain.
#include "prkos/procgen/terrainPaint/ochre.hpp"

#include "plateDetail.hpp"
#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint::ochre {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using Channels = visual::VisualChannels;

/// Scale at which a primary joint becomes visible, metres.
constexpr double grooveReach = 0.12;

// Noise in the rock's bedding frame, independent of the pigment and the layout.
enum BedChannel : std::uint32_t {
    dip = 51,
    thickness,
    divisions,
    ripple,
    chips,
    grain,
    bank,
    ledge,
    tint,
    streak
};

// A fallen stone takes a short, tilted section of bedding with it. All its faces share the
// same section, independent of which walk curve happens to pass above them.
visual::BedSample stoneBed(std::uint32_t seed, double x, double y) {
    visual::BedSample bed;
    bed.seed = seed;
    const double slope = 0.38 * (visual::U(seed, 0, 0, dip) - 0.5);
    bed.s = x;
    bed.t = y - slope * x;
    bed.slopeDeg = jsm::atan(slope) * 180 / jsm::PI;
    bed.layerThickness = 0.50 + 0.45 * visual::U(seed, 0, 0, thickness);
    const double index = std::floor(bed.t / bed.layerThickness);
    bed.layerTop = index * bed.layerThickness;
    bed.layer = visual::latticeIndex(index);
    return bed;
}

double coverage(double distance, double radius, double feather) {
    return std::min(clamp((radius + feather - distance) / (2 * feather), 0, 1), radius / feather);
}

// A seam seen in section. Positive distance runs down the face, so the upper bank is
// undercut and the lower bank catches the light. Integrate thin marks over a pixel.
void seam(Masks& m, double distance, double width, double bevel, double strength, double feather) {
    const double core = coverage(std::abs(distance), width, feather);
    const double under = coverage(std::abs(distance + width + bevel), bevel, feather);
    const double lip = coverage(std::abs(distance - width - 0.50 * bevel), 0.50 * bevel, feather);
    m.groove = std::max(m.groove, strength * (core + 0.35 * under));
    m.bedValue *= 1 + strength * (0.32 * lip - 0.86 * core - 0.18 * under);
    m.bedY += strength * (0.67 * under - 0.99 * lip);
}

// Use the shared primary boundary on both sides. Secondary seams stay at fractions of
// that bed's thickness, so a change of thickness never inserts a whole new row halfway along.
void sediment(Masks& m, const visual::BedSample& bed, const Detail& detail, RockFace face) {
    using visual::N;
    const auto seed = bed.seed;
    const double s = bed.s, t = bed.t, h = bed.layerThickness;
    const double z = t - bed.layerTop;
    const bool stone = face.stone != 0;
    const double scale = stone ? 0.63 : 1;
    const double strength = face.contrast * detail.groove * (1 - 0.65 * m.cut);
    const double slope = bed.slopeDeg * (jsm::PI / 180);
    const double feather = std::max(0.001, 0.55 * detail.pixelM * std::sqrt(1 + slope * slope));
    const double grit = N(seed, s / 0.16, t / 0.13, chips) - 0.5;
    const double chip = N(seed, s / 0.72, t / 0.49, bank);
    const double bend = scale * (0.17 * (N(seed, s / 2.4, t / 1.4, ripple) - 0.5) +
                                 0.056 * (smoothstep(0.31, 0.67, chip) - 0.5) + 0.023 * grit);
    const double d = ((stone || bed.layer > 0) && z < 0.5 * h ? z : z - h) + bend;
    m.jointM = d;
    if (strength == 0) {
        return;
    }
    if (std::abs(d) < 0.36) {
        const double worn = 0.64 * N(seed, s / 1.6, t / 0.67, ledge) + 0.36 * chip + 0.31 * grit;
        const double open = smoothstep(0.16, 0.80, worn);
        const double width = scale * (0.012 + 0.027 * open + 0.017 * grit);
        const double bevel = scale * (0.010 + (0.020 + 0.064 * (1 - m.H)) * open);
        seam(m, d, width, bevel, strength * (0.63 + 0.37 * open), feather);
        // A thin wedge sometimes splits off the upper edge and pinches out again.
        const double split = scale * (0.036 + 0.15 * chip);
        seam(m, d + split, 0.011 * scale, 0.020 * scale,
             strength * 0.65 * smoothstep(0.32, 0.72, chip + 0.16 * grit), feather);
    }

    const int n = stone ? 2 : 3 + static_cast<int>(4 * visual::U(seed, bed.layer, 0, divisions));
    const double step = h / n;
    const double warp = (N(seed, s / 4.2, t / 1.8, Channels::secondaryWander) - 0.5) * 0.65 * step;
    const double phase = (z + bend + warp * smoothstep(0, step, std::abs(d))) / step;
    const double k = clamp(jsm::round(phase), 1, n - 1);
    const double local = (phase - k) * step;
    const double layer = 8.0 * bed.layer + k;
    if (std::abs(local) < 0.20) {
        const double length = N(seed, s / 3.4, layer, Channels::crack);
        const double open = smoothstep(0.26, 0.79, length + 0.32 * grit);
        const double width = scale * (0.004 + 0.015 * open);
        seam(m, local, width, scale * (0.008 + 0.024 * open), strength * 0.79 * open, feather);
    }

    // Thin mineral lenses follow the same warped coordinates as the nearest joint. The
    // old coat and oxide break against this grain instead of bleeding across the beds.
    const double along = s / scale;
    const double across = phase * step / scale;
    const double colour = N(seed, s / 5.2, 8.0 * bed.layer + std::floor(phase), tint) - 0.5;
    const double line = N(seed, along / 0.83, across / 0.063, grain) - 0.5;
    const double trace = detail.floor > 0 ? N(seed, along / 0.22, across / 0.027, streak) - 0.5 : 0;
    const double fleck = trace * detail.floor;
    const double ink = (smoothstep(0.22, 0.29, line) - smoothstep(0.22, 0.29, -line)) * detail.mineral;
    const double band = 0.75 * colour + 0.40 * line + 0.28 * ink + 0.68 * fleck;
    m.bedValue *= 1 + strength * (0.33 * band + 0.12 * grit);
    m.bedX = -m.bedY * slope;
    m.paint = lerp(m.paint, smoothstep(0, 1, m.paint + 0.40 * band), strength);
    m.oxide = lerp(m.oxide, smoothstep(0, 1, m.oxide - 0.38 * band), strength);
}

/// The linear values at which the sRGB byte b + 1 begins (b = 0..254): a byte is found by bisection, which
/// rounds exactly as `round(toSrgb(v) * 255)` does without a power function per pixel.
const std::array<double, 255>& byteThresholds() {
    static const std::array<double, 255> thresholds = [] {
        std::array<double, 255> t{};
        for (std::size_t b = 0; b < t.size(); b++) {
            t[b] = toLinear((static_cast<double>(b) + 0.5) / 255);
        }
        return t;
    }();
    return thresholds;
}
} // namespace

double toLinear(double srgb) {
    const double c = clamp(srgb, 0, 1);
    return c <= 0.04045 ? c / 12.92 : jsm::pow((c + 0.055) / 1.055, 2.4);
}

double toSrgb(double linear) {
    const double c = clamp(linear, 0, 1);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * jsm::pow(c, 1 / 2.4) - 0.055;
}

std::uint8_t toByte(double linear) {
    const std::array<double, 255>& t = byteThresholds();
    return static_cast<std::uint8_t>(std::upper_bound(t.begin(), t.end(), linear) - t.begin());
}

Colour linear(Rgb8 colour) {
    return {toLinear(colour.r / 255.0), toLinear(colour.g / 255.0), toLinear(colour.b / 255.0)};
}

LinearPalette resolvePalette(std::uint32_t paletteId,
                             const std::array<std::optional<Rgb8>, paletteRoleCount>& colours) {
    const Palette& preset = PALETTES[paletteId % PALETTES.size()];
    LinearPalette out;
    for (std::size_t r = 0; r < paletteRoleCount; r++) {
        out.roles[r] = linear(colours[r] ? *colours[r] : preset.roles[r]);
    }
    const auto set = [&](PaletteRole role) { return colours[static_cast<std::size_t>(role)].has_value(); };
    if (paletteId % PALETTES.size() == 0 && !set(PaletteRole::Body) && !set(PaletteRole::Exposed) &&
        !set(PaletteRole::Shadow) && !set(PaletteRole::Oxide)) {
        out.peel = {linear({194, 140, 87}), linear({149, 99, 63}), linear({213, 161, 107}),
                    linear({170, 131, 94})};
        return out;
    }
    const Colour& body = out[PaletteRole::Body];
    for (std::size_t c = 0; c < 3; c++) {
        out.peel.substrate[c] = lerp(body[c], out[PaletteRole::Exposed][c], 0.35);
        out.peel.deep[c] = lerp(body[c], out[PaletteRole::Shadow][c], 0.30);
        out.peel.fracture[c] = lerp(body[c], out[PaletteRole::Exposed][c], 0.65);
        out.peel.mineral[c] = lerp(body[c], out[PaletteRole::Oxide][c], 0.20);
    }
    return out;
}

Settling settling(Ground ground, const LinearPalette& palette) {
    const Colour &body = palette[PaletteRole::Body], &exposed = palette[PaletteRole::Exposed],
                 &oxide = palette[PaletteRole::Oxide];
    Settling out;
    for (std::size_t c = 0; c < 3; c++) {
        out.minerals[c] = lerp(exposed[c], oxide[c], 0.28);
        out.sediment[c] = lerp(body[c], exposed[c], 0.38);
    }
    out.mineralShare = ground == Ground::Shell ? 0.12 : 0.24;
    out.sedimentShare = ground == Ground::Shell ? 0.32 : 0.54;
    return out;
}

Colour settled(const Colour& albedo, double minerals, double sediment, Ground ground,
               const LinearPalette& palette) {
    const Settling on = settling(ground, palette);
    double m = minerals * on.mineralShare, s = sediment * on.sedimentShare;
    if (ground == Ground::WalkPlate) {
        m = std::min(m, 0.06);
        s = std::min(s, 0.08);
    }
    if (m <= 0 && s <= 0) {
        return albedo;
    }
    Colour out{};
    for (std::size_t c = 0; c < 3; c++) {
        out[c] = lerp(lerp(albedo[c], on.minerals[c], m), on.sediment[c], s);
    }
    return out;
}

Colour looseAlbedo(contact::Loose kind, double shade, const Colour& rock, const LinearPalette& palette) {
    const Colour &body = palette[PaletteRole::Body], &exposed = palette[PaletteRole::Exposed];
    const bool dust = kind == contact::Loose::Sediment;
    Colour out{};
    for (std::size_t c = 0; c < 3; c++) {
        const double there = dust ? lerp(rock[c], lerp(body[c], exposed[c], 0.38), 0.18) : rock[c];
        out[c] = clamp(there * (1 + (dust ? 0.06 : 0.14) * shade), 0, 1);
    }
    return out;
}

Masks Masks::wornBy(double excavation, double erosion, double fresh) const {
    Masks m = *this;
    m.wear = clamp(0.65 * excavation + 0.50 * erosion, 0, 1);
    m.paint *= (1 - 0.72 * m.wear) * (1 - fresh);
    m.oxide *= (1 - 0.35 * m.wear) * (1 - fresh);
    m.cut *= 1 - fresh;
    return m;
}

Detail detailAt(double pxPerMetre) {
    const auto weight = [pxPerMetre](double metres) { return smoothstep(0.8, 2.5, metres * pxPerMetre); };
    return {weight(0.16), weight(grooveReach),          weight(0.7), weight(EROSION.cellM), weight(0.09),
            weight(0.04), 1 / std::max(pxPerMetre, 1.0)};
}

double erosionAt(const AirSample& air) {
    const ErosionTable& E = EROSION;
    // beside -> oblique by how far the direction of the air turns from the row (t = |sin|, 0.71 at 45
    // degrees); past the oblique towards the underside's own intensity where the air is below
    const double t = std::abs(air.toAir[1]);
    double k = lerp(E.side, E.oblique, smoothstep(0, 0.7071, t));
    if (air.toAir[1] > 0) {
        k = lerp(k, air.under, smoothstep(0.7071, 1, t));
    }
    const double reach = 1 - smoothstep(E.reachM[0], E.reachM[1], air.distanceM);
    const double thickness = smoothstep(E.thicknessM[0], E.thicknessM[1], air.thicknessM);
    return k * reach * thickness * alongWalk(air.walkM);
}

double undersideAt(bool enclosed, double farSideM) {
    return enclosed ? EROSION.ceiling
                    : lerp(EROSION.arch, EROSION.overhang,
                           smoothstep(EROSION.archM[0], EROSION.archM[1], farSideM));
}

double alongWalk(double walkM) {
    return lerp(EROSION.walk, 1, smoothstep(0, EROSION.walkM, walkM));
}

Look::Look(const VisualInfo& info, std::uint32_t seed, const visual::Bedding& bedding,
           const std::array<std::optional<Rgb8>, paletteRoleCount>& colours)
    : params_(info.params), seed_(seed), frame_{info.originM[0], info.originM[1]}, bedding_(&bedding),
      palette_(resolvePalette(info.params.paletteId, colours)) {}

Masks Look::masks(double x, double y, double edgeM, Part part, const Detail& detail, const peel::Relief& peel,
                  double erosion, RockFace face) const {
    using visual::N;
    Masks m;
    const double xm = frame_.xM(x), ym = frame_.yM(y);
    const double grainY = part == Part::WalkPlate ? ym : ym - face.depthM * 0.55;
    m.fine = (2 * N(seed_, xm / 0.16, grainY / 0.16, Channels::fine) - 1) * detail.fine;
    m.grain = 1;
    if (part == Part::WalkPlate) {
        m.grain = 1 + 0.12 * (N(seed_, xm / 0.7, ym / 0.7, Channels::plateGrain) - 0.5) * detail.plate;
        return m;
    }
    // Dip the strata into the rock so an exposed ledge shows a section across its depth.
    const double dipM = face.dipM();
    const visual::BedSample bed = bedding_->at(x, y - dipM * visual::unitsPerMetre);
    const bool layered = bed.surface >= 0;
    m.H = visual::hardAt(seed_, layered ? bed.bedHardness : 0.5, xm, ym);
    m.E = 1 - smoothstep(0.05, 0.65, edgeM);
    m.wet = clamp(0.65 * N(seed_, xm / 9, ym / 9, Channels::wet) + 0.35 * (1 - m.E), 0, 1);
    // q = (s, t) along and across the layers, in the noise of their surface; without layers the level's
    // own coordinates
    const std::uint32_t qs = layered ? bed.seed : seed_;
    const double s = layered ? bed.s : xm, t = layered ? bed.t : ym;
    const VisualParamsV2& P = params_;
    m.tone = clamp(0.20 + 0.22 * m.H + P.macro * (N(seed_, xm / 14, ym / 14, Channels::macroTone) - 0.5) +
                       P.layer * (N(qs, s / 5, t / 1.3, Channels::layerTone) - 0.5),
                   0, 1);
    m.paint =
        smoothstep(0.60, 0.76, N(qs, s / 11, t / 3, Channels::oldPaint) + 0.032 * m.fine) * (1 - 0.65 * m.E);
    m.oxide =
        smoothstep(0.54, 0.74, 0.72 * N(qs, s / 8, t / 2.4, Channels::oxide) + 0.28 * m.wet + 0.021 * m.fine);
    if (peel.cut > 0) { // the floor where the outer layer has broken away
        using Peel = visual::PeelChannels;
        m.cut = peel.cut;
        m.deep = 0.60 * smoothstep(0.010, 0.040, peel.depthM) * m.cut;
        m.mineral = 0.32 * lerp(0.5, N(qs, s / 0.27, t / 0.09, Peel::mineral), detail.mineral);
        m.floorGrain = 1 + 0.12 * (N(qs, s / 0.11, t / 0.04, Peel::floorGrain) - 0.5) * detail.floor;
        m.fracture = 0.65 * 4 * m.cut * (1 - m.cut) * (1 - peel.soft) *
                     smoothstep(0.54, 0.78, N(qs, s / 0.19, t / 0.19, Peel::fracture));
    }
    // the visual erosion: soft rock wears more; the slope of the wear by a difference over a fiftieth of its
    // noise's cell (the noise is smooth there)
    const double wear = erosion * (1 - m.H) * detail.erosion;
    if (wear > 0) {
        const double c = EROSION.cellM, step = c / 50;
        const double n0 = N(seed_, xm / c, ym / c, Channels::erosion);
        const double nx = N(seed_, (xm + step) / c, ym / c, Channels::erosion);
        const double ny = N(seed_, xm / c, (ym + step) / c, Channels::erosion);
        const double slope = 2 * wear * EROSION.depthM * EROSION.tilt / step;
        m.worn = wear * (2 * n0 - 1);
        m.wornX = slope * (nx - n0);
        m.wornY = slope * (ny - n0);
    }
    // Fallen stones turn their grain and fine fractures together. Unlayered rock uses level coordinates.
    auto grainBed = bed;
    if (face.stone) {
        grainBed = stoneBed(face.stone, xm, ym - dipM);
    } else if (!layered) {
        grainBed.seed = seed_;
        grainBed.s = xm;
        grainBed.t = ym - dipM;
    }
    if (layered || face.stone) {
        sediment(m, grainBed, detail, face);
    }
    if (face.microcracks > 0) {
        const double strength = face.microcracks * face.contrast * (1 - m.cut) * (1 - m.groove);
        const auto cut = paint::sediment::wallCracks(grainBed, detail.pixelM, strength, m.jointM, m.H);
        m.bedX -= cut.du;
        m.bedY -= cut.dv;
        m.bedValue *= cut.value * (1 - 0.28 * cut.mineral);
    }
    return m;
}

Colour Look::albedo(const Masks& m, Part part, double cavityDepth) const {
    const LinearPalette& L = palette_;
    Colour a{};
    for (std::size_t c = 0; c < 3; c++) {
        if (part == Part::WalkPlate) {
            a[c] = L[PaletteRole::WalkPlate][c] * m.grain;
        } else {
            double v = lerp(L[PaletteRole::Body][c], L[PaletteRole::Light][c], m.tone);
            v = lerp(v, L[PaletteRole::OldPaint][c], 0.74 * m.paint);
            v = lerp(v, L[PaletteRole::Oxide][c], 0.68 * m.oxide);
            if (m.cut > 0) {
                double floor =
                    lerp(lerp(L.peel.substrate[c], L.peel.deep[c], m.deep), L.peel.mineral[c], m.mineral);
                floor = lerp(floor * m.floorGrain, L.peel.fracture[c], m.fracture);
                v = lerp(v, floor, m.cut);
            }
            v = lerp(v, L.peel.substrate[c], 0.22 * m.wear * (1 - m.cut));
            a[c] = v * m.bedValue * (1 - EROSION.shade * m.worn);
        }
        a[c] *= 1 + 0.09 * params_.micro * m.fine;
        if (part == Part::CavityFloor) {
            a[c] = lerp(a[c], L[PaletteRole::Shadow][c], 0.25 + 0.60 * clamp(cavityDepth / 48, 0, 1));
        }
        a[c] = clamp(a[c], 0, 1);
    }
    return a;
}

visual::Compactness Look::compactness(double x, double y) const {
    const visual::BedSample bed = bedding_->at(x, y);
    return visual::compactnessAt(params_, seed_, frame_.xM(x), frame_.yM(y),
                                 bed.surface >= 0 ? bed.bedHardness : 0.5);
}
} // namespace prkos::terrain::paint::ochre
