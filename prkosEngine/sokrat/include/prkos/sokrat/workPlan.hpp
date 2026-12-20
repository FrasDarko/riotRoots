/// @file
/// @brief In which order workers should make what a moving view needs.
/// @details Every job says from when to when it is of use and how long it takes. The plan puts what is needed
/// first first, works out when each would be ready on the workers there are, and leaves out what would be
/// ready only after its use is over: a view that falls past a place faster than it can be painted gains
/// nothing from painting it. Jobs of lesser use get a fixed share of the places, so that a view that never
/// rests does not starve them.
///
/// @code
///   using namespace prkos::sokrat;
///   std::vector<Job> jobs{{.use = Use::View, .needed = .2, .until = .4, .cost = .06, .id = 1}};
///   WorkPlan plan;
///   planWork(jobs, freeIn, plan);                 // freeIn: when each worker is free, seconds from now
///   for (const Planned& p : plan.order) { queue(p.id); }        // p.late(): ready after it is needed
/// @endcode
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace prkos::sokrat {
/// @brief What something is made for, the most important first.
enum class Use : std::uint8_t {
    Base,   ///< Everything else rests on it: before all others, whenever it is needed.
    View,   ///< Seen, now or soon.
    Caster, ///< Not seen itself: it shadows what is.
    Around  ///< The view does not move there: in case it turns. Made when nothing else is to do.
};
/// @brief Something to make.
struct Job {
    Use use = Use::View;
    double needed{}; ///< Seconds from now; 0 or less: now.
    double until{};  ///< When its use is over, seconds from now; infinite: not foreseen.
    double cost{};   ///< Seconds one worker takes.
    double tie{};    ///< Decides between jobs needed at the same time: the smaller first.
    std::uint32_t id{};
};
/// @brief A job in its place.
struct Planned {
    std::uint32_t id{};
    double ready{}; ///< When it will be made, by the costs given, seconds from now.
    double needed{};
    /// @return By how many seconds it will be late; negative: so long before.
    double lateness() const {
        return ready - (needed > 0 ? needed : 0);
    }
};
/// @brief What planWork() decides.
struct WorkPlan {
    std::vector<Planned> order;
    std::size_t hopeless{}; ///< Jobs left out: ready only after their use.

private:
    std::vector<Job> first, second, last; ///< Kept between calls.
    std::vector<double> free;
    friend void planWork(std::span<const Job>, std::span<const double>, WorkPlan&);
};
/// One place in so many goes to a caster while there are any, the others to the view.
inline constexpr std::size_t casterEvery = 5;
/// @brief Order jobs for workers that are free after `freeIn` seconds each.
/// @param out Replaced. The same jobs give the same order, whatever order they come in (the smaller id first
/// where nothing else decides).
void planWork(std::span<const Job> jobs, std::span<const double> freeIn, WorkPlan& out);
} // namespace prkos::sokrat
