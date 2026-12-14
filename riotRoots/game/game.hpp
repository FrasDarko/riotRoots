/// @file
/// @brief The game session: window, level, simulation loop and drawing.
/// @details The loop separates simulation from drawing. Simulation advances in fixed steps of
/// 1/120 s, so game logic is deterministic and independent of the frame rate; drawing happens once
/// per displayed frame and interpolates between the last two simulated states.
///
/// @code
///   riotRoots::Options options = riotRoots::parseOptions(argc, argv);
///   riotRoots::Game game(options);
///   return game.run();              // returns the process exit code when the window closes
/// @endcode
#pragma once
#include "game/freeCamera.hpp"
#include "game/options.hpp"
#include "game/world.hpp"
#include "riot/platform/graphicsDevice.hpp"
#include "riot/platform/window.hpp"
#include "riot/render/terrainLayer.hpp"

#include <vector>

namespace riotRoots {
/// @brief Owns everything that lives for one run of the game.
/// @details Members are declared in dependency order: the video session outlives the window, the
/// window outlives the graphics device, and the renderer is destroyed before the device.
class Game {
public:
    /// @brief Open the window, create the renderer and load the level.
    /// @throws std::runtime_error when no GPU is available or the level cannot be loaded.
    explicit Game(const Options& options);
    /// @brief Run until the window closes or the requested number of frames has been shown.
    /// @return Zero on a normal exit.
    int run();

private:
    /// Fixed simulation step in seconds.
    static constexpr double stepSeconds = 1.0 / 120.0;
    /// A long stall (debugger, window drag) must not be simulated in one burst afterwards.
    static constexpr double longestFrameSeconds = 0.25;
    /// A bounded run (`--frames`) waits this long for background loading before counting frames anyway.
    static constexpr double loadingAllowanceSeconds = 30;

    bool handleEvents();
    void simulate(double seconds);
    /// @return False while the picture is incomplete because materials are still loading.
    bool draw(double alpha);
    void reportTimings() const;

    Options options;
    riot::platform::VideoSession video;
    riot::platform::Window window;
    riot::platform::GraphicsDevice graphics;
    riot::paint::PainterlyRenderer painter;
    riot::paint::TerrainLayer terrainLayer;
    riot::paint::TerrainLayer earthLayer; ///< The rock laid over the rooms, drawn after them.
    World world;
    FreeCamera camera;
    std::vector<double> frameMs; ///< One entry per counted frame, for the timing report.
    double loadingSeconds{};     ///< Time spent showing incomplete frames, see loadingAllowanceSeconds.
};
} // namespace riotRoots
