#include "prkos/rhizome/trail.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::rhizome {
namespace {
/// Straight pieces are not joined into longer ones than this, metres: a box round a page stays small.
constexpr double longestM = .5;
} // namespace

Trail::Trail(std::size_t capacity) : capacity_(capacity) {
    points_.reserve(capacity);
    pages_.reserve(capacity / (TrailPage::capacity / 2) + 64);
}
void Trail::clear() {
    points_.clear();
    pages_.clear();
    ++revision_;
}
bool Trail::fits(std::size_t points) const {
    // A page may begin on the way, and with it a point be repeated.
    return points_.size() + points + points / TrailPage::capacity + 2 <= capacity_ &&
           pages_.size() + 2 < pages_.capacity();
}
void Trail::cover(TrailPage& page, const Point3& at) {
    page.low = {std::min(page.low.x, at.x), std::min(page.low.y, at.y), std::min(page.low.z, at.z)};
    page.high = {std::max(page.high.x, at.x), std::max(page.high.y, at.y), std::max(page.high.z, at.z)};
}
TrailPage& Trail::open(Instance owner) {
    TrailPage page;
    page.owner = owner;
    page.first = std::uint32_t(points_.size());
    page.low = {1e30f, 1e30f, 1e30f};
    page.high = {-1e30f, -1e30f, -1e30f};
    pages_.push_back(page);
    return pages_.back();
}
void Trail::append(Instance owner, std::span<const TrailPoint> points, bool straight) {
    if (points.empty()) {
        return;
    }
    ++revision_;
    const bool goesOn = !pages_.empty() && pages_.back().owner == owner;
    if (!goesOn) {
        open(owner);
    }
    for (std::size_t k = goesOn ? 1 : 0; k < points.size(); ++k) {
        auto* page = &pages_.back();
        const auto& next = points[k];
        if (straight && page->count >= 2) {
            auto& last = points_.back();
            const auto& before = points_[points_.size() - 2];
            const auto a = last.at.wide() - before.at.wide(), b = next.at.wide() - last.at.wide();
            const double la = length(a), lb = length(b);
            if (last.patch == next.patch && before.patch == next.patch && la + lb < longestM &&
                dot(a, b) > (1 - 2e-8) * la * lb) {
                last = next;
                cover(*page, next.at);
                page->revision = revision_;
                continue;
            }
        }
        if (page->count == TrailPage::capacity) {
            const auto last = points_.back();
            page = &open(owner);
            points_.push_back(last);
            page->count = 1;
            cover(*page, last.at);
        }
        points_.push_back(next);
        ++page->count;
        cover(*page, next.at);
        page->revision = revision_;
    }
}
void Trail::rehome(Instance from, Instance to, std::span<const TrailPoint> points) {
    ++revision_;
    std::ranges::copy(points, points_.begin());
    for (auto& page : pages_) {
        if (!(page.owner == from)) {
            continue;
        }
        page.owner = to;
        page.revision = revision_;
        for (const auto& point : pointsOf(page)) {
            cover(page, point.at);
        }
    }
}
TrailPoint Trail::at(double alongM, std::uint32_t* page) const {
    if (points_.empty()) {
        return {};
    }
    const auto after =
        std::ranges::lower_bound(points_, float(alongM), {}, [](const TrailPoint& p) { return p.alongM; });
    const auto k = std::min(std::size_t(after - points_.begin()), points_.size() - 1);
    std::uint32_t in = 0;
    while (in + 1 < pages_.size() && pages_[in].first + pages_[in].count <= k) {
        ++in;
    }
    if (page != nullptr) {
        *page = in;
    }
    if (k == pages_[in].first) {
        return points_[k];
    }
    const auto &a = points_[k - 1], &b = points_[k];
    const double t = std::clamp((alongM - a.alongM) / std::max(double(b.alongM) - a.alongM, 1e-9), 0., 1.);
    TrailPoint out = b;
    out.at = Point3::of(math::lerp(a.at.wide(), b.at.wide(), t));
    out.normal = Point3::of(math::normalized(math::lerp(a.normal.wide(), b.normal.wide(), t)));
    out.alongM = float(alongM);
    return out;
}
} // namespace prkos::rhizome
