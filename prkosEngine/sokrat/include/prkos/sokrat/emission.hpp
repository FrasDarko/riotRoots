/// @file
/// @brief One fixed tick's shared allowance of optional births. Essential births never spend it.
/// @code
/// prkos::sokrat::EmissionBudget budget;
/// auto decision=budget.request(tick, demand, priority, mayThin, 32);
/// @endcode
#pragma once
#include <algorithm>
#include <cstdint>
namespace prkos::sokrat {
struct Grant {
    enum class Reason { Within, Limited, Protected } reason;
    int births;
};
/// Uses the simulation owner's deterministic request order. Unused allowance expires at the tick boundary.
class EmissionBudget {
    std::uint64_t current{};
    int spent{};

public:
    Grant request(std::uint64_t tick, int count, int priority, bool mayThin, int limit) {
        if (tick != current) {
            current = tick;
            spent = 0;
        }
        if (!mayThin || priority == 0) {
            return {Grant::Reason::Protected, count};
        }
        int allowed = std::min(count, std::max(0, limit - spent));
        spent += allowed;
        return {allowed < count ? Grant::Reason::Limited : Grant::Reason::Within, allowed};
    }
};
} // namespace prkos::sokrat
