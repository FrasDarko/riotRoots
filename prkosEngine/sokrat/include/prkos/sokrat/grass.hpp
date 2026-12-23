/// @file
/// @brief Resident grass detail selection in screen pixels.
/// @code int lod = prkos::sokrat::grassLod(height * pixelsPerMetre, previous); @endcode
#pragma once
#include <algorithm>
namespace prkos::sokrat {
/// Pass -1 on first view. Use a single choice per connected patch in an orthographic view.
inline int grassLod(double pixels, int previous = -1, bool mobile = false) {
    constexpr double limits[] = {28, 9, 3};
    int lod = 0;
    for (double limit : limits) {
        double factor = previous < 0 ? 1 : previous <= lod ? .85 : 1.15;
        if (pixels >= limit * factor) {
            break;
        }
        ++lod;
    }
    return std::max(lod, int(mobile));
}
} // namespace prkos::sokrat
