/// @file
/// @brief What each layer takes of the time it takes to put a pose together, for a tool that shows it.
/// @details Only a composer that was asked to (`Composer::measure`) reads the clock, and what it reads goes
/// nowhere but here: a measured pose is the same pose.
///
/// @code
///   layers::LayerCosts latest, usual;
///   composer.measure(&latest);                  // borrowed; nullptr stops it
///   composer.compose(moment);
///   usual.follow(latest, .1);                   // steady enough to read
///   double all = usual.microseconds();          // and usual[layers::Layer::Bat] of it for the bat
/// @endcode
#pragma once
#include "prkos/motion/layers/layerList.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <numeric>

namespace prkos::layers {

class LayerCosts {
public:
    /// @return A layer's part, microseconds.
    double& operator[](Layer layer) {
        return microseconds_[static_cast<std::size_t>(layer)];
    }
    double operator[](Layer layer) const {
        return microseconds_[static_cast<std::size_t>(layer)];
    }
    /// @return What the whole pose takes, microseconds.
    double microseconds() const {
        return std::accumulate(microseconds_.begin(), microseconds_.end(), 0.);
    }
    /// @brief A share of the way from here to `latest`.
    void follow(const LayerCosts& latest, double share) {
        for (std::size_t i = 0; i < layerCount; ++i) {
            microseconds_[i] += (latest.microseconds_[i] - microseconds_[i]) * share;
        }
    }

private:
    std::array<double, layerCount> microseconds_{};
};

/// @brief Counts the time since the last call to one layer after the other. Without costs it does nothing.
class CostLaps {
public:
    explicit CostLaps(LayerCosts* costs) : costs_(costs) {
        if (costs_) {
            *costs_ = {};
            last_ = Clock::now();
        }
    }
    /// @brief What was done since the last call was this layer's.
    void went(Layer layer) {
        if (costs_) {
            const Clock::time_point now = Clock::now();
            (*costs_)[layer] += std::chrono::duration<double, std::micro>(now - last_).count();
            last_ = now;
        }
    }

private:
    using Clock = std::chrono::steady_clock;
    LayerCosts* costs_;
    Clock::time_point last_{};
};

} // namespace prkos::layers
