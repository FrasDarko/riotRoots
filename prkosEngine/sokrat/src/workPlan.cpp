#include "prkos/sokrat/workPlan.hpp"

#include <algorithm>
#include <functional>
#include <tuple>

namespace prkos::sokrat {
void planWork(std::span<const Job> jobs, std::span<const double> freeIn, WorkPlan& out) {
    out.order.clear();
    out.hopeless = 0;
    out.first.clear();
    out.second.clear();
    out.last.clear();
    for (const Job& job : jobs) {
        (job.use == Use::Caster ? out.second : job.use == Use::Around ? out.last : out.first).push_back(job);
    }
    const auto sooner = [](const Job& a, const Job& b) {
        const auto key = [](const Job& j) {
            return std::tuple(j.use != Use::Base, std::max(j.needed, 0.), j.tie, j.id);
        };
        return key(a) < key(b);
    };
    std::ranges::sort(out.first, sooner);
    std::ranges::sort(out.second, sooner);
    std::ranges::sort(out.last, sooner);

    out.free.assign(freeIn.begin(), freeIn.end());
    if (out.free.empty()) {
        out.free.push_back(0);
    }
    std::ranges::make_heap(out.free, std::greater<>()); // the worker free first on top
    const auto place = [&out](const Job& job) {
        const double ready = out.free.front() + job.cost;
        if (job.use != Use::Base && ready >= job.until) {
            out.hopeless++;
            return false;
        }
        std::ranges::pop_heap(out.free, std::greater<>());
        out.free.back() = ready;
        std::ranges::push_heap(out.free, std::greater<>());
        out.order.push_back({job.id, ready, job.needed});
        return true;
    };
    auto first = out.first.cbegin(), second = out.second.cbegin();
    std::size_t sinceCaster = 0;
    while (first != out.first.cend() || second != out.second.cend()) {
        const bool base = first != out.first.cend() && first->use == Use::Base;
        if (second != out.second.cend() && !base &&
            (first == out.first.cend() || sinceCaster + 1 >= casterEvery)) {
            sinceCaster = place(*second++) ? 0 : sinceCaster;
        } else {
            sinceCaster += place(*first++) && !base;
        }
    }
    for (const Job& job : out.last) {
        place(job);
    }
}
} // namespace prkos::sokrat
