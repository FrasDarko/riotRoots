#include "prkos/runtime/grassSurface.hpp"
#include "prkos/geometry/perspective.hpp"
#include <algorithm>
#include <cmath>
namespace prkos::paint {
std::vector<Path> grassWalks(const BuiltGround& ground) {
    std::vector<Path> rock(ground.walks.begin(), ground.walks.begin() + ground.rockWalkCount);
    std::ranges::sort(rock, {}, [](const Path& p) { return p.points.front().x; });
    std::vector<Path> result;
    for (auto& path : rock) {
        auto first = path.points.front();
        auto it = std::ranges::find_if(result, [&](auto& walk) {
            auto last = walk.points.back();
            return std::abs(last.x - first.x) < .0001 && std::abs(last.y - first.y) < .125;
        });
        if (it == result.end()) {
            result.push_back(std::move(path));
        } else {
            it->points.insert(it->points.end(), path.points.begin() + 1, path.points.end());
        }
    }
    result.insert(result.end(), ground.walks.begin() + ground.rockWalkCount, ground.walks.end());
    return result;
}
void reserveClearings(grass::Patch& p, std::span<const Bounds> bounds) {
    for (auto& box : bounds) {
        for (size_t j = 1; j < p.surface.line.size(); ++j) {
            auto a = p.surface.line[j - 1], b = p.surface.line[j];
            if (a.x >= box.right || b.x <= box.left || std::min(a.y, b.y) > box.bottom ||
                std::max(a.y, b.y) < box.top) {
                continue;
            }
            p.bed.gaps.push_back({std::max(a.arc, p.surface.arcAt(box.left)),
                                  std::min(b.arc, p.surface.arcAt(box.right)), 0, 256});
        }
    }
}
grass::Surface grassSurface(const Path& path, double left, double right) {
    grass::Surface result;
    result.halfSpan = walkFrontM;
    for (size_t i = 1; i < path.points.size(); ++i) {
        auto a = path.points[i - 1], b = path.points[i];
        double lo = std::max(left, a.x), hi = std::min(right, b.x);
        if (hi <= lo) {
            continue;
        }
        auto add = [&](double x) {
            result.line.push_back({x, std::lerp(a.y, b.y, (x - a.x) / (b.x - a.x))});
        };
        if (result.line.empty()) {
            add(lo);
        }
        add(hi);
    }
    if (result.line.size() > 1) {
        result.measure();
    }
    return result;
}
} // namespace prkos::paint
