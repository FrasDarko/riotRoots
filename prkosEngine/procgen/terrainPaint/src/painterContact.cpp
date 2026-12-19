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
    : layer(contactLayer), scale(pixelsPerUnit) {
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
        if (block->loose.empty() || d[1] < left || d[0] > right || d[3] < top || d[2] > bottom) {
            continue;
        }
        if (!anyLoose) {
            constexpr float far = std::numeric_limits<float>::infinity();
            b.loose.assign(static_cast<size_t>(w) * static_cast<size_t>(h), LoosePixel{far, 0, 0, 1, 0, {}});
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

void ContactTile::drawLoose(const contact::Block& block, PaintContext::Buffers& b, double ox, double oy,
                            int w, int h) {
    const contact::Layer& L = *layer;
    const double ppm = scale * L.unitsPerMetre;
    for (const auto& t : block.loose) {
        std::array<double, 3> x{}, y{};
        for (size_t k = 0; k < 3; k++) {
            const auto& v = t.corners[k];
            x[k] = (double(v.x) - L.originXM) * ppm - ox * scale;
            y[k] = (double(v.y) + L.walkFrontM - L.rise * v.depthM - L.originYM) * ppm - oy * scale;
        }
        const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
        if (std::abs(area) < 1e-9) {
            continue;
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
                if (b0 < -1e-9 || b1 < -1e-9 || b2 < -1e-9) {
                    continue;
                }
                const auto mix = [&](auto&& of) {
                    return static_cast<float>(b0 * of(t.corners[0]) + b1 * of(t.corners[1]) +
                                              b2 * of(t.corners[2]));
                };
                const float z = static_cast<float>(
                    L.frontZ + L.unitsPerMetre * mix([](const contact::LooseVertex& v) { return v.depthM; }));
                LoosePixel& here =
                    b.loose[static_cast<size_t>(py) * static_cast<size_t>(w) + static_cast<size_t>(px)];
                if (z < here.z) {
                    here = {z,
                            mix([](const contact::LooseVertex& v) { return v.normal[0]; }),
                            mix([](const contact::LooseVertex& v) { return v.normal[1]; }),
                            mix([](const contact::LooseVertex& v) { return v.normal[2]; }),
                            t.shade,
                            t.kind};
                }
            }
        }
    }
}

ContactPixel ContactTile::at(const FaceInfo& face, double wx, double wy, double z) const {
    const contact::Layer& L = *layer;
    ContactPixel out;
    const double depth = (z - L.frontZ) / L.unitsPerMetre, pixelM = 1 / (scale * L.unitsPerMetre);
    const double x = L.originXM + wx / L.unitsPerMetre,
                 y = L.originYM + wy / L.unitsPerMetre - L.walkFrontM + L.rise * depth;
    double behind = 0;
    if (!face.wall) {
        // The broken face is further back than the face it broke from, and the view looks down on it: it is
        // met lower on the rock, where the ray reaches it.
        for (int round = 0; round < 6; round++) {
            behind = L.pocketAt(face.prism, face.slot, x, y + L.rise * behind);
        }
    }
    const double at = y + L.rise * behind;
    for (int j = 0; j < taps; j++) {
        for (int i = 0; i < taps; i++) {
            const double sx = x + ((i + .5) / taps - .5) * pixelM, sy = at + ((j + .5) / taps - .5) * pixelM;
            const contact::Sample s = face.wall ? L.sampleLedge(face.prism, sx, y, depth)
                                                : L.sampleFace(face.prism, face.slot, sx, sy);
            const double w = 1.0 / (taps * taps);
            out.sample.excavation += s.excavation * w;
            out.sample.sediment += s.sediment * w;
            out.sample.erosion += s.erosion * w;
            out.sample.minerals += s.minerals * w;
            out.sample.slopeU += s.slopeU * w;
            out.sample.slopeV += s.slopeV * w;
        }
    }
    if (behind > 0) {
        const double step = contact::texelM;
        out.back = behind * L.unitsPerMetre;
        out.slopeX = (L.pocketAt(face.prism, face.slot, x + step, at) -
                      L.pocketAt(face.prism, face.slot, x - step, at)) /
                     (2 * step);
        out.slopeY = (L.pocketAt(face.prism, face.slot, x, at + step) -
                      L.pocketAt(face.prism, face.slot, x, at - step)) /
                     (2 * step);
    }
    return out;
}
} // namespace prkos::terrain::paint
