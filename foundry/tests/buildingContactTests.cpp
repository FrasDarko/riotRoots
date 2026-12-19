// Interface test of the traces buildings leave on the rock (prkos/procgen/terrainContact): they appear by
// themselves, follow a building that moves, leave nothing behind, and are never made again while nothing
// changes. It drives a hidden Foundry window with synthetic SDL input and compares what the canvas shows.
//
//   building_contact_tests <set-in-rock.json> <scratch folder>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"

#include <algorithm>
#include <vector>

namespace {
using namespace foundry::testing;

/// The middle of the canvas, in pixels: without the panels, the minimap and the messages at its edges. Kept
/// in the scratch folder under its name, to look at when a comparison fails.
std::vector<Uint32> picture(EditorDriver& d, const char* name) {
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(56), d.y(8)); // into the open air: nothing selected, nothing lit up under the pointer
    d.settle();
    d.editor->draw(*d.graphics, d.camera, d.viewport(), 1);
    const float width = 560, height = 300;
    const SDL_Rect area{int(d.centreX - width / 2), int(d.centreY - height / 2), int(width), int(height)};
    const prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> read(
        SDL_RenderReadPixels(d.graphics->drawTarget(), &area));
    requireThat(read != nullptr, "the canvas can be read");
    const prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> rgba(
        SDL_ConvertSurface(read.get(), SDL_PIXELFORMAT_RGBA32));
    requireThat(rgba != nullptr, "the canvas can be converted");
    SDL_SavePNG(rgba.get(), (d.level.parent_path() / (std::string(name) + ".png")).string().c_str());
    std::vector<Uint32> out;
    for (int y = 0; y < rgba->h; ++y) {
        const auto* row =
            reinterpret_cast<const Uint32*>(static_cast<const Uint8*>(rgba->pixels) + y * rgba->pitch);
        out.insert(out.end(), row, row + rgba->w);
    }
    return out;
}

/// The level with the hall moved, as it was saved, and what the first editor showed of it.
struct Moved {
    std::string level;
    prkos::Camera camera;
    std::vector<Uint32> picture;
};

void run(EditorDriver& d, Moved& kept) {
    using View = foundry::LevelEditor::ContactView;
    d.settle();
    d.measure();
    d.camera.center = {44, 14}; // the hall, near enough to see what lies along its edges
    while (d.scale > 0 && d.scale < 24) {
        d.wheel(float(d.centreX), float(d.centreY), 1);
        d.measure();
    }
    requireThat(d.scale > 0, "the canvas reports its transform");
    requireThat(d.contactBuilds > 0, "the traces are made by themselves");

    // Shown and hidden: they can be seen, and hiding them leaves nothing.
    const auto shown = picture(d, "shown");
    d.editor->showContacts(View::Off);
    const auto without = picture(d, "without");
    requireThat(shown != without, "the traces can be seen");
    d.editor->showContacts(View::On);
    requireThat(picture(d, "shown-again") == shown, "shown again they are the same");

    // Nothing is made while nothing changes, nor when only the view does.
    const int made = d.contactBuilds;
    for (int i = 0; i < 30; ++i) {
        d.frame();
    }
    d.wheel(float(d.centreX), float(d.centreY), 1);
    d.wheel(float(d.centreX), float(d.centreY), -1);
    d.settle();
    d.measure();
    requireThat(d.contactBuilds == made, "idle frames and the camera make no traces");

    // A hall moved and moved back: the picture of the beginning, with nothing left where it was.
    const auto before = picture(d, "before");
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(46), d.y(14), d.x(49), d.y(14));
    const auto moved = picture(d, "moved");
    requireThat(d.contactBuilds > made, "a moved building gets new traces");
    requireThat(moved != before, "the moved building is drawn where it is");
    const auto saved = d.save();
    const auto& rooms = saved.at("buildingsV1").at("rooms");
    requireThat(std::ranges::any_of(rooms, [](const Json& r) { return r.at("left") == 43.; }),
                "the hall was moved by three metres");

    kept = {d.level.string(), d.camera, moved};

    d.undo(1);
    requireThat(picture(d, "undone") == before, "undo gives the first picture back");
}
/// The moved level opened afresh: repainting only what changed left nothing out.
void runAfresh(EditorDriver& d, const Moved& kept) {
    d.settle();
    d.camera = kept.camera;
    d.frame();
    d.measure();
    requireThat(picture(d, "afresh") == kept.picture, "a fresh start gives the same picture");
}
} // namespace

int main(int argc, char** argv) {
    Moved moved;
    const int first = runEditorTest(argc, argv, "building contacts", "building-contacts.json",
                                    [&](EditorDriver& d) { run(d, moved); });
    if (first != 0) {
        return first;
    }
    char* again[]{argv[0], moved.level.data(), argv[2]};
    return runEditorTest(3, again, "building contacts afresh", "building-contacts-afresh.json",
                         [&](EditorDriver& d) { runAfresh(d, moved); });
}
