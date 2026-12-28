/// @file
/// @brief The plants of a loaded level: made ready on another thread, brushed by the characters, drawn.
/// @details The scene and its renderer are open to the Grass Lab (grassLab.hpp), which changes them. A level
/// without plants has neither, and nothing here does anything then.
///
/// @code
///   Plants plants(options, world, levelArena, graphics);
///   plants.begin(options);                                  // beside the rest of the loading
///   plants.finish([&] { loading.refresh(); });
///   plants.brush(session, frameSeconds);                    // after every frame of play
///   plants.drawBehind(level, session, view, viewport, seconds, look);
///   painter.draw(view, viewport, look, false, level, cast.instances());
///   plants.drawBefore(level, view, viewport);
/// @endcode
#pragma once
#include "arena/levelArena.hpp"
#include "game/options.hpp"
#include "game/world.hpp"
#include "play/session.hpp"
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/runtime/vegetationScene.hpp"

#include <functional>
#include <future>
#include <memory>
#include <optional>

namespace seedAndSprocket {
class Plants {
public:
    /// @brief All of them are borrowed; the options are read whenever the plants are drawn.
    Plants(const Options& chosen, const World& level, const arena::LevelArena& levelGround,
           const prkos::platform::GraphicsDevice& device)
        : options(chosen), world(level), ground(levelGround), graphics(device) {}

    /// @brief Begin to prepare the level's plants on another thread.
    void begin(const Options& request);
    /// @brief Wait for them and take them to the GPU, on the main thread.
    /// @param meanwhile Called about sixty times a second while it waits.
    void finish(const std::function<void()>& meanwhile);
    /// @brief The level's plants as `request` wants them, prepared on another thread; it touches no GPU.
    /// @return Not valid when the level has none.
    std::future<prkos::paint::VegetationScene> prepare(const Options& request) const;

    /// @brief The characters stir the grass they went through in this frame.
    void brush(const play::Session& session, double frameSeconds);
    /// @brief What the painter draws with the level: the grass, and the plants behind the characters.
    /// @param level Takes them; it borrows them until the next call.
    /// @param seconds Of the wind.
    void drawBehind(prkos::paint::Backdrop& level, const play::Session& session, const prkos::Camera& view,
                    const prkos::Viewport& viewport, double seconds, const prkos::paint::Appearance& look);
    /// @brief The plants before the characters, over the finished picture.
    void drawBefore(const prkos::paint::Backdrop& level, const prkos::Camera& view,
                    const prkos::Viewport& viewport);
    /// @return What drawing the grass took in the last picture; nothing without plants.
    prkos::paint::GrassStats stats() const;

    std::optional<prkos::paint::VegetationScene> scene;
    std::unique_ptr<prkos::paint::VegetationRenderer> renderer; ///< With `scene`.
    Uint64 begunNs{};                                           ///< When preparing them began.
    double brushMs{}, drawMs{};                                 ///< What the last frame's took of the CPU.

private:
    /// Options::grassMode and the meadow's switches.
    void setMode();
    void logSizes() const;
    /// Moving characters press the plants before them aside.
    void bend(const play::Session& session);

    const Options& options;
    const World& world;
    const arena::LevelArena& ground;
    const prkos::platform::GraphicsDevice& graphics;
    std::future<prkos::paint::VegetationScene> preparing;
    prkos::paint::GrassPass pass;
};
} // namespace seedAndSprocket
