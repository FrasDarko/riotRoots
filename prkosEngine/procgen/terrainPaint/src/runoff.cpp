// A drainage pass over the connected front, never over the gallery or its rear wall. Only two
// rows of flux are live. Segments are binned for the tile workers once, in local metres.
#include "surfaceFinish.hpp"

#include "raster.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::paint {
namespace {
using core::clamp;
using core::smoothstep;
using visual::N;
constexpr double units = visual::unitsPerMetre;
constexpr size_t maxSegments = 140000;
constexpr size_t maxCells = 24 * 1024 * 1024;
constexpr double binSize = .5;

void index(Drainage& field) {
    field.bins.resize(size_t(field.width) * field.height);
    for (size_t i = 0; i < field.segments.size(); i++) {
        const auto& l = field.segments[i];
        const int x0 = std::max(0, int((std::min(l.x, l.x + l.dx) - .16) / binSize));
        const int x1 = std::min(field.width - 1, int((std::max(l.x, l.x + l.dx) + .16) / binSize));
        const int y0 = std::max(0, int((l.y - .16) / binSize));
        const int y1 = std::min(field.height - 1, int((l.y + l.dy + .16) / binSize));
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                field.bins[size_t(y) * field.width + x].push_back(unsigned(i));
            }
        }
    }
}
size_t bytesOf(const Drainage& field) {
    size_t bytes = sizeof(Drainage) + field.segments.capacity() * sizeof(Drainage::Channel) +
                   field.bins.capacity() * sizeof(std::vector<unsigned>);
    for (const auto& bin : field.bins) {
        bytes += bin.capacity() * sizeof(unsigned);
    }
    return bytes;
}
} // namespace

