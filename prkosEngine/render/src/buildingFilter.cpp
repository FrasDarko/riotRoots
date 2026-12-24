#include "buildingFilter.hpp"
#include <algorithm>
#include <cmath>
namespace prkos::paint {
bool BuildingFilter::filter(std::span<const BuildingVertex> vertices, const BuildingView& view,
                            std::span<const Run> runs, OcclusionWork& stats) {
    static_assert(2 * (sizeof(BuildingFilter) + 256) < 4 * 1024 * 1024);
    if (ready && priorView == view && runs.size() == priorCount &&
        std::equal(runs.begin(), runs.end(), prior.begin())) {
        ++stats.hits;
        stats.candidates += cached.candidates;
        stats.hidden += cached.hidden;
        stats.overflow += cached.overflow;
        return cached.hidden > 0;
    }
    const auto previousOverflow = stats.overflow;
    ready = false;
    if (runs.size() > maxCandidates || !mask.clear(view.width, view.height, view.columns)) {
        ++stats.overflow;
        return false;
    }
    const auto& c = view.camera;
    auto x = [&](float v) { return ((double(v) - c[0]) * c[2] + 1) * .5 * view.width; };
    auto y = [&](float v) { return (1 - (double(v) - c[1]) * c[3]) * .5 * view.height; };
    // building.vert has constant W. Limit operands to 16 times the Z span so that rounding
    // of multiply/add/subtract and interpolation fits well inside two quantization steps.
    auto z = [&](float value) {
        return (double(view.front) + double(value) * view.units - view.low) * view.inverseSpan;
    };
    if (!(view.units > 0 && view.units < 512 && std::abs(view.front) < 65536 && std::abs(view.low) < 65536 &&
          view.inverseSpan == 1.f / 8192 && c[2] > 0 && c[3] < 0)) {
        return false;
    }
    constexpr double error = 2. / 65534;
    unsigned count = 0;
    for (const auto& run : runs) {
        auto it = std::lower_bound(spans.begin(), spans.begin() + used, run.first,
                                   [](const auto& a, auto b) { return a.first < b; });
        for (; it != spans.begin() + used && it->first < run.first + run.count; ++it) {
            if (count == maxCandidates) {
                ++stats.overflow;
                break;
            }
            indices[count++] = unsigned(it - spans.begin());
        }
        if (count == maxCandidates) {
            break;
        }
    }
    stats.candidates += count;
    unsigned chosen = 0;
    const auto before = stats.hidden;
    std::fill_n(pinned.begin(), count, false);
    for (unsigned i = count; i > 0 && chosen < 256 && mask.visits() < mask.limit;) {
        --i;
        const auto& r = spans[indices[i]];
        sokrat::OcclusionMask::Triangle t;
        double farDepth = 0;
        bool valid = true;
        for (unsigned j = 0; j < 3; ++j) {
            const auto& v = vertices[r.proxy + j];
            t[j] = {x(v.x), y(v.y)};
            const auto depth = z(v.depthM);
            if (!(depth >= error && depth <= 1 - error)) {
                valid = false;
                break;
            }
            farDepth = std::max(farDepth, depth);
        }
        // A tiny proxy cannot conceal a box including its two padding cells.
        // Leave such ranges eligible for rejection behind the larger faces.
        if (valid && std::abs((t[1].x - t[0].x) * (t[2].y - t[0].y) - (t[2].x - t[0].x) * (t[1].y - t[0].y)) >
                         18 * std::pow(double(view.width) / view.columns, 2)) {
            const auto old = mask.visits();
            mask.cover(t, farDepth + error, r.first + 1);
            if (mask.visits() > old) {
                pinned[i] = true;
                ++chosen;
            }
        }
    }
    retained = 0;
    unsigned i = 0;
    for (const auto& run : runs) {
        auto start = run.first;
        const auto end = start + run.count;
        for (; i < count && spans[indices[i]].first < end; ++i) {
            const auto& r = spans[indices[i]];
            if (pinned[i]) {
                continue;
            }
            const Bounds box{x(r.left), x(r.right), y(r.top), y(r.bottom)};
            // A later opaque fragment with smaller depth passes whenever the earlier one
            // would pass the immutable rock depth. Neither writes depth, so no side effects.
            if (mask.provenHidden(box, z(r.closest) - error, r.first + 1)) {
                if (start < r.first) {
                    output[retained++] = {start, r.first - start};
                }
                start = r.first + r.count;
                ++stats.hidden;
            }
        }
        if (start < end) {
            output[retained++] = {start, end - start};
        }
    }
    stats.cellTests += mask.visits();
    stats.overflow += mask.visits() >= mask.limit;
    priorView = view;
    priorCount = runs.size();
    std::copy(runs.begin(), runs.end(), prior.begin());
    cached.candidates = count;
    cached.hidden = stats.hidden - before;
    cached.overflow = stats.overflow - previousOverflow;
    ready = true;
    return cached.hidden > 0;
}
} // namespace prkos::paint
