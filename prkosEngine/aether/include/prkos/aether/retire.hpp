/// @file
/// @brief Resources given up while the GPU may still use them: kept until the frames that used them are done.
/// @details When quality changes, a definition is replaced or a target is resized, the old texture or
/// buffer may still be read by commands already submitted. `RetireQueue` holds it with the last frame that
/// used it and hands it to `release` only once the renderer reports that frame complete. Borrowed inputs
/// (the game's masks, the scene's images) are never put here: Aether frees only what it created.
///
/// @code
///   prkos::aether::RetireQueue<SDL_GPUTexture*> retired;
///   retired.retire(oldTarget, frame);                          // still read by this frame's commands
///   // later, once the renderer knows frame `done` is finished on the GPU:
///   retired.collect(done, [&](SDL_GPUTexture* t) { SDL_ReleaseGPUTexture(device, t); });
///   // at shutdown, after the device is idle:
///   retired.collect(UINT64_MAX, release);
/// @endcode
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace prkos::aether {
template <class Resource> class RetireQueue {
public:
    /// @brief Give up `resource`, last used by the commands of `lastFrame`.
    void retire(Resource resource, std::uint64_t lastFrame) {
        waiting.push_back({std::move(resource), lastFrame});
    }
    /// @brief Release everything whose last frame is `completedFrame` or older, in the order retired.
    /// @return How many were released.
    template <class Release> std::size_t collect(std::uint64_t completedFrame, Release&& release) {
        std::size_t released = 0;
        std::vector<Entry> kept;
        kept.reserve(waiting.size());
        for (Entry& e : waiting) {
            if (e.lastFrame <= completedFrame) {
                release(std::move(e.resource));
                ++released;
            } else {
                kept.push_back(std::move(e));
            }
        }
        waiting = std::move(kept);
        return released;
    }
    std::size_t size() const {
        return waiting.size();
    }

private:
    struct Entry {
        Resource resource;
        std::uint64_t lastFrame = 0;
    };
    std::vector<Entry> waiting;
};
} // namespace prkos::aether
