#include "prkos/input/controls.hpp"

#include <algorithm>

namespace prkos::input {

const ActionFrame& Controls::update(const Devices& devices) {
    return update(bindings.values(devices));
}

const ActionFrame& Controls::update(const std::array<double, maxActions>& values) {
    const std::bitset<maxActions> before = frame_.heldBits;
    frame_.values = {};
    frame_.heldBits.reset();
    for (int i = 0; i < count_; ++i) {
        const auto k = static_cast<std::size_t>(i);
        frame_.values[k] = std::clamp(values[k], 0.0, 1.0);
        frame_.heldBits.set(k, frame_.values[k] >= bindings.pressThreshold);
    }
    frame_.pressedBits = frame_.heldBits & ~before;
    frame_.releasedBits = before & ~frame_.heldBits;
    return frame_;
}

ActionScript& ActionScript::hold(ActionId action, double fromSeconds, double seconds, double value) {
    spans_.push_back({action, fromSeconds, fromSeconds + seconds, value});
    return *this;
}

std::array<double, maxActions> ActionScript::valuesAt(double seconds) const {
    std::array<double, maxActions> out{};
    for (const Span& s : spans_) {
        if (seconds >= s.from && seconds < s.to && s.action.index >= 0 && s.action.index < maxActions) {
            double& value = out[static_cast<std::size_t>(s.action.index)];
            value = std::max(value, s.value);
        }
    }
    return out;
}

double ActionScript::duration() const {
    double end = 0;
    for (const Span& s : spans_) {
        end = std::max(end, s.to);
    }
    return end;
}

} // namespace prkos::input
