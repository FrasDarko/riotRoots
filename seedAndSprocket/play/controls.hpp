/// @file
/// @brief The play library's controls: its actions, their default bindings, and which control source
/// drives which character.
/// @details Nothing in the library reads a key. A **control source** is one `prkos::input::Controls`
/// (a keyboard, a gamepad, a recording, a script, a program): the session is given each source's
/// `ActionFrame` every frame. `ControlAssignment` says which characters each source owns and which one
/// of them it drives now (the prototype's `setCtl`, Tab): a character is driven by at most one source,
/// so no player ever controls another's character, and any number of sources and characters may play.
/// `ControlReader` turns a source's frame into what a character is asked (`CharacterButtons`), with the
/// prototype's key rules: a jump's press counts only when it was up before. Up jumps with the Crawler; with
/// a batter up and down aim the swing. Down also skips or releases a ledge catch.
///
/// The prototype's keys are the keyboard defaults (`keyboardBindings`): A / D or the arrows to move, W / S or
/// the arrows to aim, Z, K, Space to jump (the Crawler: W and the up arrow too), Space also lets the Crawler
/// go, Shift walks, C the aerial, J or X the swing, B the Crawler's throw, R respawns, Tab switches.
///
/// @code
///   using namespace seedAndSprocket::play;
///   PlayActions actions;
///   prkos::input::Controls one(actions.set), two(actions.set);
///   one.bindings = keyboardBindings(actions);
///   two.bindings = gamepadBindings(actions, 0);
///   ControlAssignment who;
///   who.assign(0, {{CharacterKind::Batter, 0}, {CharacterKind::Crawler, 0}});   // Tab switches the two
///   who.assign(1, {{CharacterKind::Batter, 1}});
/// @endcode
#pragma once
#include "prkos/input/actions.hpp"
#include "prkos/input/bindings.hpp"

#include <bitset>
#include <optional>
#include <vector>

namespace seedAndSprocket::play {

/// @brief The actions of play, in one `ActionSet`.
struct PlayActions {
    prkos::input::ActionSet set;
    prkos::input::ActionId left;
    prkos::input::ActionId right;
    prkos::input::ActionId up;   ///< Aims the swing up; the Crawler's jump (see `ControlReader`).
    prkos::input::ActionId down; ///< Aims the swing down; the Crawler's down.
    prkos::input::ActionId jump;
    prkos::input::ActionId letGo; ///< The Crawler lets go of a wall or a ceiling.
    prkos::input::ActionId walk;
    prkos::input::ActionId aerial; ///< The batter's front aerial.
    prkos::input::ActionId swing;
    prkos::input::ActionId throwSeed;       ///< The source's Crawlers throw a seed to a batter.
    prkos::input::ActionId respawn;         ///< The driven character back at its spawn.
    prkos::input::ActionId switchCharacter; ///< The source drives its next character.

    PlayActions();
};

/// @return The prototype's keys.
prkos::input::Bindings keyboardBindings(const PlayActions& actions);
/// @return A gamepad's (slot `pad`): the d-pad and the left stick move, South jumps, East lets go, West or
/// the right trigger swings, North the aerial, the left shoulder walks, the right shoulder throws, Back
/// respawns, Start switches.
prkos::input::Bindings gamepadBindings(const PlayActions& actions, int pad);
/// @return Source `n`'s defaults: the keyboard for the first, gamepad `n - 1` for the others.
prkos::input::Bindings defaultBindings(const PlayActions& actions, int source);

/// @brief A kind of character a session has.
enum class CharacterKind { Batter, Crawler };
/// @brief One character of a session: its kind and its index among those of its kind.
struct CharacterRef {
    CharacterKind kind = CharacterKind::Batter;
    int index = 0;
    bool operator==(const CharacterRef&) const = default;
};

/// @brief Which characters each control source owns and which it drives now.
class ControlAssignment {
public:
    /// @brief Source `source` owns `characters` (taken from any other source) and drives the first.
    void assign(int source, std::vector<CharacterRef> characters);
    /// @brief The source drives `character` (it must own it; otherwise nothing changes). Prototype: `setCtl`.
    void drive(int source, CharacterRef character);
    /// @brief The source drives its next character (Tab).
    void switchNext(int source);
    /// @return The character the source drives, none when it owns none.
    std::optional<CharacterRef> driven(int source) const;
    /// @return The character switchNext() would change to: the driven one when it owns no other, none when it
    /// owns none.
    std::optional<CharacterRef> next(int source) const;
    /// @return The source that drives the character now, none when none does.
    std::optional<int> driverOf(CharacterRef character) const;
    /// @return The source that owns it, none when none does.
    std::optional<int> ownerOf(CharacterRef character) const;
    /// @return The characters the source owns.
    const std::vector<CharacterRef>& owned(int source) const;
    int sources() const {
        return static_cast<int>(owned_.size());
    }

private:
    std::vector<std::vector<CharacterRef>> owned_;
    std::vector<int> driven_; // an index into owned_[source]
};

/// @brief What writes a character's commands. One of them at a time: they are never added up.
enum class CommandSource {
    Player, ///< The control source that drives it (`ControlAssignment`); while none does, it is asked
            ///< nothing.
    Test,   ///< A program in an isolated experiment (`SessionSetup::experiment`): a measurement, a test.
    PuppetMaster, ///< A program in the game: the companion's own decisions. A player who takes the character
                  ///< over ends them.
};

/// @brief What a character is asked in one frame, or by a program in one fixed step (`CommandWriter`,
/// session.hpp). Edges are true for the frame, or the step, they happened in.
struct CharacterButtons {
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
    bool jumpHeld = false;
    bool jumpPressed = false;
    bool letGo = false;
    bool walk = false;
    bool aerialPressed = false;
    bool swing = false; ///< The swing's key is down.
    /// It went down: a swing starts. A program only sets `swing`; the session sees when that changes.
    bool swingPressed = false;
};

/// @brief One source's reading of its actions: the jump's and the aerial's edges as the prototype's
/// keyboard handler makes them.
class ControlReader {
public:
    /// @param drivingBatter The source drives a batter now: up then does not jump.
    CharacterButtons read(const prkos::input::ActionFrame& frame, const PlayActions& actions,
                          bool drivingBatter);
    bool throwPressed = false; ///< This frame's (after `read`).
    bool respawnPressed = false;
    bool switchPressed = false;

private:
    bool upJump_ = false;
    bool jumpHeld_ = false;
    bool aerialHeld_ = false;
};

/// @brief What of a source's actions reaches its characters around a change from one to another: nothing
/// until the new one takes over, and never what was pressed for the former.
/// @details What is held when the change is asked for, the same press included, counts again only once it was
/// let go. While the gate is closed a direction may already be pressed and held: it counts from the opening
/// on. Anything else pressed meanwhile (a jump, a swing) is lost, not made up for. Changing on, or back,
/// passes always.
/// @code
///   CommandGate gate;
///   gate.close(frame);                          // Tab: nobody is asked anything
///   reader.read(gate.pass(frame, actions), actions, drivingBatter);
///   gate.open();                                // the new one is in view
/// @endcode
class CommandGate {
public:
    void close(const prkos::input::ActionFrame& frame);
    void open() {
        closed_ = false;
    }
    bool closed() const {
        return closed_;
    }
    /// @return The frame as the characters get it. To be asked once a frame, also while the gate is open.
    prkos::input::ActionFrame pass(const prkos::input::ActionFrame& frame, const PlayActions& actions);

private:
    bool closed_ = false;
    std::bitset<prkos::input::maxActions> spent_; ///< Held since before: they count once they were let go.
};

} // namespace seedAndSprocket::play
