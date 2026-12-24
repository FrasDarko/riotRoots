// Exercise the real workbench with a software compositor and isolated, disposable documents.
#include "app/layout.hpp"
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "toolkit/uiContext.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
using namespace michelsonMorley;
namespace fs = std::filesystem;

void check(bool ok, const char* message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

void settle(Workbench& bench) {
    bench.store().settle();
    bench.update(0);
}

void exercise(SDL_Window* window, SDL_Renderer* renderer, const fs::path& root) {
    toolkit::UiContext ui(window, renderer, {.keyboardNavigation = false});
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigInputTrickleEventQueue = false;
    WorkbenchSetup setup{.contentRoot = root / "assets",
                         .localFolder = root / "local",
                         .sessionFile = root / "local/session.json",
                         .renderer = renderer};
    fs::create_directories(setup.contentRoot / "effects");
    const std::string scene = "michelsonMorley/scenes/neutral.scene.json";
    fs::create_directories(setup.contentRoot / "michelsonMorley/scenes");
    check(replaceFile(setup.contentRoot / scene, writeScene(newScene("neutral", "Neutral")), std::nullopt)
                  .status == WriteStatus::Written,
          "could not prepare scene");
    EditorSession session;
    session.previewWidth = 160;
    session.previewHeight = 90;
    {
        Workbench bench(setup, session);
        auto& preview = bench.preview();
        preview.view.renderer = Renderer::Cpu;
        preview.setQuality({.profile = prkos::aether::Profile::Low});
        auto frame = [&] {
            ui.begin(1, 1);
            bench.update(0);
            drawWindow(bench, ui);
            ui.finish();
            SDL_RenderPresent(renderer);
        };
        const auto sceneId = bench.open(scene);
        settle(bench);
        check(preview.mode() == PreviewMode::Scene && bench.saveTarget() == sceneId, "open scene");
        const auto a = bench.newEffect();
        settle(bench);
        check(bench.saveTarget() == a && bench.selection().has("emitters[main]"), "new effect focus");
        Document& doc = *bench.store().find(a);
        check(doc.active() && preview.soloEffect() == doc.stableId() && preview.clock().step() > 0,
              "new effect has a valid preview");
        bench.save(a);
        settle(bench);
        check(!doc.modified(), "the initial save failed");

        // Add an effect light through the toolbar, including on an effect with no lights array.
        const auto original = doc.text();
        frame();
        frame();
        io.AddMousePosEvent(530, 43);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        settle(bench);
        frame();
        check(doc.modified() && doc.json() && doc.json()->find("/lights/0/overTime") &&
                  bench.selection().has("lights[flash]") && !doc.flags().previewOutdated,
              "add light did not select a valid flash");
        check(doc.undo() && doc.text() == original, "adding a light must be one undoable edit");
        settle(bench);
        frame();
        check(doc.redo() && doc.json() && doc.json()->find("/lights/0/alsoIn3D"), "redo lost the light");
        check(doc.undo() && doc.text() == original, "remove the test flash");
        bench.selection().only("emitters[main]");
        settle(bench);

        // Type a harmless JSON whitespace change inside the multiline editor. A local UI buffer
        // used to lose this edit on tab switch and even on a reported successful Save.
        frame();
        showEffectTab(bench.workspace(), 2);
        frame();
        frame();
        io.AddMousePosEvent(1265, 159);
        frame();
        io.AddMouseButtonEvent(0, true);
        frame();
        io.AddMouseButtonEvent(0, false);
        frame();
        io.AddInputCharactersUTF8(" ");
        frame();
        check(doc.modified() && doc.json() && !bench.requestQuit(), "text not tracked before quitting");
        bench.finishQuit(false);
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_S, true);
        frame();
        io.AddKeyEvent(ImGuiKey_S, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        settle(bench);
        check(!doc.modified() && readWholeFile(doc.path()).bytes == doc.text(), "Ctrl+S lost typed text");

        preview.clock().seekStep(24);
        preview.setOverride("solo", "rate", 0);
        preview.addEvent(PreviewAction::RemoveInstance, "solo");
        const auto b = bench.duplicate(a);
        settle(bench);
        check(bench.saveTarget() == b && preview.events().empty() && !preview.overrideOf("solo", "rate") &&
                  preview.clock().step() != 24,
              "copied preview mutations into another document");
        bench.save(b);
        settle(bench);
        bench.switchWorkspace("Scene");
        check(bench.saveTarget() == sceneId && preview.mode() == PreviewMode::Scene, "scene did not resume");
        check(bench.open(doc.relativePath()) == a && bench.saveTarget() == a &&
                  preview.mode() == PreviewMode::Solo && preview.events().size() == 1 &&
                  preview.clock().step() == 24 && bench.selection().has("emitters[main]"),
              "tab state lost");
        preview.resetScene();
        check(preview.events().empty() && !preview.overrideOf("solo", "rate"), "reset left temporary edits");
        const auto unsaved = bench.newEffect();
        bench.dialogs().closing = unsaved;
        bench.finishQuit(false);
        check(bench.store().find(unsaved) && !bench.quitting(), "cancelled close discarded work");
        bench.dialogs().closing = unsaved;
        bench.finishQuit(true);
        check(!bench.store().find(unsaved) && !bench.quitting(), "discard must close only its own tab");
        bench.focus(a);
        bench.switchWorkspace("Lighting");
        preview.clock().seekStep(12);
    }
    const auto restored = loadSession(setup.sessionFile);
    check(restored.has_value(), "session was not written");
    Workbench bench(setup, *restored);
    bench.preview().view.renderer = Renderer::Cpu;
    settle(bench);
    check(bench.preview().mode() == PreviewMode::Scene && bench.preview().baseScene().id == "neutral" &&
              bench.preview().clock().step() == 12 && bench.saveTarget() == bench.sceneDocument(),
          "lighting session did not restore the scene");
    bench.switchWorkspace("Effect");
    check(bench.preview().soloEffect() == "new-effect", "active effect lost during session restore");
    const auto missing = bench.open("effects/missing.json");
    settle(bench);
    check(!bench.store().find(missing) && bench.dialogs().error, "missing file opened as an edited tab");
    while (bench.saveTarget()) {
        bench.close(bench.saveTarget());
    }
    check(bench.preview().mode() == PreviewMode::Empty, "closed effect still playing");
}
} // namespace

int main() {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << SDL_GetError();
        return 1;
    }
    const auto root = fs::temp_directory_path() / ("mm-workflow-" + std::to_string(SDL_GetTicksNS()));
    SDL_Window* window = SDL_CreateWindow("Workflow", 1600, 940, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, "software") : nullptr;
    int status = 0;
    try {
        check(renderer != nullptr, SDL_GetError());
        check(fs::create_directory(root), "could not create isolated workspace");
        exercise(window, renderer, root);
        fs::remove_all(root);
    } catch (const std::exception& e) {
        std::cerr << e.what() << " (" << root << ")\n";
        status = 1;
    }
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}
