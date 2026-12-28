/// @file
/// @brief The game session: window, level, the play session in it, simulation loop and drawing.
/// @details The loop separates simulation from drawing. Simulation advances in fixed steps of
/// 1/120 s, so game logic is deterministic and independent of the frame rate; drawing happens once
/// per displayed frame and interpolates between the last two simulated states. The characters are one
/// `play::Session` on the level's ground (`arena::LevelArena`): each frame it is given the keyboard's and
/// the gamepad's actions, which run it in fixed steps of its own, and `stage::Cast` turns it into model
/// instances the renderer lights and shadows with the level. The camera is the director's
/// (`director::Director`): it follows the character the keyboard drives, or flies free (V); a click puts that
/// character, and its spawn, where it points. The moon stays low by default. DayCycle can also advance with
/// play. Lanterns hang along the ground and the batter shines light from her eyes (Lanterns).
///
/// @code
///   seedAndSprocket::Options options = seedAndSprocket::parseOptions(argc, argv);
///   return seedAndSprocket::Game::run(options); // keeps the window across level changes
/// @endcode
#pragma once

#ifdef PRKOS_ATLAS
#include "atlas/runtime.hpp"
#endif
#include "arena/levelArena.hpp"
#include "director/director.hpp"
#include "director/route.hpp"
#include "enemies/enemies.hpp"
#include "game/batTrail.hpp"
#include "game/dayCycle.hpp"
#include "game/enemyEffects.hpp"
#include "game/fileWatch.hpp"
#include "game/film.hpp"
#include "game/lanterns.hpp"
#include "game/launchTrail.hpp"
#include "game/loadingScreen.hpp"
#include "game/notice.hpp"
#include "game/options.hpp"
#include "game/quality.hpp"
#include "game/runReport.hpp"
#include "game/world.hpp"
#include "play/session.hpp"
#include "practice/practice.hpp"
#include "prkos/input/controls.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/inputDevices.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/atmosphere.hpp"
#include "prkos/render/backdrop.hpp"
#include "prkos/render/terrainLayer.hpp"
#include "prkos/runtime/levelLamps.hpp"
#include "prkos/runtime/vegetationScene.hpp"
#include "prkos/sokrat/lightSteps.hpp"
#include "stage/cast.hpp"
#include "view/launchSketch.hpp"

#include <array>
#include <functional>
#include <future>
#include <optional>
#include <string_view>
#include <vector>

namespace seedAndSprocket {
/// @brief One game session per level. The window and device live across sessions.
class Game {
public:
    /// @brief Open the window and run until it closes or the requested number of frames has been shown.
    /// @throws std::runtime_error when no GPU is available or the level cannot be loaded.
    /// @return Zero on a normal exit; 3 when a route had holes that were not allowed (Options::requireCover).
    static int run(Options launch);

private:
    Game(const Options& requested, prkos::platform::Window& display, prkos::platform::GraphicsDevice& device,
         std::unique_ptr<World> prepared, LoadingScreen& loading);
    int runWorld(LoadingScreen& loading);
    /// Fixed simulation step in seconds.
    static constexpr double stepSeconds = 1.0 / 120.0;
    /// A long stall (debugger, window drag) must not be simulated in one burst afterwards.
    static constexpr double longestFrameSeconds = 0.25;
    /// A bounded run (`--frames`) waits this long for the rock to be painted before counting frames anyway.
    static constexpr double loadingAllowanceSeconds = 30;
    /// Play begins once the coarse rock is ready, or after so long without it.
    static constexpr double coverAllowanceSeconds = 10;
    /// The longest a frame may take for 60 frames a second, milliseconds.
    static constexpr double targetFrameMs = 1000. / 60;
    /// Play shows at most so many frames a second (there is no vertical sync); a bounded run is not limited.
    static constexpr double frameLimitHz = 120;
    /// The rock round a character the view does not follow is painted for a change that soon: after what the
    /// view itself is foreseen to need (TerrainInterest::soonest).
    static constexpr double switchSeconds = 1;
    /// The way of the camera is told to the rock in places so many seconds apart (lookAlong).
    static constexpr double waySeconds = .12;
    /// The frame rate in the corner is worked out over so many seconds.
    static constexpr double frameRateSeconds = 0.5;

