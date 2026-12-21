// The Performance workspace (work order MM_10, MM_12): the Performance Lab's setup on the left, the Profile
// Inspector on the right, the passes table and the Lab's live graphs and percentile table in the bottom
// strip, Start / Cancel / Export in the toolbar. The profile follows and the Lab's end is seen every frame,
// whichever workspace is shown (`background`).
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/performance.hpp"
#include "panels/style.hpp"

#include <imgui.h>

namespace michelsonMorley {
namespace {
constexpr const char* workspaceName = "Performance";

class PerformanceWorkspace final : public Workspace {
public:
    PerformanceWorkspace() {
        tools.push_back(makePanTool());
    }
    const char* name() const override {
        return workspaceName;
    }
    DocumentKind saves() const override {
        return DocumentKind::Profile;
    }
    const char* inspectorLabel(const Workbench& bench) const override {
        (void)bench;
        return "Profile";
    }
    void background(Workbench& bench) override {
        profile.follow(bench);
        lab.follow(bench);
    }
    void left(Workbench& bench) override {
        lab.setup(bench, profile);
        ImGui::Spacing();
        if (ImGui::CollapsingHeader("Library")) {
            drawLibrary(bench);
        }
    }
    void right(Workbench& bench) override {
        profile.inspector(bench);
    }
    void bottom(Workbench& bench) override {
        if (ImGui::BeginTabBar("performance-bottom")) {
            const char* names[] = {"Passes (profile)", "Performance Lab"};
            for (int i = 0; i < 2; ++i) {
                const ImGuiTabItemFlags flags = chosen == i ? ImGuiTabItemFlags_SetSelected : 0;
                if (ImGui::BeginTabItem(names[i], nullptr, flags)) {
                    shown = i;
                    ImGui::EndTabItem();
                }
            }
            chosen = -1;
            ImGui::EndTabBar();
        }
        if (ImGui::BeginChild("performance-bottom-body", {0, 0}, ImGuiChildFlags_None)) {
            if (shown == 0) {
                profile.passes(bench);
            } else {
                lab.results(bench);
            }
        }
        ImGui::EndChild();
    }
    void toolbar(Workbench& bench) override {
        lab.commands(bench, profile, true);
    }

    ProfilePanel profile;
    LabPanel lab;
    int shown = 0;
    int chosen = -1; ///< A tab a demo asked for.
};

PerformanceWorkspace* performance(Workspace& workspace) {
    return dynamic_cast<PerformanceWorkspace*>(&workspace);
}
} // namespace

std::unique_ptr<Workspace> makePerformanceWorkspace() {
    return std::make_unique<PerformanceWorkspace>();
}

void showPerformanceTab(Workspace& workspace, int tab) {
    if (PerformanceWorkspace* w = performance(workspace)) {
        w->chosen = tab;
        w->shown = tab;
    }
}

void applyProfileMemory(Workspace& workspace, Workbench& bench, std::optional<std::uint64_t> bytes) {
    if (PerformanceWorkspace* w = performance(workspace)) {
        w->profile.applyMemory(bench, bytes);
    }
}

bool startShortSeries(Workspace& workspace, Workbench& bench, const std::string& effect,
                      std::vector<int> counts, int frames) {
    PerformanceWorkspace* w = performance(workspace);
    return w && w->lab.startShort(bench, w->profile, effect, std::move(counts), frames);
}

bool seriesEnded(const Workspace& workspace) {
    const auto* w = dynamic_cast<const PerformanceWorkspace*>(&workspace);
    return w && w->lab.hasReport() && !w->lab.running();
}
} // namespace michelsonMorley
