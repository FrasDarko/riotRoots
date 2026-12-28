/// @file
/// @brief How play stood after every frame (`--play-log`), to compare two runs.
///
/// @code
///   PlayLog log;
///   log.add(session);              // after every frame of play
///   log.pose(cast.instances());    // once the characters are posed for the picture
///   log.save("play.csv");
/// @endcode
#pragma once
#include "play/session.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace seedAndSprocket {
class PlayLog {
public:
    void add(const play::Session& session);
    /// @brief Note where every joint of every model stands, whether the view shows it or not. Nothing
    /// happens before the first `add`.
    void pose(std::span<const prkos::paint::ModelInstance> instances);
    /// @brief One line for each frame. That it cannot be written is logged.
    void save(const std::filesystem::path& file) const;

private:
    struct Mark {
        std::uint64_t fixedSteps{}, digest{}; ///< play::digestOf, of this frame and all before it.
        std::size_t events{};                 ///< How many things happened in this frame,
        std::uint64_t happened{};             ///< and a digest of them.
        std::uint64_t poses{};
    };
    std::vector<Mark> marks_;
};
} // namespace seedAndSprocket
