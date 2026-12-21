// The workspaces in the switch's order. Effect, Scene and Performance are built; Lighting shares the
// viewport, the transport and the preview already and says what its own panels will hold (the next work adds
// them: see app/workbench.hpp, "Adding a workspace's panels and viewport tools").
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/performance.hpp"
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
    spaces.push_back(makeSceneWorkspace());
    spaces.push_back(std::make_unique<PlannedWorkspace>(
        "Lighting", DocumentKind::Scene,
        "The channel selector above the viewport works already; the switches, the probe and A/B come next.",
        "Contributions and their switches (R-HRC, fog, emission, bloom)",
        "The pixel probe and the profile's passes", "A/B comparison of the same step"));
    spaces.push_back(makePerformanceWorkspace());
    return spaces;
}
} // namespace michelsonMorley
