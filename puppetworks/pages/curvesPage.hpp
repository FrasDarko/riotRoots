/// @file
/// @brief The Curves page: the movement's speed, jump and climb rhythm editors and its physics panel, with
/// the batter on a floor and a hill beside them, driven by the keyboard and moved by what is edited.
/// @details The movement being edited is the shared `MovementTuning` (workbench/sharedTuning.hpp) - the
/// Course page edits the same one - drawn by `MovementCards`, its engine model rebuilt from it after every
/// edit; "Defaults" on a chart or a group of the physics panel puts its numbers back. Nothing is written to
/// disk. The batter is the game's: a `platformer::Body` stepped by a
/// `FixedStepLoop` at the rules' step and posed by a `BipedAnimator` (workbench/playground.hpp), her actions
/// read from the keyboard and gamepads through `prkos::input`, or from the scripted demo (`--demo`, the
/// "Demo" button). Each chart shows where she is on its curve now (its live marker).
#pragma once
#include "pages/movementCards.hpp"
#include "pages/page.hpp"
#include "view/characterView.hpp"
#include "workbench/playground.hpp"
#include "workbench/sharedTuning.hpp"

#include <string>
#include <vector>

namespace puppetworks {

class CurvesPage final : public Page {
public:
    explicit CurvesPage(PageContext& context);
    std::string_view name() const override {
        return "curves";
    }
    std::string_view title() const override {
        return "Curves";
    }
    void frame(const PageFrame& frame) override;

private:
    void run(const PageFrame& frame);
    bool playback();
    void heads(ImVec2 at, ImVec2 size);

    SharedTuning& shared_;
    MovementCards cards_;
    Playground play_;
    CharacterView view_;
    std::vector<prkos::math::Vec2> ground_;

    prkos::input::Controls scripted_;
    prkos::input::ActionScript demo_;
    bool demoPlaying_ = false;
    double demoSeconds_ = 0;
    bool paused_ = false;
    double rate_ = 1;
    double followY_ = -1.8; ///< The picture's centre, metres: it follows her smoothly.
};

} // namespace puppetworks
