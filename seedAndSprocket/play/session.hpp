/// @file
/// @brief A play session: a course, any number of batters and Crawlers, the seeds, the hits - stepped
/// frame by frame from the control sources' actions, headless and exactly replayable.
/// @details `Session::step(frameSeconds, sources)` is the prototype's frame: the sources' presses first
/// (switching characters, respawns, throws - its key handlers), then the fixed steps of 1/120 s the
/// frame's time asks for, all drawn between the last two steps, each batter animated (its swing aimed by the
/// meet), each batter's hits of seeds, and each batter's prediction of what a swing now would do.
///
/// A fixed step runs in this order: what programs command, the batters' and the Crawlers' moves, the swings
/// and the things they send off (strikes.hpp), whatever a game steps with them (`eachStep`: the enemies), the
/// seeds. So a swing hits in the same step however fast the pictures come. A frame is at most 0.05 s of real
/// time, times `timeScale` (slow motion), none while `paused`.
///
/// Who drives whom is `controls()` (controls.hpp): by default source n owns batter n and Crawler n, and
/// its switch action toggles between the two (the prototype's Tab). The same frames given to a session
/// made the same way give the same state (`replay`).
///
/// A program may command a character instead of a player (`commandBy`): a measurement or a test, in a session
/// made for an experiment, or the companion's own decisions. It writes what a player's buttons would, once
/// every fixed step, and nothing else of the character: the rules move it. Exactly one source commands a
/// character at any time. When that changes, what the former one had pressed is forgotten; the character
/// keeps its speed, its contacts and the jump it is in.
///
/// What is drawn is read off the session: each batter's `frame` (its pose, `Batter::frame`), each
/// Crawler's interpolated pose (`CrawlerBot::drawnPose`), each seed's drawn place and turn
/// (`Seed::drawnPosition`, `drawnRotationRad`) and its predicted path, each batter's prediction
/// (`Batter::help.prediction`) and the frame's events.
///
/// @code
///   using namespace seedAndSprocket::play;
///   const CourseMap map(loadCourse("assets/courses/test-level.json"));
///   const Arena arena = map.arena();               // borrowed by the session, like the three below
///   const SeedBehaviours behaviours;
///   const SeedKinds kinds = loadSeedKinds("assets/seeds/kinds.json", behaviours);
///   SessionTuning tuning;
///   Session session(arena, tuning, kinds, behaviours, {.batters = 2, .crawlers = 1, .sources = 2});
///   const PlayActions& actions = session.actions();
///   prkos::input::Controls one(actions.set), two(actions.set);
///   one.bindings = defaultBindings(actions, 0);  two.bindings = defaultBindings(actions, 1);
///   // each frame:
///   std::array frames{one.update(devices), two.update(devices)};
///   session.step(frameSeconds, frames);
///   for (const PlayEvent& e : session.events()) { ... }
///
///   // a program instead of a player: the second batter walks to the right until x = 900
///   session.commandBy({CharacterKind::Batter, 1}, CommandSource::PuppetMaster, [](const CommandMoment& now)
///   {
///       return CharacterButtons{.right = now.session.batter(1).body.position.x < 900, .walk = true};
///   });
/// @endcode
#pragma once
#include "play/batter.hpp"
#include "play/battingHelp.hpp"
#include "play/controls.hpp"
#include "play/course.hpp"
#include "play/crawlerBot.hpp"
#include "play/division.hpp"
#include "play/events.hpp"
#include "play/flight.hpp"
#include "play/seeds.hpp"
#include "play/shot.hpp"
#include "play/strikes.hpp"
#include "prkos/input/actions.hpp"
#include "prkos/motion/biped/body.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::play {
class Session;

/// @brief When a program is asked what its character should do.
struct CommandMoment {
    const Session& session; ///< As it stands before the fixed step: no character has moved in it yet.
    CharacterRef who;
    std::uint64_t step = 0; ///< The step about to be made (`Session::fixedSteps`).
};
/// @brief A program that commands a character: asked once every fixed step, before anyone moves, so that an
/// edge it sets counts once however many steps a frame has.
using CommandWriter = std::function<CharacterButtons(const CommandMoment&)>;

/// @brief Every tuning of a session, shared by its characters of a kind (a tool edits them live).
struct SessionTuning {
    BatterTuning batter;
    CrawlerTuning crawler;
    prkos::crawler::Dimensions
        crawlerDimensions; ///< Read when a Crawler is made (`Session::rebuildCrawlers`).
    ThrowTuning throwing;
    ShotTuning shot;
    FlightTuning flight;
    DivisionTuning division;
    TimingTuning timing;
    MeetTuning meet;
};

