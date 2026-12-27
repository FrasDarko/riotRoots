// Random numbers and noise of the painters: pure functions of a seed and a place.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace prkos::backdrops {
inline std::uint32_t mixed(std::uint32_t h) {
    h ^= h >> 16;
    h *= 0x7feb352dU;
    h ^= h >> 15;
    h *= 0x846ca68bU;
    return h ^ (h >> 16);
}
inline std::uint32_t hashed(std::uint32_t seed, int x, int y) {
    return mixed(mixed(seed ^ std::uint32_t(x) * 0x9e3779b9U) + std::uint32_t(y) * 0x85ebca6bU);
}
/// 0 up to 1.
inline float chance(std::uint32_t seed, int x, int y) {
    return float(hashed(seed, x, y) >> 8) * 0x1p-24F;
}
inline float smooth(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.F, 1.F);
    return t * t * (3 - 2 * t);
}
inline float blend(float a, float b, float t) {
    return a + (b - a) * t;
}

/// Gradient noise, about -1 to 1, that repeats after `period` in x.
inline float noise(std::uint32_t seed, float x, float y, int period) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    const float dx = x - fx, dy = y - fy;
    const auto corner = [&](int cx, int cy) {
        const int wrapped = ((ix + cx) % period + period) % period;
        const std::uint32_t h = hashed(seed, wrapped, iy + cy);
        const float gx = float(h & 0xffffU) / 32767.5F - 1, gy = float(h >> 16) / 32767.5F - 1;
        return gx * (dx - float(cx)) + gy * (dy - float(cy));
    };
    const auto fade = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    const float u = fade(dx), v = fade(dy);
    return 1.5F * blend(blend(corner(0, 0), corner(1, 0), u), blend(corner(0, 1), corner(1, 1), u), v);
}
/// Octaves of noise, each twice as fine and `gain` as strong; about -1 to 1. `x` goes from 0 to `period`.
inline float cloudy(std::uint32_t seed, float x, float y, int period, int octaves, float gain = .5F) {
    float sum = 0, strength = 1, all = 0;
    for (int i = 0; i < octaves; ++i) {
        sum += strength * noise(seed + std::uint32_t(i) * 101, x, y, period);
        all += strength;
        strength *= gain;
        x *= 2;
        y *= 2;
        period *= 2;
    }
    return sum / all;
}
} // namespace prkos::backdrops
