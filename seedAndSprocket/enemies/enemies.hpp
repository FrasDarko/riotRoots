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
/// A flight is the same for every kind, by the numbers of `play::FlightRules`: pressed together by the bat
/// for a moment, then straight on, mirrored by each surface it meets, until it meets one with no bounce left
/// and bursts there. The physics is the engine's (`prkos::schrodinger::ricochet`). An enemy in flight that
/// runs into a standing one sends that one flying too, and neither ends by it (`play::Meeting` has the rules
/// to choose from): so one strike may launch a row of them, and `launchedBy` says how many it was. Two in
/// flight ignore each other, and none in flight is ever in the way of a character.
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
///       foes.step(seconds, session.strikeables(), hits, session.tuning().flight.rules(params));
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
#include "play/flight.hpp"
#include "play/strikes.hpp"
#include "prkos/schrodinger/ricochet.hpp"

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
    // ---- in flight
    double leavesIn = 0;      ///< Seconds until it leaves the bat, pressed together by it.
    double squash = 0;        ///< How much it is pressed together: 1 at the hit, 0 as it leaves.
    double flightLeft = 0;    ///< Seconds until it bursts wherever it is.
    int bouncesLeft = 0;      ///< Surfaces it still comes back from.
    int hits = 0;             ///< By a bat, one after another without an end of the flight between them.
    std::uint32_t strike = 0; ///< The bat's strike it flies by, itself or through others (`launchedBy`).
    std::uint32_t thing = 0;  ///< Its id among the session's strikeable things, from its first step on.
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
        Exploded,  ///< It burst: at a surface with no bounce left, or at the end of its time.
        Returned,  ///< It is back at its home.
    };
    Kind kind = Kind::Launched;
    std::uint32_t enemy = 0;
    EnemyKind what = EnemyKind::PollenOrb;
    prkos::math::Vec2 position{};
    int hits = 0;     ///< Launched: the bat's hits in a row, this one too; 0 when it was no bat.
    int launched = 0; ///< Launched: how many the strike has sent off by now, this one too.
};

/// @brief How one kind of enemy acts while it is not in flight. It keeps no state of its own: all of it is in
/// the `Enemy`.
class Behaviour {
public:
    virtual ~Behaviour() = default;
    /// @return Its radius: for the bat's zone, and what meets the level.
    virtual double radius() const = 0;
    /// @brief One fixed step of one that goes about its business, or is gone.
    /// @param events Append what happened.
    virtual void step(Enemy& enemy, const play::Arena& arena, double seconds,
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
    /// @brief None is left, and the bat finds none of them. Ids are not given out again.
    void clear(play::Strikeables& things);

    /// @brief Before the steps of a drawn frame: its events start anew, and who sees the character is found.
    /// @param quarry The character in play and the picture; none: every enemy keeps to itself.
    void beginFrame(const std::optional<Quarry>& quarry = {});
    /// @brief One fixed step (`play::Session::eachStep`): the hits, then what each does, flies and meets.
    /// @param hits The step's events. @param things Where the bat finds the enemies in the next step.
    void step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits,
              const play::FlightRules& flight);
    /// @brief After the steps of a drawn frame: where each is drawn. @param share `Session::stepShare`.
    void endFrame(double share);

    std::span<const Enemy> all() const {
        return enemies_;
    }
    /// @return The room a place lies in, if it lies in one.
    std::optional<Room> roomOf(prkos::math::Vec2 place) const;
    /// @return How many enemies a strike has sent off, by the bat and by one another (`Enemy::strike`).
    int launchedBy(std::uint32_t strike) const {
        return strike > 0 && strike <= launchedBy_.size() ? launchedBy_[strike - 1] : 0;
    }
    /// @return The last strike that hit an enemy; 0: none yet.
    std::uint32_t lastStrike() const {
        return std::uint32_t(launchedBy_.size());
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
    /// @brief A flight's part of a step.
    struct Flight {
        std::size_t enemy = 0;                     ///< Its index.
        std::vector<prkos::schrodinger::Leg> legs; ///< Empty while it is pressed by the bat.
        bool ends = false;
        double slowed = 1; ///< By those it ran into: from the next step on.
    };
    struct Launching {
        prkos::math::Vec2 velocity{};
        int bounces = 0;
        std::uint32_t strike = 0;
        int hits = 0; ///< The bat's in a row, this one too; 0: another enemy sends it off.
    };
    void launch(Enemy& enemy, const Launching& how, const play::FlightRules& rules);
    /// @brief Everyone in flight on its way through the step, and back from what it meets.
    void fly(double seconds, const play::FlightRules& rules);
    /// @brief Those in flight that run into standing ones, in the order of time.
    void collide(double seconds, const play::FlightRules& rules);
    /// @brief What the ways of the step came to: places, events, ends.
    void land();
    const play::Arena* arena_;
    std::vector<Room> rooms_;
    std::vector<Enemy> enemies_;
    std::uint32_t nextId_ = 1;
    std::vector<EnemyEvent> events_;
    std::vector<int> launchedBy_; ///< By the strike's number - 1.
    std::vector<Flight> flights_; ///< Of the last step; the first `flying_` are used, the rest is memory.
    std::size_t flying_ = 0;
};

} // namespace seedAndSprocket::enemies
