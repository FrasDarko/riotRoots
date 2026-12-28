/// @file
/// @brief Internal: a closed line of points measured by the length along it.
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/math/vector.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace prkos::rhizome::detail {
using math::Vec2;

inline Vec2 unit(Vec2 v) {
    const double l = math::length(v);
    return l > 0 ? v * (1 / l) : Vec2{1, 0};
}
/// What lies on the left of a direction on screen (y down).
inline Vec2 leftOf(Vec2 d) {
    return {d.y, -d.x};
}

class Curve {
public:
    struct Near {
        double s{}, distance = 1e30;
        Vec2 at{};
    };
    explicit Curve(std::span<const WorldPoint> ring) {
        for (const auto p : ring) {
            if (points_.empty() || math::length(points_.back() - Vec2{p.x, p.y}) > 1e-9) {
                points_.push_back({p.x, p.y});
            }
        }
        while (points_.size() > 1 && math::length(points_.back() - points_.front()) <= 1e-9) {
            points_.pop_back();
        }
        low_ = high_ = points_.empty() ? Vec2{} : points_.front();
        for (std::size_t k = 0; k < points_.size(); ++k) {
            starts_.push_back(length_);
            length_ += math::length(points_[(k + 1) % points_.size()] - points_[k]);
            low_ = {std::min(low_.x, points_[k].x), std::min(low_.y, points_[k].y)};
            high_ = {std::max(high_.x, points_[k].x), std::max(high_.y, points_[k].y)};
        }
    }
    double length() const {
        return length_;
    }
    std::size_t size() const {
        return points_.size();
    }
    double wrap(double s) const {
        s = std::fmod(s, length_);
        return s < 0 ? s + length_ : s;
    }
    /// How far it is from one place on to another, the way the line runs.
    double from(double a, double b) const {
        return wrap(b - a);
    }
    Vec2 at(double s) const {
        s = wrap(s);
        const auto next = std::ranges::upper_bound(starts_, s);
        const auto k = std::size_t(next - starts_.begin()) - 1;
        const auto a = points_[k], b = points_[(k + 1) % points_.size()];
        const double l = math::length(b - a);
        return l > 0 ? a + (b - a) * ((s - starts_[k]) / l) : a;
    }
    /// Which way it runs, over a stretch either side.
    Vec2 direction(double s, double over) const {
        return unit(at(s + over) - at(s - over));
    }
    /// @param within Places further than this are of no interest.
    Near nearest(Vec2 p, double within = 1e30) const {
        Near best;
        best.distance = within;
        if (p.x < low_.x - within || p.y < low_.y - within || p.x > high_.x + within ||
            p.y > high_.y + within) {
            return best;
        }
        for (std::size_t k = 0; k < points_.size(); ++k) {
            const auto a = points_[k], e = points_[(k + 1) % points_.size()] - a;
            const double ee = math::dot(e, e), t = ee > 0 ? std::clamp(math::dot(p - a, e) / ee, 0., 1.) : 0.;
            const auto at = a + e * t;
            const double d = math::length(p - at);
            if (d < best.distance) {
                best = {starts_[k] + t * std::sqrt(ee), d, at};
            }
        }
        return best;
    }
    bool holds(Vec2 p) const {
        bool inside = false;
        for (std::size_t k = 0; k < points_.size(); ++k) {
            const auto a = points_[k], b = points_[(k + 1) % points_.size()];
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
                inside = !inside;
            }
        }
        return inside;
    }

private:
    std::vector<Vec2> points_;
    std::vector<double> starts_;
    double length_{};
    Vec2 low_{}, high_{};
};
} // namespace prkos::rhizome::detail
