/// @file
/// @brief Scripted runs for pictures (`--demo <name>`): a few steps a person would take, played one per
/// frame through the same commands the panels send, so `--frames` and `--capture` can show a flow.
/// @details A demo is called at the start of every frame, before the workbench updates. It waits for
/// what it needs (a document to load, a preview result) by looking at the workbench's state, never by
/// sleeping, and says when it is done; captures are taken once the demo is done and the preview has the
/// result of the requested step.
///
/// Demos never save: their edits stay in the working copies (an automated run quits without asking).
///
/// | Name | What it does |
/// | --- | --- |
/// | `effect` | opens `effects/furnace-burst.json` in the Effect workspace, Preview Solo, goes to the flash
/// (step 9, or `--step`), raises the `power` parameter in the Artist inspector and waits for the new picture
/// | | `effect-fields` | the same flash; widens the sparks' `speed` in the Advanced inspector and shows their
/// colour curve in the Curves tab |
/// | `scene` | opens `michelsonMorley/scenes/fog-chamber.scene.json` in the Scene workspace, starts the burst
/// at 0 s, switches the full wall off and the three-slit variant on, pauses at the flash and selects it (tree
/// and Obstacle Inspector) | | `slit-wall` | the same flash with no wall; the Add Obstacle tool drags a Slit
/// Wall between the explosion and the right side (Inspect Lighting), the Select tool drags it in three steps,
/// each shown before the next | | `slit-wall-place` | `slit-wall` up to placing the wall |
/// | `lighting` | the Fog Chamber's three-slit wall at the flash in the Lighting workspace: channel Light
/// (raw R-HRC), the probe behind the wall at (3, 0) | | `compare` | the same flash: A ambient fog against B
/// R-HRC (and no medium) at the same step, split in the viewport | | `experiment` | the first experiment of
/// 06.3, steps 1 and 2 (the full wall and its measured check) |
///
/// @code
///   std::unique_ptr<Demo> demo = makeDemo("effect", options);   // null for an unknown name
///   // each frame, before Workbench::update:
///   demo->frame(bench);
///   if (demo->done() && bench.preview().settled()) { capture(); }
/// @endcode
#pragma once
#include "app/options.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
class Workbench;

class Demo {
public:
    virtual ~Demo() = default;
    /// @brief One frame of the script.
    virtual void frame(Workbench& bench) = 0;
    /// @return Whether the script has nothing more to do.
    virtual bool done() const = 0;
};

/// @return The demo of that name, or null.
std::unique_ptr<Demo> makeDemo(std::string_view name, const Options& options);
/// @return The names `makeDemo` knows.
std::vector<std::string> demoNames();
} // namespace michelsonMorley
