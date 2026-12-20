/// @file
/// @brief Measured values of a run: kept one by one up to a limit, for honest percentiles.
/// @details A percentile of averages hides the frames that matter, so every value is kept. The store is
/// bounded: what comes after it is full is counted as dropped, never silently lost.
///
/// @code
///   prkos::sokrat::Samples frames(20000);
///   frames.add(milliseconds);                                  // every frame; no allocation once reserved
///   log("p99 %.2f ms, %.1f %% over 16.7 ms, %zu dropped", frames.percentile(.99),
///       100 * frames.shareAbove(16.7), frames.dropped());
/// @endcode
#pragma once
#include <cstddef>
#include <vector>

namespace prkos::sokrat {
/// @brief A bounded list of measured values.
class Samples {
public:
    Samples() = default;
    /// @param limit At most so many values are kept; the room is taken with the first.
    explicit Samples(std::size_t limit) : most(limit) {}
    void add(double value);
    void clear();
    std::size_t count() const {
        return values.size();
    }
    /// @return How many values came after the store was full.
    std::size_t dropped() const {
        return lost;
    }
    /// @return The value that `share` (0..1) of them do not exceed (the nearest rank below); 0 without any.
    double percentile(double share) const;
    /// @return The largest; 0 without any.
    double largest() const;
    double sum() const;
    /// @return The share of the values above `limit`, 0..1; 0 without any.
    double shareAbove(double limit) const;

private:
    std::size_t most = 8192;
    std::size_t lost = 0;
    std::vector<double> values;
};
} // namespace prkos::sokrat
