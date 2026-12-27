/// @file
/// @brief A tab of Puppetworks: what every page is given and what it does each frame, and the list of
/// pages the window shows.
/// @details The shell (app/shell.cpp) owns the window, the renderer and the skins, makes the pages once
/// (`makePages`) and every frame calls `frame` on the one whose tab is open, inside that tab's content
/// region. Only that page draws, so the renderer's one model picture per frame is its view's.
///
/// Adding a page is a header and a source in this folder and one line in
/// pages.cpp; nothing else knows the list. The page's `name` is what `--page` takes.
///
/// @code
///   class ExamplePage final : public puppetworks::Page {
///   public:
///       explicit ExamplePage(puppetworks::PageContext& context);
///       std::string_view name() const override { return "example"; }
///       std::string_view title() const override { return "Example"; }
///       void frame(const puppetworks::PageFrame& frame) override;   // ImGui widgets, a CharacterView
///   };
///   // pages.cpp, in makePages:
///   pages.push_back(std::make_unique<ExamplePage>(context));
/// @endcode
#pragma once
#include "prkos/input/devices.hpp"

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::paint {
class PainterlyRenderer;
}

namespace seedAndSprocket::stage {
class Wardrobe;
class Machines;
} // namespace seedAndSprocket::stage

namespace puppetworks {
namespace stage = seedAndSprocket::stage;

struct SharedTuning;
class Playback;

/// @brief What the shell gives every page when it is made. Outlives the pages.
struct PageContext {
    SDL_Renderer* renderer = nullptr;                   ///< The window's compositor.
    prkos::paint::PainterlyRenderer* painter = nullptr; ///< The GPU renderer; null without a GPU.
    stage::Wardrobe* wardrobe = nullptr;                ///< The batter's skins, shared by every page.
    stage::Machines* machines = nullptr;                ///< The Crawlers' skins, shared by every page.
    SharedTuning* tuning = nullptr;                     ///< The tuning the Curves and Course pages share.
    Playback* playback = nullptr;                       ///< The window's speed and pause: every page's time.
    std::string assets;                                 ///< The staged assets folder.
    std::string course;                                 ///< `--course`: what the Course page starts on.
    std::string strip;                                  ///< `--strip`: where the Layers page saves one.
    bool demo = false;                                  ///< `--demo`: a page plays its scripted demo.
};

/// @brief One frame of the open page.
struct PageFrame {
    /// Since the last frame (1/60 s in `--frames` runs), by the clock on the wall: a camera goes by it. What
    /// plays goes by `PageContext::playback`.
    double seconds = 0;
    const prkos::input::Devices* devices = nullptr; ///< The keyboard and gamepads.
    bool keyboardFree = true;                       ///< No text field has the keyboard.
};

class Page {
public:
    virtual ~Page() = default;
    /// @return The page's name for `--page`: lower case, one word.
    virtual std::string_view name() const = 0;
    /// @return Its tab's title.
    virtual std::string_view title() const = 0;
    /// @brief Draw the page into the current ImGui window's content region and advance what it runs.
    virtual void frame(const PageFrame& frame) = 0;
};

/// @return Every page, in their tabs' order.
std::vector<std::unique_ptr<Page>> makePages(PageContext& context);

} // namespace puppetworks
