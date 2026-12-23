// Relief of the exposed rock. Coordinates are level metres along x and signed
// distance above the local bed. A common cell defines both sides of each seam.
#include "surfaceGeometry.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using core::lerp;
using core::smoothstep;
using visual::N;
using visual::U;

struct Site {
    int index;
    double x;
};
Site site(unsigned seed, int bed, double x, double pitch) {
    const double u = x / pitch + U(seed, bed, 0, 771);
    const int cell = visual::latticeIndex(u);
    return {cell, (u - cell - .31 - .38 * U(seed, cell, bed, 774)) * pitch};
}
} // namespace
// Conjugate joint sets. Broken lines in a skew chart cross the bedding
// independently of the step profile. A narrow, asymmetric nick catches light.
Hairline bedJoint(const Finish& f, double x, double y, double dip, double pixel) {
    Hairline out;
    if (pixel >= .07)
        return out;
    const auto set = [&](double u, double v, int index, double period) {
        const int row = visual::latticeIndex(v / period);
        const double centre = (row + .3 + .4 * U(f.seed, row, index, 860)) * period;
        if (std::abs(v - centre) > .27 * period)
            return;
        const double gate = smoothstep(.41, .81, N(f.seed, u / .83, row, 861 + index));
        if (gate <= 0)
            return;
        const double step = u / .236;
        const int i = visual::latticeIndex(step);
        const double crack =
            lerp(U(f.seed, i, row, 865 + index), U(f.seed, i + 1, row, 865 + index), step - i);
        const double d = v - centre -
                         period * (.29 * (N(f.seed, u / 1.26, row, 868 + index) - .5) + .089 * (crack - .5) +
                                   .023 * (N(f.seed, u * 18, row, 873 + index) - .5));
        if (std::abs(d) > .057)
            return;
        const double size = std::max(.011, pixel);
        const double lip = 1 - smoothstep(0, size, std::abs(d + .013));
        const double hollow = 1 - smoothstep(0, size * 1.35, std::abs(d - .006));
        const double alpha = gate * std::min(1., .017 / pixel);
        out.depth += alpha * hollow * .05;
        out.value += alpha * (.52 * lip - .17 * hollow);
    };
    set(x, y + dip * .64 * x, 0, .68);
    set(y, x + .79 * y, 1, 1.08);
    return out;
}
double bedBreak(const Finish& f, double x, int k) {
    // Long beds drift independently. Keep the two scales together below half
    // the thinnest bed, including the displacement at the adjacent boundary.
    const double drift = std::min(.89 * f.strata.amplitudesM[0], .18 * f.strata.thicknessM[0]);
    return drift * (2 * N(f.seed, x / 4.2, k, 4047) - 1) +
           std::min(.095, .22 * f.strata.thicknessM[0]) *
               (.78 * (N(f.seed, x / .52, k, 729) - .5) + .33 * (N(f.seed, x / .18, k, 730) - .5) +
                .18 * (N(f.seed, x / .058, k, 731) - .5));
}

BedCut cutInBed(const Finish& f, int bed, double x, double above) {
    BedCut cut;
    const auto& a = f.spalling;
    if (a.enabled && a.density > 0 && std::abs(above) < a.diameterM[1]) {
        const unsigned seed = visual::mix32(f.seed ^ unsigned(a.seed));
        const auto [i, dx] = site(seed, bed, x, std::max(1.75, 2. * a.diameterM[1]));
        if (U(seed, i, bed, 772) < a.density) {
            const double half = .5 * lerp(a.diameterM[0], a.diameterM[1], U(seed, i, bed, 773));
            // The uncovered face may lie on either side of the bedding plane.
            const double side = U(seed, i, bed, 792);
            const double offset = side < .57 ? .79 : -.84;
            const double v = (above / half - offset) * (1.21 + .34 * U(seed, i, bed, 790));
            const double u = dx / half - v * (.32 + .59 * U(seed, i, bed, 783));
            const double polygon = std::max({std::abs(u) - .81, std::abs(v) - .92, .76 * u + v - 1.11,
                                             -.56 * u - v - 1.12, -u + .45 * v - 1.08, u - .55 * v - 1.18});
            if (polygon < .3) {
                const double bevel = a.bevel * 1.6;
                const double d = polygon + .21 * (N(seed, x * 17, above * 14, 776) - .5);
                const double t = core::clamp(-d / bevel, 0, 1);
                const double floor = .85 + .12 * v - .09 * u;
                cut.depth = std::min(t, floor) * lerp(a.depthM[0], a.depthM[1], U(seed, i, bed, 777));
                cut.fresh = smoothstep(-.045, .12, -d) * (.8 - .29 * v);
                cut.rim = (1 - smoothstep(0, .14, std::abs(d))) * (-v + .36 * u);
            }
        }
    }
    const auto& b = f.inclusions;
    if (b.enabled && b.coverage > 0 && std::abs(above) < 1.75 * b.sizeM) {
        const unsigned seed = visual::mix32(f.seed ^ unsigned(b.seed));
        const auto [i, dx] = site(seed, bed, x, std::max(2.16, 2.1 * b.sizeM * b.aspect));
        if (U(seed, i, bed, 772) < 5.65 * b.coverage) {
            const double radius = .51 * b.sizeM * b.aspect * (.72 + .48 * U(seed, i, bed, 773));
            const double u = dx / radius;
            // A pair of tapering lenses, with an internal mineral rib. Lens ends
            // taper to nothing before the next cell and follow the dip of the bed.
            const double v = (above / b.sizeM + .59 + .07 * u + .13 * (N(seed, x * 7, bed, 791) - .5));
            const double d = std::min(std::abs(v + .04 * u) + .58 * u * u - .28,
                                      std::abs(v - .52 + .062 * u) + .53 * (u - .56) * (u - .56) - .25);
            const double open = 1 - smoothstep(-.115, .005, d);
            cut.lens = open * (.73 + .27 * smoothstep(.02, .11, std::abs(v)));
            cut.depth +=
                std::min(.031, .105 * b.sizeM) * open * (.52 + .45 * smoothstep(0, .22, std::abs(v)));
            cut.rim -= .56 * (1 - smoothstep(0, .12, std::abs(d))) * (v > 0 ? 1. : -1.);
        }
    }
    return cut;
}
} // namespace prkos::terrain::paint
