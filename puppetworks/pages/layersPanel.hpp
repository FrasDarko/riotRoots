/// @file
/// @brief The panels of the batter's layered animation: on or off, its layers, its file and its numbers.
/// @details What it edits is the `Animation` of the shared tuning, so every page and every batter on the
/// course goes by it at once. The file is the game's too (`--animation`, `--practice`).
///
/// @code
///   LayersPanel panel(*context.tuning);
///   panel.draw(&bench.costs());                     // every frame, in the page's column of panels
///   panel.numbers();                                // every number, a heading for each section
/// @endcode
#pragma once
#include "prkos/motion/layers/layerCosts.hpp"
#include "workbench/sharedTuning.hpp"

#include <string>
#include <string_view>

namespace puppetworks {
class LayersPanel {
public:
    /// @param shared Borrowed.
    explicit LayersPanel(SharedTuning& shared);
    /// @param costs What the layers of the pose drawn took, to be shown beside them; none where a page has
    /// not measured any.
    void draw(const prkos::layers::LayerCosts* costs = nullptr);
    void numbers();

private:
    void list(const prkos::layers::LayerCosts* costs);
    void file();

    SharedTuning& shared_;
    prkos::layers::LayerCosts usual_; ///< Of the last frames, steady enough to read.
    char path_[512]{};
    bool follows_ = false; ///< The file is written again at every change.
    std::string written_;  ///< Its text as last written or opened.
    std::string message_;
};
} // namespace puppetworks
