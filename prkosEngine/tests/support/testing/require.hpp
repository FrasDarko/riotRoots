/// @file
/// @brief How a test says that something has to be so: one that ends at the first failure, one that counts.
/// @details Every test program of the repository has `prkos::testing` and may include this file.
///
/// @code
///   using prkos::testing::require;                       // throws; main() prints what and returns 1
///   require(level.rooms().size() == 3, "three rooms");
///
///   prkos::testing::Count require;                       // goes on, for tests with many cases
///   require(orb.alive, "the orb is still there");
///   return require.failed ? 1 : 0;
/// @endcode
#pragma once
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

namespace prkos::testing {
/// @throws std::runtime_error with `what` unless `ok`.
inline void require(bool ok, std::string_view what) {
    if (!ok) {
        throw std::runtime_error(std::string(what));
    }
}

/// @brief Counts what is asked of it and prints the first failures.
struct Count {
    static constexpr int printed = 25; ///< So many are told, to keep a log readable.
    int checks = 0, failed = 0;

    void operator()(bool ok, std::string_view what) {
        ++checks;
        if (!ok && ++failed <= printed) {
            std::fprintf(stderr, "FAILED %.*s\n", static_cast<int>(what.size()), what.data());
        }
    }
};
} // namespace prkos::testing
