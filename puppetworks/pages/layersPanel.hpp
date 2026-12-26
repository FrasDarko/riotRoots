/// @file
/// @brief The panel of the batter's layered animation: on or off, and its file.
/// @details What it edits is the `Animation` of the shared tuning, so every page and every batter on the
/// course goes by it at once. The file is the game's too (`--animation`, `--practice`).
///
/// @code
///   LayersPanel panel(*context.tuning);
///   panel.draw();                                   // every frame, in the page's column of panels
/// @endcode
#pragma once
#include "workbench/sharedTuning.hpp"

#include <string>

namespace puppetworks {
class LayersPanel {
public:
    /// @param shared Borrowed.
    explicit LayersPanel(SharedTuning& shared);
    void draw();

private:
    void file();

    SharedTuning& shared_;
    char path_[512]{};
    bool follows_ = false; ///< The file is written again at every change.
    std::string written_;  ///< Its text as last written or opened.
    std::string message_;
};
} // namespace puppetworks
