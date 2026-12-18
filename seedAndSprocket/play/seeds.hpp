/// @file
/// @brief Seeds: a system of kinds (data) and instances (a ball in flight with its kind and state), and
/// the one way a seed comes to be.
/// @details A **kind** is data (`assets/seeds/kinds.json`): its size, mass, gravity, bounciness, drag, how
/// well a bat sends it off, how it tumbles, and three named behaviours from a small registry in code -
/// what it does when **struck** (`launch`: off the bat on the shot's way; `burst`: gone), when it
/// **landed** (`bounce`: as a ball bounces; `stick`: stops where it first meets the level) and once it
/// **came to rest** (`expire`: gone after `restSeconds`; `stay`). The animation prototype's seed pod is
/// the first kind ("pod") and behaves exactly as the prototype's pod.
///
/// An **instance** (`Seed`) is a `prkos::ballistics::Ball` with its kind, owner and state. `Seeds::spawn`
/// is the one way a seed comes to be: the Crawler's throw is one caller, a course's seed spawn another,
/// the game's rules any other. Seeds step at the session's fixed step (`step`), are drawn between two
/// steps (`interpolate`), report bounces, landings and rests as events, and go when they lay long
/// enough, fell out of the arena or aged.
///
/// Units: game units of 4 cm, y down, seconds, inside; a kind's numbers are metres, centimetres and
/// kilograms, as its file and a tool show them (25 units to a metre).
///
/// @code
///   using namespace seedAndSprocket::play;
///   SeedBehaviours behaviours;                                  // the built-in registry
///   SeedKinds kinds = loadSeedKinds("assets/seeds/kinds.json", behaviours);
///   Seeds seeds(kinds, behaviours);
///   std::uint32_t id = seeds.spawn(kinds.find("pod"), {400, 300}, {120, -200}, /*owner=*/-1);
///   seeds.step(1.0 / 120, arena, events);                     // every fixed step
///   seeds.interpolate(alpha);                                   // every drawn frame
/// @endcode
#pragma once
#include "play/events.hpp"
#include "play/sliders.hpp"
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"
#include "prkos/motion/ballistics/ball.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace seedAndSprocket::play {

struct Arena;

/// @brief What a kind of seed is like. The defaults are the prototype's pod (its `BLS` numbers that are
/// the pod's own and the ball's `BALL` defaults).
struct SeedKind {
    std::string name = "pod";
    /// Its length, cm (12: a little bigger than a ball); the physics' circle has this diameter [D].
    double sizeCm = 12;
    /// kg. Not read by the pod's rules: for rules that weigh what is carried or pushed.
    double massKg = 0.05;
    double gravity = 9.81;         ///< Its own gravity, m/s^2 (lighter for a floating seed).
    double restitution = 0.55;     ///< The share of the speed into the ground it bounces back with.
    double surfaceLoss = 0.15;     ///< The share of the speed along the ground a bounce loses.
    double rollBelow = 0.48;       ///< m/s: slower out of the ground than this it rolls.
    double rollDeceleration = 1.6; ///< m/s^2 while rolling.
    double stopBelow = 0.12;       ///< m/s: rolling slower than this it stops.
    /// The share of its speed the air takes per second (0: none, the pod's). Applied as exp(-drag dt).
    double dragPerSecond = 0;
    /// The collision efficiency q off a bat: (1 + q) x the bat's speed + q x its own (Nathan 2003 [S]).
    double batEfficiency = 0.2;
    /// Off a bat it tumbles at this many rad/s per m/s, at most `maxSpin` (31: 5 turns a second, a turn and
    /// not a blur) [D].
    double spinPerSpeed = 2;
    double maxSpin = 31;
    double restSeconds = 4;        ///< `expire`: how long it lies at rest before it goes, s.
    double lifeSeconds = 30;       ///< It goes this long after it came to be, s.
    std::string struck = "launch"; ///< The behaviour when a bat hits it.
    std::string landed = "bounce"; ///< ... when it first meets the level since it was launched.
    std::string rest = "expire";   ///< ... while it lies at rest.

    bool operator==(const SeedKind&) const = default;
};

/// @return The kind's sliders, in the prototype's pod card's order (its seed numbers).
std::span<const Slider<SeedKind>> seedKindSliders();

/// @return The ball a kind flies as (its radius, gravity and bounce in game units).
prkos::ballistics::BallParams ballParams(const SeedKind& kind);

/// @brief Where a seed came from.
enum class SeedOrigin : std::uint8_t {
    Spawned, ///< Made by the game (a course's seed, a rule).
    Thrown,  ///< Pitched by a Crawler.
    Struck,  ///< Sent off by a bat (since its last hit).
};

