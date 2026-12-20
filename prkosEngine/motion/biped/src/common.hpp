// Small helpers shared by the biped's motion generators (private to prkos::biped): tables by a key, the
// trunk's lean, a hash, what the hands hold. Ported from the prototype's src/actor/motion.js; the
// prototype's names are given with each.
#pragma once
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/tuning.hpp"
#include "prkos/motion/rig/skeleton.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace prkos::biped::detail {

inline constexpr double degToRad = 3.14159265358979323846 / 180;

/// @brief A table of `[key, value]` rows (keys ascending) at v, linear between rows and constant beyond
/// its ends. Prototype: `lerpTab(tab, v)`.
inline double lerpTable(std::span<const std::array<double, 2>> table, double v) {
    if (v <= table[0][0]) {
        return table[0][1];
    }
    for (std::size_t i = 1; i < table.size(); ++i) {
        if (v <= table[i][0]) {
            const double a = table[i - 1][0];
            const double valueA = table[i - 1][1];
            const double b = table[i][0];
            const double valueB = table[i][1];
            return valueA + (valueB - valueA) * (v - a) / (b - a);
        }
    }
    return table.back()[1];
}

/// @brief A table of `Keyed<N>` rows at v, each value linear between rows. Prototype: `lerpVec(tab, v)`.
template <std::size_t N> std::array<double, N> lerpTable(std::span<const Keyed<N>> table, double v) {
    if (v <= table[0].key) {
        return table[0].values;
    }
    for (std::size_t i = 1; i < table.size(); ++i) {
        if (v <= table[i].key) {
            const Keyed<N>& a = table[i - 1];
            const Keyed<N>& b = table[i];
            const double t = (v - a.key) / (b.key - a.key);
            std::array<double, N> out{};
            for (std::size_t k = 0; k < N; ++k) {
                out[k] = a.values[k] + (b.values[k] - a.values[k]) * t;
            }
            return out;
        }
    }
    return table.back().values;
}
template <std::size_t N, std::size_t M>
std::array<double, N> lerpTable(const std::array<Keyed<N>, M>& table, double v) {
    return lerpTable(std::span<const Keyed<N>>(table), v);
}

/// @brief A table of `KeyedRows` at v, every number linear between rows. Prototype: `lerpKeys(tab, v)`.
template <std::size_t Rows, std::size_t N>
std::array<std::array<double, N>, Rows> lerpTable(std::span<const KeyedRows<Rows, N>> table, double v) {
    if (v <= table[0].key) {
        return table[0].values;
    }
    for (std::size_t i = 1; i < table.size(); ++i) {
        if (v <= table[i].key) {
            const KeyedRows<Rows, N>& a = table[i - 1];
            const KeyedRows<Rows, N>& b = table[i];
            const double t = (v - a.key) / (b.key - a.key);
            std::array<std::array<double, N>, Rows> out{};
            for (std::size_t j = 0; j < Rows; ++j) {
                for (std::size_t c = 0; c < N; ++c) {
                    out[j][c] = a.values[j][c] + (b.values[j][c] - a.values[j][c]) * t;
                }
            }
            return out;
        }
    }
    return table.back().values;
}
template <std::size_t Rows, std::size_t N, std::size_t M>
std::array<std::array<double, N>, Rows> lerpTable(const std::array<KeyedRows<Rows, N>, M>& table, double v) {
    return lerpTable(std::span<const KeyedRows<Rows, N>>(table), v);
}

/// @brief A lean of the trunk (deg, + forward) shared as in the gait: 30 % pelvis, 70 % spine, the neck
/// keeping the head level. Prototype: `leanTrunk(add, l)`.
inline void leanTrunk(std::array<rig::JointParams, rig::maxBones>& joints, double leanDeg) {
    joints[Pelvis].x += 0.3 * leanDeg;
    joints[Spine1].x += 0.3 * leanDeg;
    joints[Spine2].x += 0.25 * leanDeg;
    joints[Spine3].x += 0.15 * leanDeg;
    joints[Neck].x += -0.6 * leanDeg;
}

/// @brief How far the pelvis may be lowered for the legs to reach their feet, as a share of a leg's length.
/// Lower brings a foot under the hip nearer, not one that is too far to the side: without an end to it the
/// pelvis of a body beside its feet goes down by more on every try.
inline constexpr double mostLowered = 0.6;

/// @brief JavaScript's ToUint32 (`x >>> 0`, and the bits of `x | 0`).
inline std::uint32_t toUint32(double v) {
    if (!std::isfinite(v)) {
        return 0;
    }
    double m = std::fmod(std::trunc(v), 4294967296.0);
    if (m < 0) {
        m += 4294967296.0;
    }
    return static_cast<std::uint32_t>(m);
}

/// @brief A deterministic hash of (k, s) in [0, 1); k and s are taken as 32-bit integers. Prototype: `h01`.
inline double hash01(double k, double s) {
    std::uint32_t x = (toUint32(k) ^ 0x9e3779b9U) * 0x85ebca6bU ^ toUint32(s) * 0xc2b2ae35U;
    x ^= x >> 15;
    x *= 0x2c1b3c6dU;
    x ^= x >> 12;
    return x / 4294967296.0;
}

/// @brief The inertia (kg m^2) the item a hand holds adds about the shoulder: m gripD^2 + its own; 0 for
/// an empty hand (`Tuning::Gait::load`). Prototype: `heldI(rig, s)`.
inline double heldInertia(const Body& body, const Tuning& tuning, Side s) {
    const rig::AttachmentSpec* item = body.held(s);
    const Tuning::Gait::Load& load = tuning.gait.load;
    return item != nullptr ? item->massKg * load.gripD * load.gripD + item->inertiaKgM2 : 0;
}

/// @brief An arm's swing share by what its hand holds: 1 empty, the bat's own `gait.batArm`, any other
/// item by its inertia; at speed (`drive` 0..1) back by `gait.load.drive` of the loss. Prototype:
/// `armShare(rig, s, drive)`.
inline double armShare(const Body& body, const Tuning& tuning, Side s, double drive = 0) {
    const rig::AttachmentSpec* item = body.held(s);
    const Tuning::Gait::Load& load = tuning.gait.load;
    if (item == nullptr) {
        return 1;
    }
    const bool bat = body.heldIndex(s) == body.attachment("bat");
    const double k = bat ? tuning.gait.batArm : 1 / (1 + heldInertia(body, tuning, s) / (load.k * load.armI));
    return k + (1 - k) * load.drive * (std::isnan(drive) ? 0 : drive);
}

/// @brief The thorax's running yaw amplitude (deg) by the loaded arms. Prototype: `thoraxYaw(rig)`.
inline double thoraxYaw(const Body& body, const Tuning& tuning) {
    const Tuning::Gait::Load& load = tuning.gait.load;
    double n = 0;
    for (const Side s : sides) {
        n = n + std::min(1.0, heldInertia(body, tuning, s) / load.loadedI);
    }
    return load.yawFree - (load.yawFree - load.yawLoaded) * n / 2;
}

} // namespace prkos::biped::detail
