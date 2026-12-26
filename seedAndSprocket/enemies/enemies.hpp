/// @file
/// @brief The enemies of a level: what they are, how they move, and what a bat does to them.
/// @details `Enemies` owns every enemy and steps them within the session's fixed steps of 1/120 s, after the
/// batters have moved and struck, so that a hit and a flight are the same at every frame rate. What a kind
/// does is a `Behaviour` (one class in a file of its own, such as pollenOrb.hpp); the table in enemies.cpp
/// names the behaviour of each `EnemyKind`. To add an enemy: add its kind, write its behaviour, put it in
/// that table, and give it a look in game/enemyEffects.cpp.
///
/// Each enemy in play is registered as a strikeable thing of the session (play/strikes.hpp), so the bat
/// finds it as it finds any other thing. The session reports a hit as `ThingStruck` and `Enemies` hands it
/// to the behaviour. Nothing is drawn here, and there is no clock and no randomness: the same steps and hits
/// give the same enemies.
///
/// The physics is the engine's (`prkos::schrodinger`): it moves every enemy in flight, stops it at the first
/// thing in its way and gives the angles of an impact. An enemy in flight that runs into another sends that
/// one flying too, and neither ends by it: both go where the law of momentum sends two of the same mass, both
/// as fast as the faster one came.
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
///   session.eachStep = [&](double seconds, std::span<const play::PlayEvent> hits) {
///       foes.step(seconds, session.strikeables(), hits);
///   };
///   // every frame:
///   foes.beginFrame(enemies::Quarry{play::shouldersOf(session.batter(0)), viewTopLeft, viewBottomRight});
///   session.step(frameSeconds, frames);
///   foes.endFrame(session.stepShare());
///   for (const enemies::EnemyEvent& e : foes.events()) { /* EnemyEvent::Kind::Exploded at e.position */ }
///   for (const enemies::Enemy& e : foes.all()) { if (e.present()) { drawAt(e.drawnPosition); } }
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/events.hpp"
#include "play/strikes.hpp"
#include "prkos/schrodinger/stepper.hpp"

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
        Launched, ///< Sent flying by a bat or by another enemy in flight.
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
    int launches = 0;                     ///< How often it has been sent flying.
    int bouncesLeft = 0;                  ///< In flight: walls it still comes back from.
    std::uint32_t thing = 0; ///< Its id among the session's strikeable things, from its first step on.
    bool present() const {
        return state != State::Gone;
    }
    void enter(State next) {
        state = next;
        stateSeconds = 0;
    }
};

/// @brief What happened to an enemy in the last frame.
struct EnemyEvent {
    enum class Kind : std::uint8_t {
        Launched,  ///< A bat, or another enemy in flight, sent it flying.
        Bounced,   ///< In flight it came back from the level.
        Collided,  ///< Two ran into one another: once for both, with the place where they touched.
        Deflected, ///< In flight it ran into another enemy and goes on another way.
        Exploded,  ///< It hit the level and burst there.
        Returned,  ///< It is back at its home.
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
    /// @return Its radius: for the bat's zone, and what meets the level.
    virtual double radius() const = 0;
    /// @return Its pull downwards in flight, units/s².
    virtual double gravity() const {
        return 0;
    }
    /// @brief One fixed step. In flight `Enemies` moves it: there is nothing to do but to end the flight.
    /// @param events Append what happened.
    virtual void step(Enemy& enemy, const play::Arena& arena, double seconds,
                      std::vector<EnemyEvent>& events) const = 0;
    virtual void struck(Enemy& enemy, const Hit& hit, std::vector<EnemyEvent>& events) const = 0;
    /// @brief In flight it met the level. @param normal Out of the level, of length 1; zero: it is stuck.
    virtual void metLevel(Enemy& enemy, prkos::math::Vec2 normal, std::vector<EnemyEvent>& events) const = 0;
    /// @brief It ran into another enemy, or one in flight ran into it. @param velocity Where that sends it.
    virtual void metEnemy(Enemy& enemy, prkos::math::Vec2 velocity,
                          std::vector<EnemyEvent>& events) const = 0;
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

    /// @brief Before the steps of a drawn frame: its events start anew, and who sees the character is found.
    /// @param quarry The character in play and the picture; none: every enemy keeps to itself.
    void beginFrame(const std::optional<Quarry>& quarry = {});
    /// @brief One fixed step (`play::Session::eachStep`): the hits, then what each does, flies and meets.
    /// @param hits The step's events. @param things Where the bat finds the enemies in the next step.
    void step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits);
    /// @brief After the steps of a drawn frame: where each is drawn. @param share `Session::stepShare`.
    void endFrame(double share);

    std::span<const Enemy> all() const {
        return enemies_;
    }
    /// @return What the frame's steps brought; valid until the next `beginFrame`.
    std::span<const EnemyEvent> events() const {
        return events_;
    }

private:
    /// @return The index of the room a place lies in, or -1.
    int roomAt(prkos::math::Vec2 place) const;
    /// @return Whether nothing solid lies on the straight way.
    bool clear(prkos::math::Vec2 from, prkos::math::Vec2 to) const;
    /// @brief A step of those in flight: what each meets first, the level or another enemy.
    void fly(double seconds);
    const play::Arena* arena_;
    std::vector<Room> rooms_;
    std::vector<Enemy> enemies_;
    std::vector<EnemyEvent> events_;
    prkos::schrodinger::Stepper stepper_;
    std::vector<prkos::schrodinger::Body> bodies_; ///< Of `fly`: those of `present_`, reused every step.
    std::vector<std::size_t> present_;             ///< The present enemies by index.
};

} // namespace seedAndSprocket::enemies
