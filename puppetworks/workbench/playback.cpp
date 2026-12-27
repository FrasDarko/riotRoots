#include "workbench/playback.hpp"

#include <algorithm>
#include <utility>

namespace puppetworks {
namespace {
constexpr double same = 1e-6;
} // namespace

void Playback::setSpeed(double speed) {
    speed_ = std::clamp(speed, slowest, fastest);
}

void Playback::slower() {
    const auto above = std::lower_bound(speeds.begin(), speeds.end(), speed_ - same);
    speed_ = above == speeds.begin() ? slowest : *(above - 1);
}

void Playback::faster() {
    const auto above = std::upper_bound(speeds.begin(), speeds.end(), speed_ + same);
    speed_ = above == speeds.end() ? fastest : *above;
}

void Playback::begin(double wallSeconds) {
    steps_ = std::exchange(asked_, false);
    wallSeconds_ = steps_ ? frameSeconds : wallSeconds;
}

} // namespace puppetworks
