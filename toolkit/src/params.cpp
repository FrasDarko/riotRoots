#include "toolkit/params.hpp"

#include "toolkit/graph.hpp"

#include <algorithm>
#include <cmath>

namespace toolkit {

double stepped(const SliderSpec& spec, double value) {
    const double low = std::min(spec.minimum, spec.maximum);
    const double high = std::max(spec.minimum, spec.maximum);
    if (!std::isfinite(value)) {
        return low;
    }
    double v = std::clamp(value, low, high);
    if (spec.step > 0) {
        v = low + std::round((v - low) / spec.step) * spec.step;
        if (v > high + spec.step * 1e-9) {
            v -= spec.step; // the range is not a whole number of steps: stay below the top
        }
        // Round off the binary residue of the multiplication, so 0.1 steps give 0.3 and not
        // 0.30000000000000004.
        const double unit = std::pow(10.0, std::max(decimalsOf(spec), 0) + 3);
        v = std::round(v * unit) / unit;
        v = std::clamp(v, low, high);
    }
    return v;
}

bool differs(const SliderSpec& spec, double value, double reference) {
    const double half = 0.5 * std::pow(10.0, -decimalsOf(spec));
    return std::abs(value - reference) >= half * (1 - 1e-9);
}

std::string formatValue(const SliderSpec& spec, double value) {
    return formatValue(value, decimalsOf(spec), spec.unit);
}

} // namespace toolkit
