/// @file
/// @brief The Layers page: the batter as the layered animation puts her together, one state at a time, with
/// the layers' switches and the numbers they go by.
/// @details What she shows is `LayerBench`'s (workbench/layerBench.hpp), put together by the game's own code.
/// The numbers are those of `prkos::layers::numbersOf`: a new one appears here by itself. They are the shared
/// tuning's, so the Course page plays with them, and a running game follows their file.
///
/// "Strike" plays a strike over any state, again and again, or holds it at a time from its contact, and draws
/// the bat's arc over her: its keys are dragged with the mouse (pages/arcEditor.hpp).
///
/// "Strip" saves twelve pictures of what is shown, shaded and as black silhouettes (`LayerStrip`): she is
/// drawn once for each, so it takes twelve frames.
///
/// `--demo` starts with a strike in a salto; `--strip` saves the strip of what the page starts with. Moving a
/// slider of the time or the turn pauses the window's playback. Keys: Space pauses and plays too.
#pragma once
#include "pages/arcEditor.hpp"
#include "pages/layersPanel.hpp"
#include "pages/page.hpp"
#include "view/characterView.hpp"
#include "view/stripSheet.hpp"
#include "workbench/layerBench.hpp"
#include "workbench/layerStrip.hpp"

#include <optional>
#include <string>

namespace puppetworks {

class LayersPage final : public Page {
public:
    explicit LayersPage(PageContext& context);
    std::string_view name() const override {
        return "layers";
    }
    std::string_view title() const override {
        return "Layers";
    }
    void frame(const PageFrame& frame) override;

private:
    void drivers();
    void strike();
    void strip();
    void show(const LayerBench& shown, ImVec2 size, bool alone);
    void takeStrip();

    Playback& playback_;
    prkos::layers::Animation& animation_; ///< The shared tuning's.
    LayersPanel panel_;
    LayerBench bench_;
    CharacterView view_;
    ArcEditor arcs_;
    std::optional<LayerStrip> strip_; ///< While one is taken.
    StripSheet sheet_;
    char stripPath_[512]{};
    std::string stripMessage_;
};

} // namespace puppetworks
