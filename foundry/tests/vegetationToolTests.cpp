// Exercise the real toolbar and the saved planting switch independently.
#include "editorDriver.hpp"
#include "prkos/platform/graphicsDevice.hpp"

namespace {
using namespace foundry::testing;
void click(EditorDriver& d, const std::string& label) {
    d.measure();
    requireThat(d.controls.contains(label), label.c_str());
    auto [x, y] = d.controls.at(label);
    d.click(x, y);
    d.frame();
}
void zoomGarden(EditorDriver& d) {
    using namespace prkos;
    GroundSurvey survey;
    survey.walks.push_back({u"garden", {{0, 0}, {24, 0}}});
    LevelVegetation planting;
    planting.library = "nursery.garden.json";
    planting.grass = planting.moss = false;
    const auto assets = platform::assetRoot();
    auto scene = paint::prepareVegetation(planting, 37, BuiltGround(survey, {}), assets, {});
    auto* screen = d.graphics->drawTarget();
    paint::VegetationRenderer renderer(d.graphics->gpuDevice(), screen, assets);
    renderer.upload(scene);
    Viewport viewport{960, 540, 960, 540};
    Camera camera{{12, -.45}, 1};
    auto frame = [&](double scale) {
        camera.zoom = 1;
        camera.zoom = scale / camera.pixelsPerMeter(viewport);
        scene.place(camera, viewport, 2.);
        auto* before = SDL_GetRenderTarget(screen);
        auto* image = renderer.draw(scene, camera, viewport);
        requireThat(image && SDL_GetRenderTarget(screen) == before, "Vegetation lost the canvas");
        return renderer.closeCount();
    };
    requireThat(!frame(30), "Distant view used individual 3D models");
    const auto count = frame(440);
    requireThat(count > 0 && count < scene.field.flowerCount, "Close view did not cull models");
    requireThat(frame(440) == count, "Stationary camera changed detail");
    requireThat(!frame(.25) && scene.view.coverage[size_t(vegetation::Plane::Ground)],
                "Coverage retained close roots");
    requireThat(frame(440) == count, "Zoom failed to restore models");
    camera.center = {-50, 0};
    requireThat(!frame(440), "Empty view retained close roots");
}
void run(EditorDriver& d) {
    d.settle();
    requireThat(!d.editor->vegetationShown(), "Preview must start hidden");
    zoomGarden(d);
    auto original = d.save();
    click(d, "Vegetation");
    d.settle();
    requireThat(d.editor->vegetationShown() && !d.editor->busy(), "Preview did not settle");
    requireThat(d.save() == original, "Preview changed document");
    click(d, "Vegetation settings");
    // Keep an inspectable frame of the planting controls beside this test's scratch level.
    d.editor->draw(*d.graphics, d.camera, d.viewport(), 1);
    auto* renderer = d.graphics->drawTarget();
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> panel(SDL_RenderReadPixels(renderer, nullptr));
    requireThat(panel && SDL_SavePNG(panel.get(), (d.level.parent_path() / "settings.png").string().c_str()),
                "Capture vegetation settings");
    SDL_RenderPresent(renderer);
    click(d, "Show in game");
    click(d, "Apply");
    d.settle();
    requireThat(d.save().at("vegetationV1").at("inGame") == true, "Game setting was not saved");
    click(d, "Vegetation");
    requireThat(!d.editor->vegetationShown() && !d.editor->busy(), "Cannot hide preview");
    requireThat(d.save().at("vegetationV1").at("inGame") == true, "Hiding preview unplanted level");
    click(d, "Vegetation settings");
    click(d, "Clear area...");
    d.measure();
    d.drag(d.x(23), d.y(5), d.x(29), d.y(9));
    d.settle();
    requireThat(d.save().at("vegetationV1").at("clearings").size() == 1, "Clearing was not recorded");
    d.undo(1);
    requireThat(!d.save().at("vegetationV1").contains("clearings"), "Could not undo clearing");
    d.undo(1);
    requireThat(d.save() == original, "Could not restore original planting");
    d.press(SDLK_P, SDL_SCANCODE_P);
    requireThat(!d.editor->vegetationShown(), "P did not hide vegetation");
    d.press(SDLK_P, SDL_SCANCODE_P);
    d.settle();
    requireThat(d.editor->vegetationShown() && d.editor->vegetationError().empty(),
                "P did not restore vegetation");
}
} // namespace
int main(int argc, char** argv) {
    return runEditorTest(argc, argv, "vegetation", "vegetation.json", run);
}
