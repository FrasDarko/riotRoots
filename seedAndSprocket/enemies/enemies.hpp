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
/// None comes from nowhere: enemies are placed (`spawn`), and they multiply by the numbers of
/// `play::DivisionTuning`, if their kind does (division.cpp). One that is left alone becomes two after about
/// the mean time, as long as there are fewer in its room than the most (`Room::most`, or the tuning's). The
/// two part like things that ran into each other and slow down until they stop. Either can be hit meanwhile.
/// One that burst is gone for good.
///
/// Rooms are closed to them: a door, a hatch or a tunnel's mouth is a wall like the rest of it, for one in
/// flight too, from outside as from inside (`Walls`). When the last one that floated in a room is sent
/// flying, the room is clean (`EnemyEvent::Kind::Cleared`): those in flight still burst, and nothing is left
/// that could divide.
///
/// Units: game units of 4 cm, y down, seconds, as in the play library.
///
/// @code
///   using namespace seedAndSprocket;
///   enemies::Enemies foes(levelArena.arena());
///   foes.spawn(enemies::EnemyKind::PollenOrb, {400, 300});
///   session.eachStep = [&](double seconds, std::span<const play::PlayEvent> hits) {
///       foes.step(seconds, session.strikeables(), hits, session.tuning().flight.rules(params),
///                 session.tuning().division);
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
#include "play/division.hpp"
#include "play/events.hpp"
#include "play/flight.hpp"
#include "play/strikes.hpp"
#include "prkos/schrodinger/ricochet.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace seedAndSprocket::enemies {
enum class EnemyKind : std::uint8_t {
    PollenOrb, ///< A glowing ball of pollen that floats about its home (pollenOrb.hpp).
};

/// @brief A room of the level: the rectangle between its walls, floor and ceiling, in the arena's units. With
/// a `way` it is a tunnel: what lies within `reach` of that line, less the rooms it runs into.
struct Room {
    prkos::math::Vec2 min{}, max{};
    std::optional<int> most{}; ///< So many enemies at most, and at the start; none: the tuning's number.
    std::vector<prkos::math::Vec2> way{};
    double reach = 0;
    bool holds(prkos::math::Vec2 p) const {
        return p.x >= min.x && p.x < max.x && p.y >= min.y && p.y < max.y && (way.empty() || byTheWay(p));
    }

private:
    bool byTheWay(prkos::math::Vec2 p) const;
};

/// @brief The rooms of a level, quick to ask about a place however many there are: each enemy outside asks
/// about every place it might go to.
class Rooms {
public:
    explicit Rooms(std::vector<Room> rooms);
    /// @return The first room that holds the place, by its number; -1 outside them all. (So the rooms a
    /// tunnel runs into stand before it.)
    int at(prkos::math::Vec2 place) const {
        const double column = std::floor((place.x - left_) / columnUnits);
        if (column >= 0 && column < double(columns_.size())) {
            for (const int room : columns_[std::size_t(column)]) {
                if (all_[std::size_t(room)].holds(place)) {
                    return room;
                }
            }
        }
        return -1;
    }
    std::span<const Room> all() const {
        return all_;
    }
    void setMost(int room, std::optional<int> most) {
        all_[std::size_t(room)].most = most;
    }

private:
    static constexpr double columnUnits = 50;
    std::vector<Room> all_;
    double left_ = 0;
    std::vector<std::vector<int>> columns_; ///< The rooms that reach into each strip of the level, in order.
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
        Parting,  ///< Just divided: on its way apart from the other, slower and slower.
        Launched, ///< Sent flying by a bat or by another enemy in flight.
        Gone,     ///< No more; the next step forgets it.
    };
    std::uint32_t id = 0; ///< Stable for its life, from 1.
    EnemyKind kind = EnemyKind::PollenOrb;
    State state = State::Idle;
    int room = -1;            ///< Which of the level's it is in, and never leaves; -1: outside.
    prkos::math::Vec2 home{}; ///< What it stays about: where it was placed or has come to.
    /// The character in play, while the enemy is in the picture and in the same room.
    std::optional<prkos::math::Vec2> quarry{};
    prkos::math::Vec2 position{}, velocity{};
    prkos::math::Vec2 previousPosition{}; ///< One fixed step earlier.
    prkos::math::Vec2 drawnPosition{};    ///< Between the last two steps, for drawing.
    double stateSeconds = 0;              ///< How long it has been in this state.
    double ageSeconds = 0;                ///< How long since it was placed.
    int launches = 0;                     ///< How often it has been sent flying.
    // ---- dividing
    double ripe = 0;         ///< How far it is towards its next division, in mean times.
    std::uint32_t turns = 0; ///< How often it has been ripe.
    double slows = 0;        ///< Parting: the speed it loses, units/s each second.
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
    /// @return Whether one in flight can run into it and send it off.
    bool stands() const {
        return state == State::Idle || state == State::Parting;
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
        Divided,   ///< It became two, here.
        Cleared,   ///< The last that floated in a room was sent flying: here is the room's middle.
    };
    Kind kind = Kind::Launched;
    std::uint32_t enemy = 0;
    EnemyKind what = EnemyKind::PollenOrb;
    prkos::math::Vec2 position{};
    int hits = 0;     ///< Launched: the bat's hits in a row, this one too; 0 when it was no bat.
    int launched = 0; ///< Launched: how many the strike has sent off by now, this one too.
};

