// The traces of buildings in one tile (painterContact.hpp).
#include "painterContact.hpp"

#include "prkos/procgen/terrain/core.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::terrain::paint {
namespace {
/// The finest feature of the relief of the traces, metres (contact: p / 0.09).
constexpr double fineFeatureM = .09;
} // namespace

ContactTile::ContactTile(const contact::Layer* contactLayer, const PreparedScene::Data& data,
                         PaintContext::Buffers& b, double pixelsPerUnit, double ox, double oy, int w, int h)
    : layer(contactLayer), gone(&b.gone), scale(pixelsPerUnit) {
    if (!layer || layer->blocks.empty()) {
        return;
    }
    const contact::Layer& L = *layer;
    const double ppm = scale * L.unitsPerMetre, pixelM = 1 / ppm;
    fine = core::smoothstep(0.8, 2.5, fineFeatureM * ppm);
    taps = std::clamp(static_cast<int>(std::ceil(pixelM / (2 * contact::texelM))), 1, 6);
    const double left = L.originXM + ox / L.unitsPerMetre, right = left + w * pixelM,
                 top = L.originYM + oy / L.unitsPerMetre, bottom = top + h * pixelM;
    std::vector<std::pair<int, int>> mapped; // prism and slot
    for (const auto& block : L.blocks) {
        const auto reach = L.drawn(*block);
        if (reach[1] < left || reach[0] > right || reach[3] < top || reach[2] > bottom) {
            continue;
        }
        for (const auto& map : block->faces) {
            mapped.emplace_back(map.prism, map.slot);
        }
        for (const auto& ledge : block->ledges) {
            mapped.emplace_back(ledge.owner, FaceInfo::wallSlot);
        }
    }
    for (const auto& block : L.blocks) {
        const auto& d = block->looseDrawn;
        if ((block->loose.empty() && block->gone.empty()) || d[1] < left || d[0] > right || d[3] < top ||
            d[2] > bottom) {
            continue;
        }
        if (!anyLoose) {
            constexpr float far = std::numeric_limits<float>::infinity();
            const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
            b.loose.assign(pixels, LoosePixel{far, 0, 0, 1, 0, 1, {}});
            b.gone.assign(pixels, GonePixel{-1, 0, far});
            anyLoose = true;
        }
        drawLoose(*block, b, ox, oy, w, h);
    }
    if (mapped.empty()) {
        return;
    }
    std::ranges::sort(mapped);
    b.contactFaces.assign(data.faces.size(), 0);
    for (size_t f = 1; f < data.faces.size(); f++) {
        const FaceInfo& face = data.faces[f];
        b.contactFaces[f] = std::ranges::binary_search(mapped, std::pair{face.prism, face.slot});
        anyFace = anyFace || b.contactFaces[f];
    }
}

template <class Take>
void ContactTile::cover(const std::array<double, 3>& x, const std::array<double, 3>& y, int w, int h,
                        Take&& take) {
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (std::abs(area) < 1e-9) {
        return;
    }
    const int px0 = std::max(0, static_cast<int>(std::ceil(std::min({x[0], x[1], x[2]}) - .5))),
              px1 = std::min(w - 1, static_cast<int>(std::floor(std::max({x[0], x[1], x[2]}) - .5))),
              py0 = std::max(0, static_cast<int>(std::ceil(std::min({y[0], y[1], y[2]}) - .5))),
              py1 = std::min(h - 1, static_cast<int>(std::floor(std::max({y[0], y[1], y[2]}) - .5)));
    for (int py = py0; py <= py1; py++) {
        for (int px = px0; px <= px1; px++) {
            const double cx = px + .5, cy = py + .5;
            const double b1 = ((cx - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (cy - y[0])) / area,
                         b2 = ((x[1] - x[0]) * (cy - y[0]) - (cx - x[0]) * (y[1] - y[0])) / area,
                         b0 = 1 - b1 - b2;
            if (b0 >= -1e-9 && b1 >= -1e-9 && b2 >= -1e-9) {
                take(static_cast<size_t>(py) * static_cast<size_t>(w) + static_cast<size_t>(px),
                     std::array{b0, b1, b2});
            }
        }
    }
}

void ContactTile::drawLoose(const contact::Block& block, PaintContext::Buffers& b, double ox, double oy,
                            int w, int h) {
    const contact::Layer& L = *layer;
    const double ppm = scale * L.unitsPerMetre;
    const auto across = [&](double x) { return (x - L.originXM) * ppm - ox * scale; };
    const auto down = [&](double y, double depthM) {
        return (y + L.walkFrontM - L.rise * depthM - L.originYM) * ppm - oy * scale;
    };
    std::array<double, 3> x{}, y{};
    for (const auto& t : block.loose) {
        for (size_t k = 0; k < 3; k++) {
            x[k] = across(t.corners[k].x);
            y[k] = down(t.corners[k].y, t.corners[k].depthM);
        }
        cover(x, y, w, h, [&](size_t pixel, const std::array<double, 3>& weights) {
            const auto mix = [&](auto&& of) {
                return static_cast<float>(weights[0] * of(t.corners[0]) + weights[1] * of(t.corners[1]) +
                                          weights[2] * of(t.corners[2]));
            };
            const float z = static_cast<float>(
                L.frontZ + L.unitsPerMetre * mix([](const contact::LooseVertex& v) { return v.depthM; }));
            LoosePixel& here = b.loose[pixel];
            if (z < here.z) {
                here = {z,
                        mix([](const contact::LooseVertex& v) { return v.normal[0]; }),
                        mix([](const contact::LooseVertex& v) { return v.normal[1]; }),
                        mix([](const contact::LooseVertex& v) { return v.normal[2]; }),
                        t.shade,
                        mix([](const contact::LooseVertex& v) { return v.open; }),
                        t.kind};
            }
        });
    }
    for (const auto& t : block.gone) {
        for (size_t k = 0; k < 3; k++) {
            x[k] = across(t.corners[k][0]);
            y[k] = down(t.corners[k][1], t.depthM);
        }
        cover(x, y, w, h, [&](size_t pixel, const std::array<double, 3>&) {
            GonePixel& here = b.gone[pixel];
            if (t.depthM < here.depthM) {
                here = {t.prism, t.slot, t.depthM};
            }
        });
    }
}

double ContactTile::unseenDepth() const {
    return .9 * layer->unitsPerMetre;
}

contact::Sample ContactTile::at(const FaceInfo& face, double wx, double wy, double z) const {
    const contact::Layer& L = *layer;
    contact::Sample out;
    const double depth = (z - L.frontZ) / L.unitsPerMetre, pixelM = 1 / (scale * L.unitsPerMetre);
    const double x = L.originXM + wx / L.unitsPerMetre,
                 y = L.originYM + wy / L.unitsPerMetre - L.walkFrontM + L.rise * depth;
    for (int j = 0; j < taps; j++) {
        for (int i = 0; i < taps; i++) {
            const double sx = x + ((i + .5) / taps - .5) * pixelM, sy = y + ((j + .5) / taps - .5) * pixelM;
            const contact::Sample s = face.wall ? L.sampleLedge(face.prism, sx, y, depth)
                                                : L.sampleFace(face.prism, face.slot, sx, sy);
            const double w = 1.0 / (taps * taps);
            out.excavation += s.excavation * w;
            out.sediment += s.sediment * w;
            out.erosion += s.erosion * w;
            out.minerals += s.minerals * w;
            out.slopeU += s.slopeU * w;
            out.slopeV += s.slopeV * w;
        }
    }
    return out;
}
} // namespace prkos::terrain::paint
