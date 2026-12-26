/// @file
/// @brief Practising a move in the running game: enemies on a switch, everything back at once, slow motion,
/// and tunings that follow a file while the game runs.
/// @details `Practice` is on with `--practice`, which also opens the mechanics room unless a level is given.
/// Its enemies hang anywhere in the room she starts in, at any height, and none comes to her. T has them
/// elsewhere each time; with everything back at the start they are where they were. Slow motion shows the
/// same fixed steps more slowly: it changes no result.
///
/// `FileWatch` reads a file again whenever it changes: the play tunings (play/tuningFile.hpp) and the layered
/// animation (prkos/motion/layers/animation.hpp), which Puppetworks writes from its sliders. The game follows
/// the default movement (play/defaultMovement.hpp) like that in every level.
///
/// @code
///   Practice practice(session, foes, levelArena);
///   practice.reset();                                  // the enemies in their places
///   if (practice.key(event.key.key)) { return; }       // T, G, Backspace
///   practice.measure();                                // once a frame
///   for (const std::string& line : practice.lines()) { ... }
///   FileWatch watch("play-tuning.json", [&](const auto& path) { play::loadTuning(tuning, path); });
///   watch.follow(SDL_GetTicksNS());                    // once a frame
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"
#include "play/session.hpp"
#include "prkos/motion/layers/layerCosts.hpp"
#include "prkos/platform/sdl.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace seedAndSprocket {
class Practice {
public:
    /// @param session,foes,level Borrowed.
    Practice(play::Session& session, enemies::Enemies& foes, const arena::LevelArena& level)
        : session_(&session), foes_(&foes), level_(&level) {}
    ~Practice();
    Practice(const Practice&) = delete;
    Practice& operator=(const Practice&) = delete;
    /// @return Whether the key is one of the practice's; it is done then.
    bool key(SDL_Keycode key);
    /// @brief Every character at its start, the seeds gone, the enemies whole and in their places.
    void reset();
    /// @brief After every frame: what the layers of the first batter's pose took.
    void measure();
    /// @return For the corner of the picture: the keys and how they stand, and what each layer takes.
    std::vector<std::string> lines() const;

private:
    void placeEnemies();
    play::Session* session_;
    enemies::Enemies* foes_;
    const arena::LevelArena* level_;
    bool five_ = false;
    std::uint32_t draw_ = 1; ///< Which places the enemies have (`enemies::pollenHomesIn`).
    int rate_ = 0;
    prkos::layers::LayerCosts latest_, usual_;
};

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