/// @brief The level as an enemy meets it: what is solid, and the sides of the rooms, with every opening in
/// them.
class Walls {
public:
    /// @param own The room it is in; none: it is outside, and `rooms` are closed to it. All are borrowed.
    Walls(const play::Arena& arena, const Room* own, const Rooms& rooms)
        : arena_(&arena), own_(own), rooms_(&rooms) {}
    bool operator()(double x, double y) const {
        if (arena_->solid(x, y)) {
            return true;
        }
        const int at = own_ && own_->way.empty() ? -1 : rooms_->at({x, y});
        if (!own_) {
            return at >= 0;
        }
        return !own_->holds({x, y}) || (at >= 0 && rooms_->all()[std::size_t(at)].way.empty()); // (a room's)
    }

private:
    const play::Arena* arena_;
    const Room* own_;
    const Rooms* rooms_;
};

/// @brief How one kind of enemy acts while it is not in flight. It keeps no state of its own: all of it is in
/// the `Enemy`.
class Behaviour {
public:
    virtual ~Behaviour() = default;
    /// @return Its radius: for the bat's zone, and what meets the level.
    virtual double radius() const = 0;
    /// @return Whether this kind multiplies.
    virtual bool divides() const {
        return false;
    }
    /// @brief One fixed step of one that goes about its business.
    virtual void step(Enemy& enemy, const Walls& walls, double seconds) const = 0;
};
/// @return The behaviour of a kind; lives as long as the program.
const Behaviour& behaviourOf(EnemyKind kind);

class Enemies {
public:
    /// @param arena Borrowed: must outlive this object. @param rooms The level's; none: all is outside.
    explicit Enemies(const play::Arena& arena, std::vector<Room> rooms = {})
        : arena_(&arena), rooms_(std::move(rooms)) {}
    /// @return The new enemy's id. It belongs to the room of its home.
    std::uint32_t spawn(EnemyKind kind, prkos::math::Vec2 home);
    /// @brief None is left, and the bat finds none of them. Ids are not given out again.
    void clear(play::Strikeables& things);
    /// @brief The same for those of one room, by its number.
    void clear(play::Strikeables& things, int room);
    /// @brief From now on a room holds so many (`Room::most`). Those that are there stay.
    void setMost(int room, std::optional<int> most) {
        rooms_.setMost(room, most);
    }

    /// @brief Before the steps of a drawn frame: its events start anew, and who sees the character is found.
    /// @param quarry The character in play and the picture; none: every enemy keeps to itself.
    void beginFrame(const std::optional<Quarry>& quarry = {});
    /// @brief One fixed step (`play::Session::eachStep`): the hits, then what each does, flies and meets.
    /// @param hits The step's events. @param things Where the bat finds the enemies in the next step.
    /// @param division Without it none divides.
    void step(double seconds, play::Strikeables& things, std::span<const play::PlayEvent> hits,
              const play::FlightRules& flight, const play::DivisionTuning& division = {.meanSeconds = 0});
    /// @brief After the steps of a drawn frame: where each is drawn. @param share `Session::stepShare`.
    void endFrame(double share);

    std::span<const Enemy> all() const {
        return enemies_;
    }
    std::span<const Room> rooms() const {
        return rooms_.all();
    }
    /// @return The level as one meets it that is in a room, one of the level's or another place.
    /// @param room Borrowed.
    Walls wallsIn(const Room& room) const {
        return {*arena_, &room, rooms_};
    }
    /// @return The number of the room a place lies in; -1 outside them all.
    int roomAt(prkos::math::Vec2 place) const {
        return rooms_.at(place);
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

    /// None divides while there are so many in the whole level, whatever its room has: what their steps cost.
    static constexpr std::size_t mostOfAll = 1000;

private:
    /// @return Whether nothing solid lies on the straight way.
    bool clear(prkos::math::Vec2 from, prkos::math::Vec2 to) const;
    Walls wallsOf(const Enemy& enemy) const;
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
    /// @return Whether an enemy's room, or what is about it outside, has as many as it may.
    bool fullAbout(const Enemy& enemy, int most) const;
    /// @brief Those whose time has come become two each.
    void divide(double seconds, const play::DivisionTuning& rules);
    /// @brief A step of one that parts from the other.
    void part(Enemy& enemy, double seconds) const;
    /// @brief Tell of the rooms in which none floats any more.
    void tellCleared();
    /// @brief Everyone in flight on its way through the step, and back from what it meets.
    void fly(double seconds, const play::FlightRules& rules);
    /// @brief Those in flight that run into standing ones, in the order of time.
    void collide(double seconds, const play::FlightRules& rules);
    /// @brief What the ways of the step came to: places, events, ends.
    void land();
    const play::Arena* arena_;
    Rooms rooms_;
    std::vector<Enemy> enemies_;
    std::uint32_t nextId_ = 1;
    std::vector<EnemyEvent> events_;
    std::vector<int> launchedBy_; ///< By the strike's number - 1.
    std::vector<int> floating_;   ///< By the room, after the last step.
    std::vector<Flight> flights_; ///< Of the last step; the first `flying_` are used, the rest is memory.
    std::size_t flying_ = 0;
};

} // namespace seedAndSprocket::enemies
