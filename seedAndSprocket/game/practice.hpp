/// @file
/// @brief Practising a move in the running game: enemies on a switch, everything back at once, slow motion,
/// and tunings that follow a file while the game runs.
/// @details `Practice` is on with `--practice`, which also opens the mechanics room unless a level is given.
/// Its enemies hang still ahead of where the character starts, so that they are where a click has put her as
/// well, and none comes to her. Slow motion shows the same fixed steps more slowly: it changes no result.
///
/// `TuningWatch` reads a file of play tunings (play/tuningFile.hpp) again whenever it changes: Puppetworks
/// writes it from its sliders ("Settings for the game").
///
/// @code
///   Practice practice(session, foes, levelArena);
///   practice.reset();                                  // the enemies in their places
///   if (practice.key(event.key.key)) { return; }       // T, G, Backspace
///   TuningWatch watch("play-tuning.json");
///   watch.follow(tuning, SDL_GetTicksNS());            // once a frame
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"
#include "play/session.hpp"
#include "prkos/platform/sdl.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace seedAndSprocket {
class Practice {
public:
    /// @param session,foes,level Borrowed.
    Practice(play::Session& session, enemies::Enemies& foes, const arena::LevelArena& level)
        : session_(&session), foes_(&foes), level_(&level) {}
    /// @return Whether the key is one of the practice's; it is done then.
    bool key(SDL_Keycode key);
    /// @brief Every character at its start, the seeds gone, the enemies whole and in their places.
    void reset();
    /// @return The keys and how they stand, for the corner of the picture.
    std::string line() const;

private:
    void placeEnemies();
    play::Session* session_;
    enemies::Enemies* foes_;
    const arena::LevelArena* level_;
    bool five_ = false;
    int rate_ = 0;
};

class TuningWatch {
public:
    /// @param path It need not be there yet.
    explicit TuningWatch(std::filesystem::path path) : path_(std::move(path)) {}
    /// @brief Read the file when it has changed since; what is wrong with it is logged, and the tuning stays.
    /// @param now SDL_GetTicksNS(): the file is looked at four times a second.
    /// @return Whether the tuning was set anew.
    bool follow(play::SessionTuning& tuning, Uint64 now);

private:
    std::filesystem::path path_;
    std::optional<std::filesystem::file_time_type> seen_;
    Uint64 next_ = 0;
};
} // namespace seedAndSprocket
