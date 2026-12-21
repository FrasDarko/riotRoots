/// @file
/// @brief Values that change over a particle's life or an effect's time, and numbers bound to parameters.
/// @details A `Curve` holds keys at normalised times 0 to 1 with strictly increasing times and is evaluated
/// with the curve's interpolation; before the first key it holds the first value, after the last the last.
/// An empty curve stands for a fallback the caller gives (usually 1 for a multiplier, 0 for a
/// contribution). A `Scalar` is a number of a definition that a tunable parameter may drive:
/// `offset + scale * parameter`.
///
/// @code
///   using namespace prkos::aether;
///   Curve<float> fade{{{0, 1.f}, {.7f, 1.f}, {1, 0.f}}};
///   float alpha = fade.at(.85f, 1);            // 0.5
///   Scalar rate{.constant = 0, .parameter = 0, .scale = 200};
///   double perSecond = rate.value(params);     // 200 * params[0]
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"

#include <span>
#include <vector>

namespace prkos::aether {
/// @brief How a curve or a parameter moves between two known values.
enum class Interpolation {
    Step,   ///< Holds a value until the next key.
    Linear, ///< Straight line between keys.
    Smooth  ///< Smoothstep between keys: no kink at the keys, for looping motion.
};

/// @brief Blend two values: floats and colours alike.
inline float blendValues(float a, float b, float t) {
    return a + (b - a) * t;
}
inline Rgb blendValues(Rgb a, Rgb b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}

/// @brief Keys over normalised time [0, 1].
template <class T> struct Curve {
    struct Key {
        float time = 0;
        T value{};
    };
    std::vector<Key> keys;
    Interpolation interpolation = Interpolation::Linear;

    bool empty() const {
        return keys.empty();
    }
    /// @return The value at `t` (clamped to [0, 1]), or `fallback` when the curve has no keys.
    /// @pre Key times strictly increase (the loader guarantees it).
    T at(float t, T fallback) const {
        if (keys.empty()) {
            return fallback;
        }
        if (!(t > keys.front().time)) {
            return keys.front().value;
        }
        if (t >= keys.back().time) {
            return keys.back().value;
        }
        std::size_t i = 1;
        while (keys[i].time <= t) { // few keys: a linear search beats a binary one
            i++;
        }
        const Key& a = keys[i - 1];
        const Key& b = keys[i];
        float f = (t - a.time) / (b.time - a.time);
        if (interpolation == Interpolation::Step) {
            return a.value;
        }
        if (interpolation == Interpolation::Smooth) {
            f = f * f * (3 - 2 * f);
        }
        return blendValues(a.value, b.value, f);
    }
};

/// @brief A number of a definition, constant or driven by a tunable parameter.
struct Scalar {
    double constant = 0;
    int parameter = -1; ///< Index into EffectDefinition::parameters, or -1 for the constant.
    double scale = 1;
    double offset = 0;
    /// @return The value for the instance's current parameter values (indexed like the definition's).
    double value(std::span<const double> parameters) const {
        return parameter < 0 || std::size_t(parameter) >= parameters.size()
                   ? constant
                   : offset + scale * parameters[std::size_t(parameter)];
    }
};

/// @brief A random choice between two numbers, drawn once per birth.
struct Range {
    Scalar low, high;
    /// @return The value at the random fraction `u` in [0, 1).
    double at(double u, std::span<const double> parameters) const {
        const double a = low.value(parameters), b = high.value(parameters);
        return a + (b - a) * u;
    }
    static Range fixed(double v) {
        return {{v}, {v}};
    }
};
} // namespace prkos::aether
