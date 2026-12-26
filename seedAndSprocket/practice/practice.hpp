/// @file
/// @brief Practising a move in the running game: as many enemies as one likes, everything back at once, slow
/// motion, and how a swing aims, to see and to change.
/// @details `Practice` is on with `--practice`, which also opens the mechanics room unless a level is given.
/// Its enemies hang anywhere in the room she starts in, at any height, and none comes to her. There can be as
/// many as one likes: more of them join those that hang there, closer together when the room is full. `Few`
/// has one or five, elsewhere each time; with everything back at the start all are where they were. Slow
/// motion shows the same fixed steps more slowly: it changes no result.
///
/// The aim's picture (game/aimDrawing.hpp) shows by which angles and distances a swing aims. While it is on,
/// the corner has buttons that change them in the running game, and one that writes them to the file the game
/// reads.
///
/// Headless: the pictures (game/aimDrawing.hpp, game/cornerDrawing.hpp) and the keys are the game's.
///
/// @code
///   Practice practice(session, foes, levelArena.arena(), tuning, "play-tuning.json");
///   practice.reset();                                  // the enemies in their places
///   practice.act(Practice::Act::More);                 // a key
///   practice.measure();                                // once a frame
///   corner.place(practice.rows());                     // the same as buttons (view/cornerPanel.hpp)
///   if (practice.showsAim()) { drawAim(renderer, session.aimPictureOf(0), onScreen); }
/// @endcode
#pragma once
#include "enemies/enemies.hpp"
#include "play/session.hpp"
#include "prkos/motion/layers/layerCosts.hpp"
#include "view/cornerPanel.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace seedAndSprocket {
class Practice {
public:
    /// @param session,foes,arena Borrowed. @param tuning Borrowed: the session's own, which the buttons
    /// change.
    /// @param file Where "save" writes it.
    Practice(play::Session& session, enemies::Enemies& foes, const play::Arena& arena,
             play::SessionTuning& tuning, std::filesystem::path file)
        : session_(&session), foes_(&foes), arena_(&arena), tuning_(&tuning), file_(std::move(file)) {}
    ~Practice();
    Practice(const Practice&) = delete;
    Practice& operator=(const Practice&) = delete;
    /// What a key or a button does.
    enum class Act {
        More,   ///< One enemy more.
        Few,    ///< One enemy or five, elsewhere in the room.
        Aim,    ///< The aim's picture on or off.
        Slower, ///< The next of the speeds.
        Reset,  ///< `reset`.
    };
    void act(Act act);
    /// @brief Every character at its start, the seeds gone, the enemies whole and in their places.
    void reset();
    /// @brief After every frame: what the layers of the first batter's pose took.
    void measure();
    /// @brief So many enemies more, each somewhere in the room.
    void add(int count);
    /// @return Whether the aim's picture is on.
    bool showsAim() const {
        return aim_;
    }
    /// @return For the corner of the picture: every key as a button and how it stands, then the aim's numbers
    /// while its picture is on, else what each layer takes. The buttons hold on to this object.
    std::vector<CornerRow> rows();

private:
    void placeEnemies();
    void few();
    void slower();
    void aimRows(std::vector<CornerRow>& rows);
    void save();
    play::Session* session_;
    enemies::Enemies* foes_;
    const play::Arena* arena_;
    play::SessionTuning* tuning_;
    std::filesystem::path file_;
    int count_ = 1; ///< Of the enemies.
    bool aim_ = false;
    std::optional<play::SwingSettings> before_; ///< The swing's numbers before the first change here,
    std::optional<play::SwingSettings> saved_;  ///< and those last written,
    std::string failed_;                        ///< or why they could not be.
    std::uint32_t draw_ = 1;                    ///< Which places the enemies have (`enemies::pollenHomesIn`).
    int rate_ = 0;
    prkos::layers::LayerCosts latest_, usual_;
};
} // namespace seedAndSprocket
