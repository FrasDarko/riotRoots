#include "prkos/procgen/construction/library.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace prkos::construction {
namespace {
float smooth(float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
float vein(const Recipe& r, float across, float v, float footprint) {
    const auto& a = r.anatomy;
    if (a.type == Venation::None) {
        return 0;
    }
    float x = std::abs(across);
    float mid = 1 - smooth(x / (.013f + .035f * (1 - v) + footprint));
    float cycle = 0, amplitude = 0;
    if (a.type == Venation::Parallel) {
        cycle = x * a.branches * (1 + a.curvature * .13f * v * (1 - v));
        amplitude = .52f;
    } else {
        // At the margin the phase matches the contour exactly. Sweep moves
        // the attachment down the midrib, curvature sets the intervening arc.
        bool lobed = std::ranges::find(r.order, Modifier::Lobes) != r.order.end();
        cycle = lobed ? float(lobePhase(r.lobes, v, across > 0)) : v * a.branches;
        float count = float(lobed ? r.lobes.count : a.branches);
        cycle += a.sweep * (1 - x) * (1 + a.curvature * x);
        amplitude = .78f * (1 - .65f * x) * smooth(cycle) * smooth(count + 1 - cycle);
    }
    float d = std::abs(cycle - std::round(cycle));
    float width = a.type == Venation::Parallel ? .16f : .045f;
    float branch = amplitude * (1 - smooth(d / (width + footprint)));
    return std::max(mid, branch) * smooth((1 - v) * 10);
}
float combine(float base, float value, float opacity, Blend mode) {
    float out = value;
    switch (mode) {
    case Blend::Replace:
        break;
    case Blend::Multiply:
        out = base * value;
        break;
    case Blend::Screen:
        out = 1 - (1 - base) * (1 - value);
        break;
    case Blend::Overlay:
        out = base < .5f ? 2 * base * value : 1 - 2 * (1 - base) * (1 - value);
        break;
    }
    return std::lerp(base, out, opacity);
}
struct Pixel {
    Colour colour;
    float height, roughness, thickness, visibility = 1;
};
Pixel sample(const Material& m, const Recipe& r, const Tone& tone, float u, float v, float footprint,
             bool detail) {
    float gain = 1, noise = .5f;
    if (!tone.pixels.empty()) {
        const unsigned x = std::min(unsigned(u * tone.width), tone.width - 1);
        const unsigned y = std::min(unsigned(v * tone.height), tone.height - 1);
        noise = tone.pixels[y * tone.width + x] / 255.f;
        gain += r.grain * (noise * 2 - 1);
    }
    const auto& layers = r.layers;
    const float across = 2 * u - 1;
    float mask = 0;
    if (layers.spot > 0) {
        // A soft basal mark in surface coordinates follows the part through all poses.
        const float y = v / layers.reach;
        const float edge = std::clamp((1.f - y * y - 2.4f * across * across) * 3.f, 0.f, 1.f);
        mask = layers.spot * edge * edge * (3.f - 2.f * edge);
    }
    if (layers.veins > 0 && r.anatomy.type == Venation::None) {
        const float fan = across / (.34f + v);
        const float phase = 23.f * fan + .55f * std::sin(7.f * v + fan * 5.f);
        const float ridge = .5f + .5f * std::cos(phase);
        const float narrow = ridge * ridge * ridge * ridge;
        gain *= 1.f - layers.veins * narrow * narrow * (1.f - v) * v * 3.f;
    }
    Colour out{};
    for (int j = 0; j < 3; ++j) {
        const float pigment = std::lerp(m.base[j], m.tip[j], r.gradient * v);
        out[j] = std::clamp(gain * std::lerp(pigment, layers.colour[j], mask), 0.f, 1.f);
    }
    Pixel p{out, 0, m.roughness, 1};
    float x = std::abs(across);
    float vascular = -1, fold = -1, fibre = -1;
    for (const auto& l : r.stack) {
        if (!detail && l.channel != Channel::Pigment) {
            continue;
        }
        float f = 1;
        switch (l.mask) {
        case Mask::All:
            break;
        case Mask::Edge:
            f = 1 - smooth((1 - x) / l.reach);
            break;
        case Mask::Base:
            f = 1 - smooth(v / l.reach);
            break;
        case Mask::Tip:
            f = 1 - smooth((1 - v) / l.reach);
            break;
        case Mask::Center:
            f = 1 - smooth(x / l.reach);
            break;
        case Mask::Veins:
            if (vascular < 0) {
                vascular = vein(r, across, v, footprint);
            }
            f = smooth(vascular / l.reach);
            break;
        case Mask::Folds:
            if (fold < 0) {
                float phase = across * (28.f - 9.f * v) + 2.4f * v + 1.6f * std::sin(across * 6.f + v * 3.f);
                fold = .5f + .34f * std::sin(phase) + .16f * std::sin(phase * 2.35f + .5f);
            }
            f = smooth((fold - .5f) / l.reach + .5f);
            break;
        case Mask::Fibres:
            if (fibre < 0) {
                float a = across * (156.f - 19.f * v) + std::sin(13.f * across + v * 5.f) * 3.f;
                float amplitude = smooth((1.f - footprint * 92.f) * 1.6f);
                fibre = .5f + amplitude * (.31f * std::sin(a) + .19f * std::sin(1.63f * a + v * 9.f + noise));
            }
            f = smooth((fibre - .5f) / l.reach + .5f);
            break;
        case Mask::Noise:
            f = smooth((noise - .5f) / l.reach + .5f);
            break;
        }
        auto apply = [&](float& channel, int index = 0) {
            channel = combine(channel, l.value[index], f * l.strength, l.blend);
        };
        switch (l.channel) {
        case Channel::Pigment:
            for (int j = 0; j < 3; ++j) {
                apply(p.colour[j], j);
            }
            break;
        case Channel::Height:
            apply(p.height);
            break;
        case Channel::Roughness:
            apply(p.roughness);
            break;
        case Channel::Occlusion:
            // Occlusion is authored as blocked light. Store visibility for lighting and mip generation.
            {
                float blocked = 1 - p.visibility;
                apply(blocked);
                p.visibility = 1 - blocked;
            }
            break;
        case Channel::Thickness:
            apply(p.thickness);
            break;
        }
    }
    return p;
}

} // namespace
Colour surfaceColour(const Material& m, const Recipe& r, const Tone& tone, float u, float v) {
    return sample(m, r, tone, u, v, 0, false).colour;
}
int mapSize(double pixels) {
    return pixels < 160 ? 128 : pixels < 320 ? 256 : pixels < 720 ? 512 : 1024;
}
Recipe mapRecipe(const Recipe& r) {
    Recipe key;
    key.material = r.material;
    key.layers = r.layers;
    key.layers.opacity = 1;
    key.gradient = r.gradient;
    key.grain = r.grain;
    key.stack = r.stack;
    key.anatomy = r.anatomy;
    key.anatomy.fold = 0;
    if (r.anatomy.type == Venation::Pinnate && std::ranges::find(r.order, Modifier::Lobes) != r.order.end()) {
        key.order = {Modifier::Lobes};
        key.lobes.count = r.lobes.count;
        key.lobes.offset = r.lobes.offset;
        key.anatomy.branches = r.lobes.count;
    }
    return key;
}
model::Model bake(const Recipe& r, std::span<const Material> materials, const Tone& tone, int size) {
    validateParameters(r);
    const auto it = std::ranges::find(materials, r.material, &Material::id);
    if (it == materials.end() || tone.pixels.size() != size_t(tone.width) * tone.height ||
        (size != 128 && size != 256 && size != 512 && size != 1024)) {
        throw std::invalid_argument("Invalid surface map inputs");
    }
    model::Model result;
    result.name = r.material;
    auto& m = result.materials.emplace_back();
    auto uses = [&](Channel c) {
        return size >= 256 &&
               std::ranges::any_of(r.stack, [&](const Layer& l) { return l.channel == c && l.strength > 0; });
    };
    // Narrow blades need far fewer samples across the blade than along it.
    const int w = r.anatomy.type == Venation::None
                      ? size
                      : std::max(128, size / (r.anatomy.type == Venation::Parallel ? 4 : 2));
    auto add = [&](const char* name) {
        result.images.push_back({name, {}, w, size, true});
        result.images.back().encoded.resize(size_t(w) * size * 4);
        return int(result.images.size() - 1);
    };
    m.baseColourImage = add("colour");
    if (uses(Channel::Height)) {
        m.normalImage = add("normal");
    }
    if (uses(Channel::Roughness) || uses(Channel::Thickness) || uses(Channel::Occlusion)) {
        m.metallicRoughnessImage = add("properties");
    }
    auto write = [&](int image, int i, float x, float y, float z, float alpha = 1) {
        auto byte = [](float val) { return std::uint8_t(std::clamp(val, 0.f, 1.f) * 255 + .5f); };
        auto* rgba = result.images[image].encoded.data() + 4 * i;
        rgba[0] = byte(x);
        rgba[1] = byte(y);
        rgba[2] = byte(z);
        rgba[3] = byte(alpha);
    };
    // Retain three height rows while emitting central differences, even for the largest map.
    std::vector<float> rows(m.normalImage < 0 ? 0 : 3 * w);
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < w; ++x) {
            int i = y * w + x;
            auto p = sample(*it, r, tone, (x + .5f) / w, (y + .5f) / size, 1.f / w, size >= 256);
            write(0, i, p.colour[0], p.colour[1], p.colour[2]);
            if (m.metallicRoughnessImage >= 0) {
                write(m.metallicRoughnessImage, i, p.thickness, p.roughness, 1, p.visibility);
            }
            if (!rows.empty()) {
                rows[i % (3 * w)] = p.height;
            }
        }
        if (rows.empty() || y == 0) {
            continue;
        }
        for (int j = y - 1; j <= (y == size - 1 ? y : y - 1); ++j) {
            auto height = [&](int col, int row) {
                return rows[(std::clamp(row, 0, size - 1) % 3) * w + std::clamp(col, 0, w - 1)];
            };
            for (int x = 0; x < w; ++x) {
                float dx = (height(x - 1, j) - height(x + 1, j)) * w * .004f;
                float dy = (height(x, j - 1) - height(x, j + 1)) * size * .002f;
                float scale = .5f / std::sqrt(dx * dx + dy * dy + 1);
                write(m.normalImage, j * w + x, .5f + dx * scale, .5f + dy * scale, .5f + scale);
            }
        }
    }
    return result;
}
} // namespace prkos::construction