/// @brief Who plays at the start.
struct SessionSetup {
    int batters = 1;
    int crawlers = 1;
    /// Control sources: source n owns batter n and Crawler n (when they exist), its switch toggling them.
    int sources = 1;
    /// This source drives the character it changes to only after handOver(): a camera shows it first. The
    /// others, and all of them by default, drive it at once.
    int sourceThatWaits = -1;
    /// An isolated experiment: a program may command characters as `CommandSource::Test`. A game's session
    /// refuses it.
    bool experiment = false;
};

/// @brief Where a batter in the air comes down.
struct LandingAhead {
    prkos::math::Vec2 at{}; ///< Where she is drawn then, units.
    double seconds = 0;     ///< Until then.
};

/// @brief One frame as given to a session: enough to replay it.
struct RecordedFrame {
    double frameSeconds = 0;
    std::vector<prkos::input::ActionFrame> sources;
    bool handedOver = false; ///< Session::handOver() was called before it.
};

class Session {
public:
    /// @param arena,tuning,kinds,behaviours Borrowed: must outlive the session. The course's seeds are
    /// spawned (`Spawns::seeds`, by kind name).
    Session(const Arena& arena, const SessionTuning& tuning, const SeedKinds& kinds,
            const SeedBehaviours& behaviours, SessionSetup setup = {});
    /// A temporary arena would not outlive the session.
    Session(const Arena&& arena, const SessionTuning& tuning, const SeedKinds& kinds,
            const SeedBehaviours& behaviours, SessionSetup setup = {}) = delete;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    /// A frame plays at most so many seconds, and the rest of a longer one is lost: play slows down on a
    /// machine that shows fewer than 20 frames a second and stands during a stall, rather than have a
    /// character move for long without the player seeing it. (The camera and the day follow the wall clock
    /// further, up to what the game allows a frame.)
    static constexpr double longestFrame = .05;

    /// @brief One drawn frame. `sources[n]` is control source n's actions this frame (fewer: the rest
    /// do nothing).
    void step(double frameSeconds, std::span<const prkos::input::ActionFrame> sources);

    double timeScale = 1; ///< Slow motion: the simulated time per real second.
    bool paused = false;
    /// If set, every `step` is appended (for `replay`).
    std::vector<RecordedFrame>* recording = nullptr;
    /// If set, called in every fixed step after the characters have moved and struck, with the step's seconds
    /// and what the step brought so far: a game moves here what flies through its level.
    std::function<void(double seconds, std::span<const PlayEvent> events)> eachStep;

    // ---- characters
    /// @return Its index. It starts at `spawn`, or the arena's n-th batter spawn.
    int addBatter(std::optional<prkos::math::Vec2> spawn = std::nullopt);
    int addCrawler(std::optional<prkos::math::Vec2> spawn = std::nullopt);
    int batterCount() const {
        return static_cast<int>(batters_.size());
    }
    int crawlerCount() const {
        return static_cast<int>(crawlers_.size());
    }
    Batter& batter(int i) {
        return *batters_[static_cast<std::size_t>(i)];
    }
    const Batter& batter(int i) const {
        return *batters_[static_cast<std::size_t>(i)];
    }
    CrawlerBot& crawler(int i) {
        return crawlers_[static_cast<std::size_t>(i)];
    }
    const CrawlerBot& crawler(int i) const {
        return crawlers_[static_cast<std::size_t>(i)];
    }
    /// @brief The character starts here from now on, and is put here at once: what R and a fall out of the
    /// level bring it back to. Not part of a recording: a replay has the spawns its session began with.
    /// @param at The bottom centre of a batter's box; a Crawler is set on the ground below.
    void moveSpawn(CharacterRef who, prkos::math::Vec2 at);
    /// @brief Every Crawler built anew from `SessionTuning::crawlerDimensions`.
    void rebuildCrawlers();

    ControlAssignment& controls() {
        return controls_;
    }
    const ControlAssignment& controls() const {
        return controls_;
    }
    /// @return Whether the source's commands reach no character: it changed to one that does not take them
    /// yet (SessionSetup::sourceThatWaits). `controls()` names the new one already.
    bool waiting(int source) const;
    /// @brief The character the waiting source changed to takes its commands from the next frame on.
    void handOver();
    const PlayActions& actions() const {
        return actions_;
    }
    /// @brief From the next fixed step on `writer` alone commands the character: a player's keys do nothing
    /// to it. `PuppetMaster` ends when a control source changes to the character. Not part of a recording.
    /// @throws std::invalid_argument for an unknown character, no writer, `Player` (see commandByPlayer), or
    /// `Test` in a session that is no experiment.
    void commandBy(CharacterRef who, CommandSource source, CommandWriter writer);
    /// @brief The character is the player's again: its control source commands it while it drives it.
    void commandByPlayer(CharacterRef who);
    /// @return What commands the character now.
    CommandSource commandSource(CharacterRef who) const;