/// @brief The last hit a seed took.
struct SeedHit {
    int batter = -1;  ///< The batter's index.
    int strike = -1;  ///< That batter's strike count when it hit: one strike hits a seed once.
    double speed = 0; ///< Off the bat, m/s.
    double level = 0; ///< The shot's level (0 the ideal way).
    prkos::math::Vec2 at{};
    double atSeconds = 0; ///< The session's simulated time.
};

/// @brief One seed.
struct Seed {
    std::uint32_t id = 0; ///< Unique in the session, from 1 on.
    int kind = 0;         ///< Index into the session's `SeedKinds`.
    int owner = -1;       ///< Who made it (a character index), -1 none.
    SeedOrigin origin = SeedOrigin::Spawned;
    prkos::ballistics::Ball ball{}; ///< Its flight at the last fixed step.

    // Drawing between two fixed steps (the prototype's px, py, pvx, pvy, prot; rx, ry, rrot; dx, dy).
    prkos::math::Vec2 previousPosition{}; ///< Before the last fixed step.
    prkos::math::Vec2 previousVelocity{};
    double previousRotationRad = 0;
    prkos::math::Vec2 drawnPosition{}; ///< As drawn this frame.
    double drawnRotationRad = 0;
    /// As drawn the frame before: a bat's sweep this frame tests its way from there. Unset for a seed new
    /// this frame (its way is its place).
    std::optional<prkos::math::Vec2> drawnBefore{};

    double restSeconds = 0; ///< Time at rest so far.
    bool landed = false;    ///< It met the level since it was last launched.
    bool rested = false;    ///< `CameToRest` was reported.
    bool gone = false;      ///< To be removed at the end of the step (a behaviour may set it).
    std::optional<SeedHit> hit{};

    /// Its path ahead as predicted when it was thrown or struck (for drawing), from `pathStartSeconds` of
    /// its age; empty when it has none.
    prkos::ballistics::BallPath path{};
    double pathStartSeconds = 0;
};

/// @brief What a bat's hit asks of a seed: the answer of `strikes.hpp`'s shot.
struct SeedStrike {
    prkos::math::Vec2 at{};        ///< Its centre where the bat met it.
    prkos::math::Vec2 direction{}; ///< The way off the bat (unit).
    double speed = 0;              ///< Off the bat, m/s.
    double level = 0;              ///< The shot's level.
    int batter = -1;
    int strike = -1;
    double atSeconds = 0;
};

/// @brief What a behaviour may use.
struct SeedContext {
    prkos::collision::SolidQuery solid;
    const SeedKind& kind;
    const prkos::ballistics::BallParams& ball;
    double fixedStepSeconds;
    std::vector<PlayEvent>& events;
};

/// @brief The named behaviours a kind chooses from. The built-ins are registered by the constructor; a
/// game adds its own under new names before it loads kinds that use them.
class SeedBehaviours {
public:
    using Struck = void (*)(Seed& seed, const SeedStrike& strike, const SeedContext& context);
    /// `bounce`: the bounce that landed it, or none when it landed rolling.
    using Landed = void (*)(Seed& seed, const prkos::ballistics::Bounce* bounce, const SeedContext& context);
    /// Called every fixed step the seed lies at rest (after `restSeconds` grew).
    using Resting = void (*)(Seed& seed, const SeedContext& context);

    SeedBehaviours();

    void addStruck(std::string name, Struck behaviour);
    void addLanded(std::string name, Landed behaviour);
    void addResting(std::string name, Resting behaviour);

    /// @return The behaviour of that name, or null.
    Struck struck(std::string_view name) const;
    Landed landed(std::string_view name) const;
    Resting resting(std::string_view name) const;

    /// @return The names, for a tool's choice.
    std::vector<std::string_view> struckNames() const;
    std::vector<std::string_view> landedNames() const;
    std::vector<std::string_view> restingNames() const;

private:
    template <typename F> struct Named {
        std::string name;
        F behaviour;
    };
    std::vector<Named<Struck>> struck_;
    std::vector<Named<Landed>> landed_;
    std::vector<Named<Resting>> resting_;
};

/// @brief The kinds a session knows, with their behaviours resolved.
class SeedKinds {
public:
    /// @brief The prototype's pod alone.
    explicit SeedKinds(const SeedBehaviours& behaviours);