void planRunoff(PreparedScene::Data& d, const scene::Scene& scene, const PreparedScene::Data* previous,
                std::stop_token stop) {
    auto& stats = d.finishStats;
    if (previous && stats.reused && previous->drainage) {
        if (previous->peelsKey == d.peelsKey) {
            d.drainage = previous->drainage;
            return;
        }
        // A change of the original peel field reuses the plate charts but replaces the channels.
        stats.bytes -= bytesOf(*previous->drainage);
        stats.channels = 0;
    }
    const auto& f = d.finish;
    const auto& a = f.runoff;
    const auto& plan = *d.plan;
    const double width = scene.world.width / units, height = scene.world.height / units;
    if (!(width > 0 && height > 0 && width <= 4096 && height <= 512)) {
        stats.limited = true;
        return;
    }
    const double step = a.stepM;
    const int w = int(std::ceil(width / step)), h = int(std::ceil(height / step));
    if (size_t(w) * h > maxCells) {
        stats.limited = true;
        return;
    }
    auto field = std::make_shared<Drainage>();
    field->width = int(std::ceil(width / binSize));
    field->height = int(std::ceil(height / binSize));
    // 0 is an opening, 1 solid, 2 a cap over the body, 3 a scar. The scratch map is released
    // before the scene is published. A clipped tile can never introduce another source.
    std::vector<std::uint8_t> mask(size_t(w) * h);
    raster::PolygonScanner scanner;
    const auto paint = [&](const Rings& rings, unsigned char value) {
        scanner.begin();
        for (const auto& r : rings) {
            scanner.addRing(r.data(), r.size(), 0, 0, 1 / (step * units));
        }
        scanner.scan(.5, 1, h, false, [&](int row, double xa, double xb) {
            const auto start = raster::centreStart(xa, w), end = raster::centreStart(xb, w);
            auto it = mask.data() + size_t(row) * w;
            if (value == 3) {
                for (int i = start; i < end; i++) {
                    if (it[i] == 1) {
                        it[i] = 3;
                    }
                }
            } else {
                std::fill(it + start, it + end, value);
            }
        });
    };
    for (const auto& p : scene.prisms) {
        if (stop.stop_requested()) {
            return;
        }
        if (p.kind == scene::KIND.BODY) {
            paint(p.front, 1);
        }
        if (p.kind == scene::KIND.CAP || p.kind == scene::KIND.CAP_LOW) {
            paint(p.front, 2);
        }
    }
    if (d.peels) {
        for (const auto& p : d.peels->patches) {
            if (p.site == FaceInfo::bodyPeels) {
                paint(p.rings, 3);
            }
        }
    }
    std::vector<double> flow(w), next(w);
    const auto rock = [&](int i, int j) {
        return i >= 0 && i < w && j >= 0 && j < h && (mask[size_t(j) * w + i] & 1);
    };
    const double straight = jsm::exp(-step / a.decayLengthM),
                 diagonal = jsm::exp(-std::sqrt(2.) * step / a.decayLengthM);
    for (int j = 0; j < h; j++) {
        if (stop.stop_requested()) {
            return;
        }
        const double y = (j + .5) * step, ym = plan.frame.originYM + y;
        for (int i = 0; i < w; i++) {
            if (!rock(i, j)) {
                continue;
            }
            const double x = (i + .5) * step, xm = plan.frame.originXM + x;
            if (!rock(i, j - 1)) {
                const int cell = visual::latticeIndex(xm / a.sourceSpacingM);
                const double source = (cell + .18 + .64 * visual::U(f.seed, cell, 0, 410)) * a.sourceSpacingM;
                if (std::abs(xm - source) <= step * .5) {
                    double amount = .72;
                    if (f.edge.enabled) {
                        for (const auto& plate : plan.plates) {
                            if (plate.rim.empty() || x < plate.left ||
                                x > plate.left + plate.step * (plate.rim.size() - 1)) {
                                continue;
                            }
                            const auto r = plate.at(x);
                            if (std::abs(r.bottom - y) < .45) {
                                amount += r.inset * 15;
                            }
                        }
                    }
                    flow[i] += amount;
                }
            }
            if (flow[i] < .045) {
                continue;
            }
            // On a front face gravity projects straight down. Test three lower neighbours,
            // forbidding diagonal shortcuts around a missing node. Ties keep the first column.
            int dest = -1;
            double best = -1e9;
            for (int k = i - 1; k <= i + 1; k++) {
                if (!rock(k, j + 1) || (k != i && (!rock(k, j) || !rock(i, j + 1)))) {
                    continue;
                }
                const double u = xm + (k - i) * step;
                const auto g = geologyAt(f, plan.dip, u, ym + step);
                const double scar = mask[size_t(j + 1) * w + k] == 3 ? 1. : 0.;
                const double affinity = scar + g.seam + N(f.seed, u / .22, ym / .31, 440);
                const double score = (k == i ? 1. : .88) + .25 * affinity - a.hardness * g.hard;
                if (score > best) {
                    best = score;
                    dest = k;
                }
            }
            if (dest < 0) {
                continue;
            }
            const double amount = flow[i];
            next[dest] += amount * (i == dest ? straight : diagonal);
            const double size = clamp(a.widthM * std::sqrt(amount), .012, .12);
            const double weight =
                std::min(1., amount) * smoothstep(.07, .55, N(f.seed, xm / .29, ym / .54, 441));
            field->segments.push_back({float(x), float(y), float((dest - i) * step), float(step), float(size),
                                       float(weight), float(amount), !rock(dest, j + 2)});
            if (field->segments.size() >= maxSegments) {
                stats.limited = true;
                return;
            }
        }
        next.swap(flow);
        std::fill(next.begin(), next.end(), 0);
    }
    index(*field);
    stats.channels = field->segments.size();
    stats.bytes += bytesOf(*field);
    d.drainage = std::move(field);
}

void runoffAt(FinishSample& out, const Drainage& field, const Finish& f, double x, double y, double pixel) {
    const int i = int(std::floor(x / binSize)), j = int(std::floor(y / binSize));
    if (i < 0 || i >= field.width || j < 0 || j >= field.height) {
        return;
    }
    double side = 0, settling = 0;
    for (const auto id : field.bins[size_t(j) * field.width + i]) {
        const auto& l = field.segments[id];
        const double dx = x - l.x, dy = y - l.y;
        if (std::abs(dx) > .22 || std::abs(dy) > .22) {
            continue;
        }
        const double t = clamp((l.dx * dx + l.dy * dy) / (l.dx * l.dx + l.dy * l.dy), 0, 1);
        const double u = dx - t * l.dx, v = dy - t * l.dy;
        const double dist = std::sqrt(u * u + v * v);
        const double w = l.width * .5;
        const double fade = std::min(1., l.width / pixel);
        const double coverage = l.flow * (1 - smoothstep(w - pixel, w + pixel, dist)) * fade;
        if (coverage > out.flow) {
            out.flow = coverage;
            side = clamp(u / w, -1, 1);
        }
        if (l.end) {
            settling = std::max(settling, coverage * t);
        }
    }
    out.flow *= 1 - .56 * out.hardness;
    out.tone += out.flow * f.runoff.tone;
    out.dx -= side * out.flow * .58;
    out.occlusion += out.flow * .085;
    if (f.sediment.enabled) {
        out.tone += .21 * f.sediment.strength * settling * (1 - f.sediment.wash * out.flow);
    }
}
} // namespace prkos::terrain::paint
