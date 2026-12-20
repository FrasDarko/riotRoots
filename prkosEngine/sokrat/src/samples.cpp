#include "prkos/sokrat/samples.hpp"

#include <algorithm>
#include <numeric>

namespace prkos::sokrat {
void Samples::add(double value) {
    if (values.size() >= most) {
        lost++;
        return;
    }
    if (values.capacity() < most) {
        values.reserve(most);
    }
    values.push_back(value);
}

void Samples::clear() {
    values.clear();
    lost = 0;
}

double Samples::percentile(double share) const {
    if (values.empty()) {
        return 0;
    }
    std::vector<double> sorted = values;
    const auto at = static_cast<std::ptrdiff_t>(std::clamp(share, 0., 1.) * double(sorted.size() - 1));
    std::nth_element(sorted.begin(), sorted.begin() + at, sorted.end());
    return sorted[static_cast<std::size_t>(at)];
}

double Samples::largest() const {
    return values.empty() ? 0 : *std::max_element(values.begin(), values.end());
}

double Samples::sum() const {
    return std::accumulate(values.begin(), values.end(), 0.);
}

double Samples::shareAbove(double limit) const {
    if (values.empty()) {
        return 0;
    }
    const auto above = std::count_if(values.begin(), values.end(), [&](double v) { return v > limit; });
    return double(above) / double(values.size());
}
} // namespace prkos::sokrat
