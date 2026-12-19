/// @file
/// @brief Loops of the generators spread over several threads.
/// @details For a loop whose every index writes only what belongs to it and reads nothing another index
/// writes: its result is then the same on any number of threads (DETERMINISM.md, rule 12). Each range of
/// indices runs on one thread, in order, so a range may keep scratch buffers of its own.
///
/// @code
///   parallelRanges(nx, 16, [&](int begin, int end) {
///       Probe probe;                          // scratch of this range
///       for (int i = begin; i < end; i++) {
///           column[i] = classify(probe, i);   // writes only its own column
///       }
///   });
/// @endcode
#pragma once
#include <algorithm>
#include <atomic>
#include <exception>
#include <thread>
#include <vector>

namespace prkos::terrain {
/// @brief Run `work(begin, end)` over [0, count) in ranges of `grain` indices, on up to as many threads
/// as the machine has, or on at most `threads` when that is given; rethrow the first exception a range
/// threw.
template <class Work> void parallelRanges(int count, int grain, const Work& work, int threads = 0) {
    if (count <= 0) {
        return;
    }
    grain = std::max(1, grain);
    const int ranges = (count + grain - 1) / grain;
    const int most =
        threads > 0 ? threads : static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    const int used = std::min(ranges, most);
    if (used <= 1) {
        work(0, count);
        return;
    }
    std::atomic<int> next{0};
    std::exception_ptr failure;
    std::atomic_flag failed;
    {
        std::vector<std::jthread> pool;
        pool.reserve(static_cast<std::size_t>(used));
        for (int t = 0; t < used; t++) {
            pool.emplace_back([&] {
                for (int r = next++; r < ranges; r = next++) {
                    try {
                        work(r * grain, std::min(count, (r + 1) * grain));
                    } catch (...) {
                        if (!failed.test_and_set()) {
                            failure = std::current_exception();
                        }
                    }
                }
            });
        }
    }
    if (failure) {
        std::rethrow_exception(failure);
    }
}
} // namespace prkos::terrain
