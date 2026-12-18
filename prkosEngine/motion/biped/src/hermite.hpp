// A curve through keys - cubic Hermite with finite-difference tangents - for any number of values per key
// (private to prkos::biped). Ported from the prototype's src/actor/motion.js: hermiteVec (the roll's
// keys), hermiteKeys (the swing's, through `gaitSetup.hpp`) - the same arithmetic.
#pragma once

#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace prkos::biped::detail {

/// @brief The N values at u on the curve through n keys (keys ascending): cubic Hermite, each value's
/// tangent at a key the difference of its neighbours' over their keys' distance (one-sided at the ends),
/// constant beyond the first and the last key. `key(i)` gives key i's position, `value(i, c)` its value c.
/// @pre n >= 2.
template <std::size_t N, typename KeyAt, typename ValueAt>
std::array<double, N> hermiteThrough(std::size_t n, KeyAt key, ValueAt value, double u) {
    std::array<double, N> out{};
    const auto valuesOf = [&](std::size_t i) {
        for (std::size_t c = 0; c < N; ++c) {
            out[c] = value(i, c);
        }
        return out;
    };
    if (u <= key(0)) {
        return valuesOf(0);
    }
    if (u >= key(n - 1)) {
        return valuesOf(n - 1);
    }
    std::size_t i = 0;
    while (i < n - 2 && u > key(i + 1)) {
        ++i;
    }
    const double t0 = key(i);
    const double h = key(i + 1) - t0;
    const double t = (u - t0) / h;
    const auto tangent = [&](std::size_t j, std::size_t c) {
        const std::size_t a = j > 0 ? j - 1 : 0;
        const std::size_t b = std::min(n - 1, j + 1);
        return (value(b, c) - value(a, c)) / std::max(1e-6, key(b) - key(a));
    };
    const double h00 = 2 * t * t * t - 3 * t * t + 1;
    const double h10 = t * t * t - 2 * t * t + t;
    const double h01 = -2 * t * t * t + 3 * t * t;
    const double h11 = t * t * t - t * t;
    for (std::size_t c = 0; c < N; ++c) {
        out[c] =
            h00 * value(i, c) + h10 * h * tangent(i, c) + h01 * value(i + 1, c) + h11 * h * tangent(i + 1, c);
    }
    return out;
}

/// @brief The values at u on the curve through `Keyed` rows (keys ascending). Prototype:
/// `hermiteVec(K, u)`. @pre At least two rows.
template <std::size_t N> std::array<double, N> hermiteVec(std::span<const Keyed<N>> keys, double u) {
    return hermiteThrough<N>(
        keys.size(), [&](std::size_t i) { return keys[i].key; },
        [&](std::size_t i, std::size_t c) { return keys[i].values[c]; }, u);
}

} // namespace prkos::biped::detail
