#include "prkos/procgen/vegetation/mapCache.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace prkos::vegetation {
namespace {
constexpr size_t budget = 32 * 1024 * 1024;
size_t allocation(const prkos::model::Model& data) {
    size_t total = 0;
    for (const auto& image : data.images) {
        for (int w = image.width, h = image.height;; w = std::max(1, w / 2), h = std::max(1, h / 2)) {
            total += size_t(w) * h * 4;
            if (w == 1 && h == 1) {
                break;
            }
        }
    }
    return total;
}
} // namespace
MapCache::~MapCache() {
    for (const auto& entry : maps) {
        release(entry.handle);
    }
}
void MapCache::beginFrame() {
    ++tick;
    if (baking.valid() && baking.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        finishMaps(false);
    }
    std::erase_if(maps, [&](const Maps& entry) {
        if (tick - entry.used < 180) {
            return false;
        }
        release(entry.handle);
        resident -= entry.bytes;
        return true;
    });
}
void MapCache::finishMaps(bool wait) {
    auto data = baking.get();
    pending.bytes = allocation(data);
    while (resident + pending.bytes > budget) {
        auto oldest = std::ranges::min_element(maps, {}, &Maps::used);
        if (oldest == maps.end() || oldest->used == tick) {
            return;
        }
        release(oldest->handle);
        resident -= oldest->bytes;
        maps.erase(oldest);
    }
    pending.handle = upload(data);
    pending.used = wait ? tick : tick - 1;
    resident += pending.bytes;
    maps.push_back(std::move(pending));
}
MapCache::Binding MapCache::request(const build::Recipe& key, double pixels, bool wait, double sharedPixels) {
    Binding instance;
    int size = build::mapSize(std::max(pixels, sharedPixels));
    // Keep at least the previous frame's visible sets while zooming. A shared
    // material already visible at this size needs no additional allocation.
    size_t busy = 0;
    Maps* best = nullptr;
    for (auto& entry : maps) {
        if (entry.key == key) {
            if (!best || std::abs(entry.size - size) < std::abs(best->size - size)) {
                best = &entry;
            }
        } else if (entry.used + 1 >= tick) {
            busy += entry.bytes;
        }
    }
    // Three RGBA8 maps including mip levels occupy at most 16 bytes per base texel.
    // Reserve room for small visible sets even with multiple screen-filling surfaces.
    constexpr size_t reserve = 2 * 1024 * 1024;
    while (size > 128 && busy + size_t(size) * size * 16 > budget - reserve) {
        size /= 2;
    }
    if (best && best->size != size) {
        for (auto& entry : maps) {
            if (entry.size == size && entry.key == key) {
                best = &entry;
            }
        }
    }
    if ((!best || best->size != size) && !baking.valid() &&
        busy + (size == 128 ? size_t(128) * 128 * 4 * 4 / 3 : size_t(size) * size * 16) <= budget) {
        pending = {key, size, tick};
        baking = std::async(std::launch::async,
                            [this, key, size] { return build::bake(key, materials, tone, size); });
        if (wait) {
            finishMaps(true);
            best = nullptr;
            for (auto& entry : maps) {
                if (entry.size == size && entry.key == key) {
                    best = &entry;
                }
            }
        }
    }
    if (!best) {
        // No cache hit yet. Use a material tint until the worker has produced the first image.
        const auto m = std::ranges::find(materials, key.material, &build::Material::id);
        if (m == materials.end()) {
            throw std::invalid_argument("Unknown map material");
        }
        for (int j = 0; j < 3; ++j) {
            instance.tint[j] *= build::linearOf(std::lerp(m->base[j], m->tip[j], key.gradient * .5f));
        }
        return instance;
    }
    best->used = tick;
    instance.maps = best->handle;
    auto fade = [&](float start, float end) {
        return std::clamp((float(pixels) - start) / (end - start), 0.f, 1.f);
    };
    instance.mapDetail = fade(160, 350);
    if (best->size >= 256 && std::ranges::any_of(key.stack, [](const build::Layer& l) {
            return l.channel == build::Channel::Thickness && l.strength > 0;
        })) {
        instance.transmission = fade(160, 260) * .85f;
    }
    return instance;
}
} // namespace prkos::vegetation
