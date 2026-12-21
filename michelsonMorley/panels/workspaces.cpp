// The workspaces in the switch's order: Effect, Scene, Lighting and Performance. Each is built in its own
// file over the shared viewport, transport and preview (see app/workbench.hpp, "Adding a workspace's panels
// and viewport tools").
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/performance.hpp"

namespace michelsonMorley {
std::vector<std::unique_ptr<Workspace>> makeWorkspaces() {
    std::vector<std::unique_ptr<Workspace>> spaces;
    spaces.push_back(makeEffectWorkspace());
    spaces.push_back(makeSceneWorkspace());
    spaces.push_back(makeLightingWorkspace());
    spaces.push_back(makePerformanceWorkspace());
    return spaces;
}
} // namespace michelsonMorley
