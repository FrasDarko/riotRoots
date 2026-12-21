// The workspaces in the switch's order. Effect is built; Scene, Lighting and Performance share the viewport,
// the transport and the preview already and say what their own panels will hold (the next work adds them:
// see app/workbench.hpp, "Adding a workspace's panels and viewport tools").
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"

#include <imgui.h>

namespace michelsonMorley {
namespace {
class PlannedWorkspace final : public Workspace {
public:
    PlannedWorkspace(const char* label, DocumentKind saved, const char* reason, const char* leftPanel,
                     const char* rightPanel, const char* bottomPanel)
        : title(label), kind(saved), why(reason), leftText(leftPanel), rightText(rightPanel),
          bottomText(bottomPanel) {
        tools.push_back(makePanTool());
    }
    const char* name() const override {
        return title;
    }
    DocumentKind saves() const override {
        return kind;
    }
    void left(Workbench& bench) override {
        drawNotBuilt(leftText, why);
        ImGui::Separator();
        drawLibrary(bench);
    }
    void right(Workbench& bench) override {
        (void)bench;
        drawNotBuilt(rightText, why);
    }
    void bottom(Workbench& bench) override {
        (void)bench;
        drawNotBuilt(bottomText, why);
    }

private:
    const char* title;
    DocumentKind kind;
    const char* why;
    const char* leftText;
    const char* rightText;
    const char* bottomText;
};
} // namespace

std::vector<std::unique_ptr<Workspace>> makeWorkspaces() {
    std::vector<std::unique_ptr<Workspace>> spaces;
    spaces.push_back(makeEffectWorkspace());
    spaces.push_back(std::make_unique<PlannedWorkspace>(
        "Scene", DocumentKind::Scene,
        "The studio's scene model, obstacles and masks are done; their panels and viewport tools come next. "
        "The viewport, transport and preview here are the shared ones.",
        "The scene tree: instances, lights, fog and obstacles",
        "The Scene, Instance, Obstacle and Light inspectors",
        "The scene-level timeline: instance starts, tracks"));
    spaces.push_back(std::make_unique<PlannedWorkspace>(
        "Lighting", DocumentKind::Scene,
        "The channel selector above the viewport works already; the switches, the probe and A/B come next.",
        "Contributions and their switches (R-HRC, fog, emission, bloom)",
        "The pixel probe and the profile's passes", "A/B comparison of the same step"));
    spaces.push_back(std::make_unique<PlannedWorkspace>(
        "Performance", DocumentKind::Profile, "The studio's measurement runs exist; their panels come next.",
        "Measurement setups", "The profile and its budget",
        "Live graphs of CPU step and render times (GPU N/A) and the percentile table"));
    return spaces;
}
} // namespace michelsonMorley
