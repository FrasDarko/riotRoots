/// @file
/// @brief The enemies of a level: what they are, how they move, and what a bat does to them.
/// @details `Enemies` owns every enemy and steps them at the session's fixed step of 1/120 s. What a kind
/// does is a `Behaviour` (one class in a file of its own, such as pollenOrb.hpp); the table in enemies.cpp
/// names the behaviour of each `EnemyKind`. To add an enemy: add its kind, write its behaviour, put it in
/// that table, and give it a look in game/enemyEffects.cpp.
///
/// Each enemy in play is registered as a strikeable thing of the session (play/strikes.hpp), so the bat
/// finds it as it finds any other thing. The session reports a hit as `ThingStruck` and `Enemies` hands it
/// to the behaviour. Nothing is drawn here, and there is no clock and no randomness: the same steps and hits
/// give the same enemies.
///
/// An enemy inside the picture and in the same room (`Room`) knows where the character in play is
/// (`Quarry`); what it makes of that is its behaviour's. Where one of them is in no room, outside or in a
/// tunnel, both have to be and nothing solid may lie between them.
///
/// Units: game units of 4 cm, y down, seconds, as in the play library.
///
/// @code
///   using namespace seedAndSprocket;
///   enemies::Enemies foes(levelArena.arena());
///   foes.spawn(enemies::EnemyKind::PollenOrb, {400, 300});
///   // every frame, after the session:
///   session.step(frameSeconds, frames);
///   foes.step(secondsPlayed, session.strikeables(), session.events(),
///             enemies::Quarry{play::reachFrom(session.batter(0)), viewTopLeft, viewBottomRight});
///   for (const enemies::EnemyEvent& e : foes.events()) { /* EnemyEvent::Kind::Exploded at e.position */ }
///   for (const enemies::Enemy& e : foes.all()) { if (e.present()) { drawAt(e.drawnPosition); } }
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/events.hpp"
#include "play/strikes.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace seedAndSprocket::enemies {
enum class EnemyKind : std::uint8_t {
    PollenOrb, ///< A glowing ball of pollen that floats about its home (pollenOrb.hpp).
};

/// @brief A room of the level, a rectangle in the arena's units.
struct Room {
    prkos::math::Vec2 min{}, max{};
};

/// @brief The character in play and the picture it is seen in: enemies in it and in its room may go for it.
struct Quarry {
    prkos::math::Vec2 position{}; ///< About its shoulders.
    prkos::math::Vec2 viewMin{}, viewMax{};
    bool sees(prkos::math::Vec2 p) const {
        return p.x >= viewMin.x && p.x <= viewMax.x && p.y >= viewMin.y && p.y <= viewMax.y;
    }
};

/// @brief One enemy. A behaviour changes its state, place and speed; the rest belongs to `Enemies`.
struct Enemy {
    enum class State : std::uint8_t {
        Idle,     ///< Going about its business.
        Launched, ///< Sent flying by a bat.
        Gone,     ///< Out of play until it returns to its home.
    };
    std::uint32_t id = 0; ///< Stable for its life, from 1.
    EnemyKind kind = EnemyKind::PollenOrb;
    State state = State::Idle;
    prkos::math::Vec2 home{};  ///< Where it was placed, and where it returns to.
    prkos::math::Vec2 haunt{}; ///< What it stays about now: its home until it has gone somewhere else.
    /// The character in play, while the enemy is in the picture and in the same room.
    std::optional<prkos::math::Vec2> quarry{};
    prkos::math::Vec2 position{}, velocity{};
    prkos::math::Vec2 previousPosition{}; ///< One fixed step earlier.
    prkos::math::Vec2 drawnPosition{};    ///< Between the last two steps, for drawing.
    double stateSeconds = 0;              ///< How long it has been in this state.
    double ageSeconds = 0;                ///< How long since it was placed.
    int launches = 0;                     ///< How often a bat has sent it flying.
    int bouncesLeft = 0;                  ///< In flight: walls it still comes back from.
    std::uint32_t thing = 0;              ///< Its id among the session's strikeable things; 0: none now.
    bool present() const {
        return state != State::Gone;
    }
    void enter(State next) {
        state = next;
        stateSeconds = 0;
    }
};

/// @brief What happened to an enemy in the last `Enemies::step`.
struct EnemyEvent {
    enum class Kind : std::uint8_t {
        Launched, ///< A bat sent it flying.
        Bounced,  ///< In flight it came back from the level.
        Exploded, ///< It hit the level and burst there.
        Returned, ///< It is back at its home.
    };
    Kind kind = Kind::Launched;
    std::uint32_t enemy = 0;
    EnemyKind what = EnemyKind::PollenOrb;
    prkos::math::Vec2 position{};
};

/// @brief A bat's hit as a behaviour is told of it.
struct Hit {
    prkos::math::Vec2 point{};    ///< Where the bat touched.
    prkos::math::Vec2 velocity{}; ///< How the bat sends what it meets there, units a second.
};

/// @brief How one kind of enemy acts. It keeps no state of its own: all of it is in the `Enemy`.
class Behaviour {
public:
    virtual ~Behaviour() = default;
    /// @return Its radius: what the bat has to touch and what meets the level.
    virtual double radius() const = 0;
    /// @return Every strike hits it that has it this near, units (`play::Strikeable::reach`); 0: aim counts.
    virtual double reach() const {
        return 0;
    }
    /// @brief One fixed step. @param events Append what happened.
    virtual void step(Enemy& enemy, const play::Arena& arena, double seconds,
                      std::vector<EnemyEvent>& events) const = 0;
    virtual void struck(Enemy& enemy, const Hit& hit, std::vector<EnemyEvent>& events) const = 0;
};
/// @return The behaviour of a kind; lives as long as the program.
const Behaviour& behaviourOf(EnemyKind kind);

class Enemies {
public:
    /// @param arena Borrowed: must outlive this object. @param rooms The level's; none: all is outside.
    explicit Enemies(const play::Arena& arena, std::vector<Room> rooms = {})
        : arena_(&arena), rooms_(std::move(rooms)) {}
    /// @return The new enemy's id.
    std::uint32_t spawn(EnemyKind kind, prkos::math::Vec2 home);

    /// @brief One drawn frame, after `Session::step`: take the hits of its events, run the fixed steps the
    /// time holds, and place every enemy for the bat's next frame.
    /// @param seconds Played time since the last call (none while the session is paused).
    /// @param quarry The character in play and the picture; none: every enemy keeps to itself.
    void step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits,
              const std::optional<Quarry>& quarry = {});

    std::span<const Enemy> all() const {
        return enemies_;
    }
    /// @return What the last step brought; valid until the next.
    std::span<const EnemyEvent> events() const {
        return events_;
    }

private:
    /// @return The index of the room a place lies in, or -1.
    int roomAt(prkos::math::Vec2 place) const;
    /// @return Whether nothing solid lies on the straight way.
    bool clear(prkos::math::Vec2 from, prkos::math::Vec2 to) const;
    const play::Arena* arena_;
    std::vector<Room> rooms_;
    std::vector<Enemy> enemies_;
    std::vector<EnemyEvent> events_;
    double accumulator_ = 0;
};

/// @return Whether a disc touches the level: its centre or any of twelve points round its rim.
bool discBlocked(const play::Arena& arena, prkos::math::Vec2 centre, double radius);
/// @return The way out of the level for a disc that touches it, of length 1; zero when there is none.
prkos::math::Vec2 wayOut(const play::Arena& arena, prkos::math::Vec2 centre, double radius);
} // namespace seedAndSprocket::enemies
