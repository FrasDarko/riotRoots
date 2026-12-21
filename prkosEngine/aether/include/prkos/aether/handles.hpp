/// @file
/// @brief Handles that cannot reach a slot after what they named is gone.
/// @details A handle is a slot index and the generation the slot had when it was filled. Erasing a value
/// raises the slot's generation, so an old handle no longer matches even when a new value takes the same
/// slot: it reads nothing, changes nothing and erases nothing. Erasing twice is a no-op that says so.
///
/// @code
///   using namespace prkos::aether;
///   SlotPool<int> pool;
///   Handle a = pool.insert(1);
///   pool.erase(a);                      // true
///   Handle b = pool.insert(2);          // reuses a's slot with a new generation
///   bool gone = pool.get(a) == nullptr; // true: a cannot touch b
///   bool again = pool.erase(a);         // false: nothing to do, nothing freed twice
/// @endcode
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace prkos::aether {
/// @brief A reference into a SlotPool. The default handle names nothing.
struct Handle {
    std::uint32_t index = ~std::uint32_t{0};
    std::uint32_t generation = 0;
    explicit operator bool() const {
        return index != ~std::uint32_t{0};
    }
    bool operator==(const Handle&) const = default;
};

/// @brief Values in reusable slots, reached through generation-checked handles.
/// @note Not thread-safe: one owner thread mutates it (Aether's frame thread).
template <class T> class SlotPool {
public:
    /// @brief Put a value into a free slot, or a new one. @return Its handle.
    Handle insert(T value) {
        std::uint32_t index;
        if (!free.empty()) {
            index = free.back();
            free.pop_back();
        } else {
            index = std::uint32_t(slots.size());
            slots.emplace_back();
        }
        Slot& slot = slots[index];
        slot.value.emplace(std::move(value));
        count++;
        return {index, slot.generation};
    }
    /// @return The value, or null when the handle is empty, stale or erased.
    T* get(Handle h) {
        return h.index < slots.size() && slots[h.index].generation == h.generation && slots[h.index].value
                   ? &*slots[h.index].value
                   : nullptr;
    }
    const T* get(Handle h) const {
        return h.index < slots.size() && slots[h.index].generation == h.generation && slots[h.index].value
                   ? &*slots[h.index].value
                   : nullptr;
    }
    /// @brief Remove the value. @return False, changing nothing, when the handle no longer names a value.
    bool erase(Handle h) {
        if (!get(h)) {
            return false;
        }
        Slot& slot = slots[h.index];
        slot.value.reset();
        slot.generation++; // every older handle stops matching here
        free.push_back(h.index);
        count--;
        return true;
    }
    /// @brief Call `f(handle, value)` for every value, in slot order. `f` must not insert or erase.
    template <class F> void forEach(F&& f) {
        for (std::uint32_t i = 0; i < slots.size(); i++) {
            if (slots[i].value) {
                f(Handle{i, slots[i].generation}, *slots[i].value);
            }
        }
    }
    /// @return Handles of all values, in slot order: iterate over these when the loop erases.
    std::vector<Handle> handles() const {
        std::vector<Handle> all;
        all.reserve(count);
        for (std::uint32_t i = 0; i < slots.size(); i++) {
            if (slots[i].value) {
                all.push_back({i, slots[i].generation});
            }
        }
        return all;
    }
    std::size_t size() const {
        return count;
    }
    /// @brief Make room for `n` values. While no more than `n` are held, inserting never moves a value, so
    /// pointers from `get` stay valid across inserts.
    void reserve(std::size_t n) {
        slots.reserve(n);
        free.reserve(n);
    }
    /// @brief Remove every value. Every handle given out so far becomes stale.
    void clear() {
        for (std::uint32_t i = 0; i < slots.size(); i++) {
            if (slots[i].value) {
                erase({i, slots[i].generation});
            }
        }
    }

private:
    struct Slot {
        std::optional<T> value;
        std::uint32_t generation = 1; // 1, so that a default-constructed handle with index 0 never matches
    };
    std::vector<Slot> slots;
    std::vector<std::uint32_t> free;
    std::size_t count = 0;
};
} // namespace prkos::aether
