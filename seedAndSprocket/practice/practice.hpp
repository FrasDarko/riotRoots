/// @file
/// @brief Practising a move in the running game: as many enemies as one likes, everything back at once, slow
/// motion, how a swing aims, and the numbers of the strike and of what it sends off, to change.
/// @details `Practice` is on with `--practice`, which also opens the mechanics room unless a level is given.
/// Its enemies hang anywhere in a room, at any height, and none comes to her. A level whose rooms say how
/// many live in them (`enemies::Room::most`) has them all full at the start, any other one in the room she
/// starts in. There can be as many as one likes: more of them join those that hang there, closer together
/// when the room is full. `Few` has one or five in her room alone, elsewhere each time, or all rooms full
/// again; with everything back at the start all are where they were. They divide as in the game, up to the
/// most in a room, unless a slider stops it. Slow motion shows the same fixed steps more slowly: it changes
/// no result.
///
/// The aim's picture (game/aimDrawing.hpp) shows by which angles and distances a swing aims. Sliders along
/// the bottom of the picture change those, the strike's times and zone, how fast a struck enemy flies off
/// and comes back from a wall, and how enemies divide; they act at once. "Orbs per room" is the number of the
/// room she is in, which is filled anew with so many; where the level gives the room none, it is the one for
/// all such rooms. A button of the corner undoes what they did, another writes it to the file the game reads,
/// but for the numbers the level gives its rooms: those are the level's, and set in Foundry.
///
/// Headless: the pictures (game/aimDrawing.hpp, game/cornerDrawing.hpp, game/sliderDrawing.hpp) and the keys
/// are the game's.
///
/// @code
///   Practice practice(session, foes, levelArena.arena(), tuning, "play-tuning.json");
///   practice.reset();                                  // the enemies in their places
///   practice.act(Practice::Act::More);                 // a key
///   corner.place(practice.rows());                     // the same as buttons (view/cornerPanel.hpp)
///   panel.place(practice.sliders(), 1920, 1080);       // the numbers (view/sliderPanel.hpp)
///   if (practice.showsAim()) { drawAim(renderer, session.aimPictureOf(0), onScreen); }
/// @endcode
#pragma once
#include "enemies/enemies.hpp"
#include "play/session.hpp"
#include "view/cornerPanel.hpp"
#include "view/sliderPanel.hpp"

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
        : session_(&session), foes_(&foes), arena_(&arena), tuning_(&tuning), file_(std::move(file)),
          full_(roomsHaveNumbers()), count_(full_ ? 0 : 1) {
        for (const enemies::Room& room : foes.rooms()) {
            levels_.push_back(room.most);
        }
    }
    Practice(const Practice&) = delete;
    Practice& operator=(const Practice&) = delete;
    /// What a key or a button does.
    enum class Act {
        More,    ///< One enemy more.
        Few,     ///< One enemy or five, elsewhere in the room; then all rooms full, where they have numbers.
        Aim,     ///< The aim's picture on or off.
        Sliders, ///< The sliders on or off.
        Slower,  ///< The next of the speeds.
        Reset,   ///< `reset`.
    };
    void act(Act act);
    /// @brief Every character at its start, the seeds gone, the enemies whole and in their places.
    void reset();
    /// @brief So many enemies more, each somewhere in the room.
    void add(int count);
    /// @return Whether the aim's picture is on.
    bool showsAim() const {
        return aim_;
    }
    /// @return For the corner of the picture: every key as a button and how it stands. The buttons hold on to
    /// this object, and so do the sliders.
    std::vector<CornerRow> rows();
    /// @return The numbers of the strike, of the flight it sends an enemy on and of how they divide; none
    /// while they are off.
    std::vector<PanelSlider> sliders();

private:
    /// What the sliders change.
    struct Numbers {
        play::SwingSettings swing;
        play::FlightTuning flight;
        play::DivisionTuning division;
        bool operator==(const Numbers&) const = default;
    };
    Numbers now() const {
        return {tuning_->batter.swingSettings, tuning_->flight, tuning_->division};
    }
    bool roomsHaveNumbers() const;
    /// @return The room she starts in, or what is about her there.
    enemies::Room herRoom() const;
    /// @return The number of the room she is in now, where the level gives it one of its own; else -1.
    int numberedRoom() const;
    /// @brief The room holds so many from now on, and has them where all are full.
    void setMost(int room, std::optional<int> most);
    void placeEnemies();
    void addToHers(int count);
    void few();
    void slower();
    void undo();
    void save();
    play::Session* session_;
    enemies::Enemies* foes_;
    const play::Arena* arena_;
    play::SessionTuning* tuning_;
    std::filesystem::path file_;
    bool full_;      ///< Every room has as many as its number says,
    int count_;      ///< and her own so many more, placed one by one. They multiply by themselves.
    int places_ = 0; ///< Of her room, in use already (`enemies::pollenHomesIn` gives them in an order).
    bool aim_ = false, sliders_ = true;
    std::vector<std::optional<int>> levels_; ///< How many the level says each room holds.
    std::optional<Numbers> before_;          ///< The numbers before the first change here,
    std::optional<Numbers> saved_;           ///< and those last written,
    std::string failed_;                     ///< or why they could not be.
    std::uint32_t draw_ = 1;                 ///< Which places the enemies have (`enemies::pollenHomesIn`).
    int rate_ = 0;
};
} // namespace seedAndSprocket