    bool handleEvents();
    /// Change the batter's outfit in place, keeping the session and its current pose.
    void switchSkin();
    /// @brief The last part of loading: until something stands in for every tile of rock that will be late
    /// (TerrainLayer::covered), so that play never shows a hole. It does not wait for the detail, nor for
    /// ever.
    /// @return False when the window was closed meanwhile.
    bool coverGround(LoadingScreen& loading);
    /// One drawn frame of play: the actions of the keyboard (or the demo's script) and the gamepad run the
    /// session for `frameSeconds`, and the camera aims at the character the keyboard drives. Another
    /// character takes commands once the camera shows it (Session::handOver).
    void runSession(double frameSeconds);
    /// @return The plan that lights the insides of the buildings; empty: none does.
    std::filesystem::path lightingFile() const;
    /// @return The level's own lamps, then those the plan hangs, read anew.
    /// @throws std::runtime_error or std::invalid_argument when the plan cannot be read.
    std::vector<prkos::paint::Lamp> levelLamps() const;
    /// @brief Hang the lamps by the plan as its file is now; a file with a mistake changes nothing.
    void rereadLighting();
    /// @brief The character the keyboard drives starts at this point of the level from now on, and stands
    /// there; the camera follows it again. Nothing happens over the pit.
    bool practiceKey(SDL_Keycode key, bool repeat);
    void startAt(prkos::WorldPoint point);
    /// @return The middle of a character, a little above its feet, within the level.
    prkos::WorldPoint lookPoint(play::CharacterRef who) const;
    /// @return A character as the director sees it: how it moves and where it lands.
    director::Subject subjectOf(play::CharacterRef who) const;
    /// @brief Tell the director whom the keyboard drives.
    void followDriven();
    /// @brief List where the camera will be on its way to another place, for the rock to be painted along it.
    void lookAlong();
    /// @brief List where the view goes next, for the rock to be painted there too: where the camera is on its
    /// way to, the character the switch key would change to and, while the camera flies free, the one it
    /// would come back to.
    void lookElsewhere();
    void simulate(double seconds);
    /// @brief Take the light of this frame, once for all that is made and drawn in it: the sky's, and the way
    /// its shadows are cast, which follows in steps (prkos::sokrat::LightSteps) in a view of `view`'s scale.
    void takeLight(const prkos::Camera& view, const prkos::Viewport& viewport);
    /// @return False while the picture is incomplete because rock is still being painted.
    bool draw(double alpha);
    /// @brief Play a film instead of the keys and save its pictures (film.hpp). @return The exit code.
    int shoot(const Film& film);
    /// @brief The characters alone on a plain ground, for a film's silhouettes and its view from above.
    bool drawAlone(double alpha);
    /// @brief Write how play stood after every frame (Options::playLog).
    void savePlay() const;
    /// @return The exit code of a route that has ended, once its report is written.
    int reportRoute() const;
    /// @return The batter whose eyes light the level. Prefer the one at the keyboard, then the first, or -1.
    int lanternCarrier() const;
    /// @brief Let the quality follow how long the frame took that was just shown.
    /// @param seconds What it stands for in play. @param workMs Making it, without the wait for the limit.
    void followLoad(double seconds, double workMs);
    /// @brief Count a frame that took `workMs` to make (without the wait for the frame limit), ended at
    /// `now`, for the frame rate in the corner.
    void countFrame(Uint64 now, double workMs);
    /// @brief Write the frame rate in the top left corner.
    void drawFrameRate(SDL_Renderer* renderer);
    void reportTimings() const;

