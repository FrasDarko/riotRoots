/// @file
/// @brief A file that is read again whenever it changes, while the game runs.
/// @details So the game follows the default movement (play/defaultMovement.hpp) in every level and, with
/// `--practice` or when they are given, the play tunings (play/tuningFile.hpp) and the layered animation
/// (prkos/motion/layers/animation.hpp), which Puppetworks writes from its sliders.
///
/// @code
///   FileWatch watch("play-tuning.json", [&](const auto& path) { play::loadTuning(tuning, path); });
///   watch.follow(SDL_GetTicksNS());                    // once a frame
/// @endcode
#pragma once
#include "prkos/platform/sdl.hpp"

#include <filesystem>
#include <functional>
#include <optional>

namespace seedAndSprocket {
class FileWatch {
public:
    using Read = std::function<void(const std::filesystem::path&)>;
    /// @param path It need not be there yet.
    /// @param read Takes the file in; it throws std::exception, having changed nothing, when it is wrong.
    FileWatch(std::filesystem::path path, Read read) : path_(std::move(path)), read_(std::move(read)) {}
    /// @brief Read the file when it has changed since; what is wrong with it is logged.
    /// @param now SDL_GetTicksNS(): the file is looked at four times a second.
    /// @return Whether it was read.
    bool follow(Uint64 now);

private:
    std::filesystem::path path_;
    Read read_;
    std::optional<std::filesystem::file_time_type> seen_;
    Uint64 next_ = 0;
};
} // namespace seedAndSprocket
