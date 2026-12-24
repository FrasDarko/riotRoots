/// @file
/// @brief Resident grass detail selection in screen pixels.
/// @code int lod = prkos::sokrat::grassLod(height * pixelsPerMetre, previous); @endcode
#pragma once
#include "prkos/sokrat/occlusion.hpp"
#include <algorithm>
namespace prkos::sokrat {
/// Only a later opaque draw sharing this depth buffer can hide a page.
/// Leave samePass empty for a new painter pass, another camera or a stale proof.
struct GrassVisibility {
    OcclusionMask* samePass{};
    unsigned order{};
    bool visible(Bounds page, Bounds view, double scale, double nearest) const {
        if (page.right < view.left || page.left > view.right || page.bottom < view.top ||
            page.top > view.bottom)
            return false;
        if (!samePass || !order)
            return true;
        return !samePass->provenHidden({(page.left - view.left) * scale, (page.right - view.left) * scale,
                                        (page.top - view.top) * scale, (page.bottom - view.top) * scale},
                                       nearest, order);
    }
};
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