    // ---- seeds and things
    Seeds& seeds() {
        return seeds_;
    }
    const Seeds& seeds() const {
        return seeds_;
    }
    Strikeables& strikeables() {
        return things_;
    }
    /// @param aim Up (+1), down (-1) or straight ahead (0); none: as the keys are now.
    /// @return The thing batter `index` hits if she swings now, and where it would fly.
    std::optional<Launch> launchOf(int index, std::optional<int> aim = {}) const;
    /// @return Where batter `index`, who is in the air, comes down if her keys stay as they are; none when
    /// that takes longer than `withinSeconds`, or while she stands. A copy of her is stepped ahead by the
    /// rules, so it costs as much as so many seconds of her movement.
    std::optional<LandingAhead> landingAhead(int index, double withinSeconds) const;
    /// @return How a swing of batter `index` aims now, for a tool that draws it.
    AimPicture aimPictureOf(int index) const;
    /// @brief A Crawler throws a seed to a batter (the throw action does this for the source's Crawlers,
    /// to the nearest batter). @return The seed's id, or 0 when the batter is too far.
    std::uint32_t throwSeed(int crawler, int batter);

    // ---- the frame's results
    std::span<const PlayEvent> events() const {
        return events_;
    }
    std::uint64_t fixedSteps() const {
        return stepCount_;
    }
    double simulatedSeconds() const {
        return simSeconds_;
    }
    /// @return The drawn moment's place between the last two fixed steps, 0..1.
    double stepShare() const {
        return accumulator_ / prkos::platformer::fixedStepSeconds;
    }
    const Arena& arena() const {
        return *arena_;
    }
    const SessionTuning& tuning() const {
        return *tuning_;
    }

private:
    /// @brief A program that commands a character; `source` is Player while none does.
    struct Program {
        CommandSource source = CommandSource::Player;
        CommandWriter writer;
        CharacterButtons asked; ///< In the last fixed step.
    };
    Program& program(CharacterRef who);
    const Program& program(CharacterRef who) const;
    bool has(CharacterRef who) const {
        return who.index >= 0 &&
               who.index < (who.kind == CharacterKind::Batter ? batterCount() : crawlerCount());
    }
    /// @brief Forget what was pressed for a character and has not moved it yet.
    void dropPresses(CharacterRef who);
    /// @brief Ask every program for this fixed step's commands, then hand them to the characters.
    // The parts of `step`, in their order.
    void readSources(std::span<const prkos::input::ActionFrame> sources);
    std::optional<CharacterRef> drivenNow(int source, const prkos::input::ActionFrame& keys);
    void throwFrom(int source);
    /// @return Seconds from one visual sample of a batter's layers to the next.
    double runSteps(double dt);
    void stepCrawler(std::size_t index, double seconds);
    void poseAll(double dt, double sampleSeconds);
    void strikeAllSeeds(double dt);

    void askPrograms();
    /// @brief The character back at its spawn.
    void toSpawn(CharacterRef who);
    bool overlap(const Batter& b, const CrawlerBot& c) const;
    void changePlaces(CharacterRef before, CharacterRef after);
    void stepDepth();
    prkos::animator::Overlay batterOverlay(prkos::math::Vec2 at) const;
    void animateBatter(int index, double dt, double sampleSeconds, double alpha);
    MeetWorld meetWorld(const Batter& b) const;
    StrikeRules strikeRules() const;
    /// @brief The swing's part of a fixed step: what it hits, and its events.
    void swingStep(int index);

    const Arena* arena_;
    const SessionTuning* tuning_;
    const SeedKinds* kinds_;
    prkos::platformer::Level level_;
    prkos::biped::Body rig_;
    PlayActions actions_;
    ControlAssignment controls_;
    std::vector<ControlReader> readers_;
    std::vector<std::optional<CharacterRef>> drivenBefore_; ///< By each source, in the last frame.
    std::vector<Program> batterPrograms_, crawlerPrograms_;
    bool experiment_ = false;
    int sourceThatWaits_ = -1;
    CommandGate gate_; ///< Of the source that waits.
    bool handedOver_ = false;
    std::vector<std::unique_ptr<Batter>> batters_;
    std::vector<CrawlerBot> crawlers_;
    std::vector<CharacterButtons> crawlerButtons_;
    Seeds seeds_;
    Strikeables things_;
    std::vector<PlayEvent> events_;
    std::vector<std::uint32_t> struck_;
    double accumulator_ = 0;
    std::uint64_t stepCount_ = 0;
    double simSeconds_ = 0;
    double realMs_ = 0;
    TimingTuning lastTiming_;
};

/// @brief Step a session through recorded frames.
void replay(Session& session, std::span<const RecordedFrame> frames);

} // namespace seedAndSprocket::play
