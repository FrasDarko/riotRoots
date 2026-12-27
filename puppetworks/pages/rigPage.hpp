/// @file
/// @brief The Rig page: the prototype's rig tool (tools/rig.html) on the engine - a named pose, the idle
/// or the walk and run, the facing and the style, the camera cheat and the joint limits, the
/// joint editor and the self tests, with the batter in her skin in the character view.
/// @details What it runs is `RigBench` (workbench/rigBench.hpp): generator, `biped::applyStyle`,
/// `biped::lookAt`, `biped::solve`, every frame. The self tests are the body's (`biped::selfTest`, at once)
/// and the gait's quality measures over five terrains (on a worker thread, listed when they are done).
///
/// Keys, as the prototype's: Space pause / play, Up / Down her speed, T turn, 1 / 2 / 3 pose / idle /
/// walk-run.
#pragma once
#include "pages/page.hpp"
#include "view/characterView.hpp"
#include "workbench/rigBench.hpp"
#include "workbench/rigChecks.hpp"

#include <future>
#include <string>
#include <vector>

namespace puppetworks {

class RigPage final : public Page {
public:
    explicit RigPage(PageContext& context);
    std::string_view name() const override {
        return "rig";
    }
    std::string_view title() const override {
        return "Rig";
    }
    void frame(const PageFrame& frame) override;

private:
    void keys(const PageFrame& frame);
    bool animation();
    bool facingAndStyle();
    void readings();
    bool advanced();
    void selfTests();
    bool jointEditor();

    Playback& playback_;
    RigBench bench_;
    CharacterView view_;
    std::vector<std::string> poses_;
    std::vector<Check> checks_;
    std::future<std::vector<Check>> quality_;
};

} // namespace puppetworks