    /// @brief Add a kind (or replace the one of the same name). @return Its index.
    /// @throws std::runtime_error when it names a behaviour the registry lacks.
    int add(const SeedKind& kind);
    /// @return The index of the kind of that name, or -1.
    int find(std::string_view name) const;
    int count() const {
        return static_cast<int>(kinds_.size());
    }
    const SeedKind& operator[](int index) const {
        return kinds_[static_cast<std::size_t>(index)].kind;
    }
    /// @brief Change a kind's numbers (a tool's slider); its name and behaviours are resolved again.
    void set(int index, const SeedKind& kind);
    const prkos::ballistics::BallParams& ball(int index) const {
        return kinds_[static_cast<std::size_t>(index)].ball;
    }
    SeedBehaviours::Struck struck(int index) const {
        return kinds_[static_cast<std::size_t>(index)].struck;
    }
    SeedBehaviours::Landed landed(int index) const {
        return kinds_[static_cast<std::size_t>(index)].landed;
    }
    SeedBehaviours::Resting resting(int index) const {
        return kinds_[static_cast<std::size_t>(index)].resting;
    }

private:
    struct Resolved {
        SeedKind kind;
        prkos::ballistics::BallParams ball;
        SeedBehaviours::Struck struck;
        SeedBehaviours::Landed landed;
        SeedBehaviours::Resting resting;
    };
    Resolved resolve(const SeedKind& kind) const;
    const SeedBehaviours* behaviours_;
    std::vector<Resolved> kinds_;
};

/// @brief Kinds from JSON text (`{"kinds": [{"name": "pod", "sizeCm": 12, ...}]}`; a missing number keeps
/// the pod's). The pod is always there; a kind of the same name replaces it.
/// @throws std::runtime_error naming `origin` and the field for malformed text or an unknown behaviour.
SeedKinds seedKindsFromJson(std::string_view json, const SeedBehaviours& behaviours,
                            std::string_view origin = "seed kinds");
/// @brief The same from a file.
SeedKinds loadSeedKinds(const std::filesystem::path& path, const SeedBehaviours& behaviours);
/// @brief Kinds as JSON text, every number written.
std::string toJson(const SeedKinds& kinds);

/// @brief The rules every seed lives by.
struct SeedRules {
    /// The most seeds at once: spawning one more removes the oldest (the prototype keeps 12).
    int maxSeeds = 12;
    /// A seed this far beyond the arena's left, right or bottom edge is gone, units (4 m).
    double outsideMargin = 100;
};

/// @brief Every seed of a session, in the order they came to be.
class Seeds {
public:
    /// @param kinds,behaviours Borrowed: must outlive the seeds.
    Seeds(const SeedKinds& kinds, const SeedBehaviours& behaviours, SeedRules rules = {});

    /// @brief The one way a seed comes to be: of `kind`, centred at `position`, at `velocity` (units/s),
    /// turning at `spinRadPerSecond`, made by `owner` (a character index or -1).
    /// @return Its id. The oldest seed goes when there are more than `SeedRules::maxSeeds`. Its `Spawned`
    /// event (and a replaced seed's `Removed`) is reported by the next `step` or `removeGone`.
    std::uint32_t spawn(int kind, prkos::math::Vec2 position, prkos::math::Vec2 velocity, int owner,
                        SeedOrigin origin = SeedOrigin::Spawned, double spinRadPerSecond = 0);

    /// @brief One fixed step of every seed: its flight (drag, gravity, bounces), its landing and rest
    /// behaviours, then the removal of those gone. Events are appended.
    void step(double dtSeconds, const Arena& arena, std::vector<PlayEvent>& events);
    /// @brief Where each seed is drawn, `alpha` (0..1) of the way from its state before the last fixed step
    /// to after it.
    void interpolate(double alpha);
    /// @brief End of a drawn frame: each seed's drawn place becomes the start of the next frame's sweep.
    void endFrame();

    /// @brief Hit a seed: its kind's `struck` behaviour answers. Events are appended.
    void strike(Seed& seed, const SeedStrike& strike, prkos::collision::SolidQuery solid,
                std::vector<PlayEvent>& events);
    /// @brief Remove the seeds marked gone (`Seed::gone`), reporting each.
    void removeGone(std::vector<PlayEvent>& events);

    std::span<Seed> all() {
        return seeds_;
    }
    std::span<const Seed> all() const {
        return seeds_;
    }
    /// @return The seed of that id, or null.
    Seed* find(std::uint32_t id);
    const Seed* find(std::uint32_t id) const;

    const SeedKinds& kinds() const {
        return *kinds_;
    }
    SeedRules rules;

    /// @brief One fixed step of a seed's flight alone (drag, then the ball's step), as `step` does it: for a
    /// prediction stepping a copy.
    static void fly(prkos::ballistics::Ball& ball, double dtSeconds, prkos::collision::SolidQuery solid,
                    const SeedKind& kind, const prkos::ballistics::BallParams& params,
                    std::vector<prkos::ballistics::Bounce>* bounces = nullptr);

private:
    const SeedKinds* kinds_;
    const SeedBehaviours* behaviours_;
    std::vector<Seed> seeds_;
    std::uint32_t nextId_ = 1;
    std::vector<prkos::ballistics::Bounce> bounces_; // reused every step
    std::vector<PlayEvent> pending_;                 // spawn's events, reported by the next step
};

} // namespace seedAndSprocket::play
