/// @file
/// @brief Counts what a test program allocates. Include it in one source file of the program: it replaces the
/// global operator new.
/// @code
///   const auto before = prkos::testing::allocations();
///   work();
///   require(prkos::testing::allocations() == before, "work allocates nothing");
/// @endcode
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>

namespace prkos::testing {
inline std::atomic<std::size_t> allocated{};
inline std::size_t allocations() {
    return allocated.load(std::memory_order_relaxed);
}
} // namespace prkos::testing

// Not inlined: a compiler that sees only one half of a pair opened up takes free() for the wrong end of new.
[[gnu::noinline]] void* operator new(std::size_t size) {
    prkos::testing::allocated.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size)) {
        return p;
    }
    throw std::bad_alloc();
}
[[gnu::noinline]] void operator delete(void* p) noexcept {
    std::free(p);
}
[[gnu::noinline]] void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