    bool labKey(SDL_Keycode key);
    void reloadPlants();
    std::future<prkos::paint::VegetationScene> preparePlants(const Options& request);
    void labEdit(bool dense, bool reset = false);
    void startEdit();
    void labPoll();
    void labSave(bool load);
    void labReport() const;
    void labOverlay();
    void labShutter(int width, int height);
    struct Lab {
        int bridge = 0;
        bool fragmented = false, help = false, switchLevel = false, returning = false, walked = false;
        double cpu{}, latency{}, motionMs{};
        Uint64 editStart{}, warmup{};
        std::future<prkos::paint::GrassObject> job;
        size_t active{};
        bool editingDense{};
        Uint64 requested[2]{};
        std::optional<prkos::paint::GrassObject> pending;
        struct Measurement {
            double cpu, latency;
            prkos::paint::GrassStats stats;
            size_t shadows;
        };
        std::vector<Measurement> samples;
    } lab;
    Options options;
    prkos::platform::Window& window; ///< Borrowed from run() for this world.
    prkos::platform::GraphicsDevice& graphics;
    prkos::paint::PainterlyRenderer painter;
    prkos::paint::TerrainLayer terrainLayer;
    World world;
    prkos::render::Atmosphere air;
    prkos::aether::EffectLibrary effects;
    prkos::aether::EffectSystem particles;
    prkos::aether::ViewState previousFxView{};
    double effectsTime{};
    size_t frameId{}; ///< Shared with the recorder even when Aether skipped earlier frames.
    bool previousFx{};
    bool wideAtmosphere{};
    std::optional<double> fogOverride;
    double fogDensity() const;
    bool queuedFx{}, reportedFx{}, failedFx{};
    std::uint32_t manualBursts{};
    std::size_t particleContacts{};
    /// @param fire Without it only the shards of an enemy's end fly (EnemyEffects::fire).
    void emitEffect(std::string_view id, prkos::WorldPoint point, std::uint32_t seed, bool fire = true);
    void explodeAt(prkos::WorldPoint point);
    void playEffects();
    /// Mark the enemies in reach of the bat and those they would run into.
    void sketchLaunches();
    /// @brief Read the default movement (play/defaultMovement.hpp) and over it what the options name, and
    /// follow both: whatever is written last is in force.
    void followMovement();
    /// @brief Put the enemies into the level (Options::enemies).
    void placeEnemies();
    /// @return Whom the enemies in the picture go for, and that picture; none before one was shown.
    std::optional<enemies::Quarry> quarry() const;
    prkos::paint::AtmosphereLayer drawEffects(const prkos::Camera& view, const prkos::Viewport& viewport,
                                              const prkos::paint::GrassPass* grass);
    std::optional<prkos::paint::VegetationScene> vegetation;
    std::future<prkos::paint::VegetationScene> plantingJob;
    prkos::input::ActionScript crawlerScript;
    std::unique_ptr<prkos::paint::VegetationRenderer> vegetationRenderer;
    prkos::platform::InputDevices inputDevices;
    arena::LevelArena levelArena; ///< The level's ground and where characters start.
    play::SeedBehaviours behaviours;
    play::SeedKinds seedKinds;
    play::SessionTuning tuning;
    play::Session session;
    enemies::Enemies foes;            ///< Stepped within the session's fixed steps.
    std::optional<Practice> practice; ///< With Options::practice.
    CornerPanel cornerPanel;          ///< The text over the picture's corner.
    SliderPanel sliderPanel;          ///< The practice's numbers along the bottom.
    Notice notice;                    ///< What the player is told for a moment.
    std::vector<FileWatch> watches;   ///< The files of her movement (followMovement).
    EnemyEffects enemyEffects;
    stage::Wardrobe wardrobe; ///< The batter's skins on the GPU.
    stage::Machines machines; ///< The Crawler's.
    stage::SeedModels pods;
    stage::Cast cast;
    std::vector<prkos::input::Controls> controls; ///< One per control source: the keyboard, the first pad.
    std::array<prkos::input::ActionFrame, 2> actionFrames{};
    prkos::input::Controls scripted; ///< The demo's script, as source 0.
    prkos::input::ActionScript demoScript;
    double demoSeconds = 0;
    float windowDepthM = 0;                   ///< Depth of the rear wall, zero when no room has windows.
    std::optional<DayCycle> day;              ///< Fixed or moving sky, absent for authored level lighting.
    prkos::render::BackdropRenderer backdrop; ///< The sky and the far layers, with `day`.
    prkos::WorldPoint backdropHome{};         ///< Where the camera sees the layers as the file places them.
    /// @brief Read the numbers of the camera of play and follow their file.
    void followCamera();
    /// @brief Read the backdrop (Options::backdrop) and follow its file.
    void followBackdrop();
    prkos::sokrat::LightSteps shadowSteps; ///< When the day's shadows are cast anew.
    double shadowsMovedPx = 0;             ///< How far they moved in this frame when they were.
    LaunchTrails launchTrails;
    LaunchSketch launchSketch;
    std::vector<BatTrail> batTrails;  ///< By batter.
    std::optional<Lanterns> lanterns; ///< The lamps, when there are any.
    Quality quality;                  ///< How finely it is drawn.
    prkos::paint::Appearance look;    ///< How the level is drawn: its view, the sky's light and the lamps.
    bool lastFrameComplete = false;   ///< The last picture was complete (no rock was still being painted).
    director::Director camera;        ///< While it is flown (Director::fly) the characters stand.
    prkos::Camera shown;              ///< The view of the last picture: what a click points into.
    std::vector<prkos::paint::TerrainInterest> elsewhere; ///< Where the view may go next (lookElsewhere).
    std::vector<prkos::paint::TerrainWaypoint> way; ///< Where it is known to be from now on (lookAlong).
    bool switched = false;                    ///< The frame being made is the first of another character.
    std::optional<prkos::WorldPoint> clicked; ///< Where the next frame of play puts the character.
    std::vector<double> frameMs;              ///< One entry per counted frame, for the timing report.
    double loadingSeconds{};   ///< Time spent showing incomplete frames, see loadingAllowanceSeconds.
    double accumulator = 0;    ///< Seconds of play the simulation steps have still to go through.
    double simulatedSeconds{}; ///< What simulate() has stepped through so far.
    prkos::paint::TerrainLayerStats rock; ///< Of the last drawn frame.
    prkos::paint::RenderStats drawn;      ///< Of drawing that frame.
    std::optional<director::Route> route; ///< What leads the camera instead of the player.
    bool captured = false;                ///< The route's picture is saved.
    RunReport routeReport{double(options.width) * options.height,
                          targetFrameMs}; ///< The frames of the route.
    /// How play stood after every frame it played (Options::playLog).
    struct PlayMark {
        std::uint64_t fixedSteps{}, digest{}; ///< play::digestOf, of this frame and all before it.
        std::size_t events{};                 ///< How many things happened in this frame,
        std::uint64_t happened{};             ///< and a digest of them.
        std::uint64_t poses{}; ///< Of where every part of every character and seed stands, also out of view.
    };
    std::vector<PlayMark> playMarks;
    std::function<void(SDL_Renderer*)> photograph; ///< Called with a finished picture before it is shown.
    enum class Alone { No, Silhouettes, Above } alone = Alone::No; ///< How a film shows the characters.
    /// The frame rate and the keys in the corner while playing (F3 shows them): the frames since `since` and
    /// the work in them, the text of the last period.
    struct FrameRate {
        bool shown = false;
        Uint64 since{};
        int frames{};
        double workMs{}, worstMs{};
        std::array<char, 128> text{};
        std::array<char, 144> lighting{};
    } frameRate;
#ifdef PRKOS_ATLAS
    std::optional<director::Director> beforeFlight;
    atlas::Runtime diagnostics;
    std::filesystem::path loadingLevel;
    std::future<std::unique_ptr<World>> generation;
    std::unique_ptr<World> nextWorld;
    void pollLevel();
#endif
};
} // namespace seedAndSprocket
