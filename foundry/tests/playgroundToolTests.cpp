// Interface test of Tools, Generate Playground: Generate out of reach without a profile and without a zone,
// Cancel, unsaved work asked about and kept, one zone generated over it, the same with the rulers set to
// something else, and the level saved, opened again and edited. It drives a hidden Foundry window with
// synthetic SDL input.
//
//   playground_tool_tests <empty.json> <scratch folder> <sample profile.json>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as skipped.
#include "editorDriver.hpp"

#include <string>

namespace {
using namespace foundry::testing;

bool shown(EditorDriver& d, const std::string& label) {
    d.frame();
    d.frame();
    d.measure();
    return d.controls.contains(label);
}
void press(EditorDriver& d, const std::string& label) {
    requireThat(shown(d, label), ("there is " + label).c_str());
    const auto [x, y] = d.controls[label];
    d.click(x, y);
    d.frame();
}
void openDialog(EditorDriver& d) {
    press(d, "Tools");
    press(d, "Generate Playground...");
    requireThat(shown(d, "Generate") && shown(d, "Two Buildings"), "the dialog is open");
}
void type(EditorDriver& d, const std::string& text) {
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = SDL_GetWindowID(d.window);
    e.text.text = text.c_str();
    d.send(e);
    d.frame();
}
/// The path of the level is asked for on its first save.
Json saveAs(EditorDriver& d, const std::filesystem::path& file) {
    std::filesystem::remove(file);
    d.key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, true, SDL_KMOD_LCTRL);
    d.press(SDLK_S, SDL_SCANCODE_S, SDL_KMOD_LCTRL);
    d.key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, false);
    d.frame();
    d.frame();
    type(d, file.string());
    d.press(SDLK_RETURN, SDL_SCANCODE_RETURN);
    d.settle();
    requireThat(std::filesystem::exists(file), "the new level is saved where it is told to");
    d.level = file;
    std::ifstream in(file);
    return Json::parse(in);
}
std::size_t rooms(const Json& level) {
    return level.contains("buildingsV1") ? level.at("buildingsV1").value("rooms", Json::array()).size() : 0;
}

void run(EditorDriver& d, const std::filesystem::path& sample) {
    const std::filesystem::path profile = "movement-profile.json"; // as the dialog proposes it
    std::filesystem::remove(profile);
    d.settle();
    d.measure();
    // Unsaved work: one room.
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-6), d.y(1), d.x(0), d.y(5));

    openDialog(d);
    press(d, "Generate");
    requireThat(shown(d, "Generate"), "without a profile Generate does nothing");
    std::ofstream(profile) << "{ \"characterHeight\": 1.75, ";
    press(d, "Load profile");
    press(d, "Generate");
    requireThat(shown(d, "Generate"), "nor with a damaged one");
    std::filesystem::copy_file(sample, profile, std::filesystem::copy_options::overwrite_existing);
    press(d, "Load profile");
    press(d, "No zones");
    press(d, "Generate");
    requireThat(shown(d, "Generate"), "nor without a zone");
    press(d, "Two Buildings");
    press(d, "Cancel");
    requireThat(!shown(d, "Generate") && rooms(d.save()) == 1, "Cancel keeps the document");
    d.drag(d.x(4), d.y(1), d.x(9), d.y(5));

    // The choice is kept for the next time; the unsaved second room is asked about.
    openDialog(d);
    press(d, "Generate");
    press(d, "Keep editing");
    const Json kept = d.save();
    requireThat(rooms(kept) == 2, "Keep editing keeps it");
    d.drag(d.x(-6), d.y(-6), d.x(0), d.y(-3));
    const auto older = d.level;
    openDialog(d);
    press(d, "Generate");
    press(d, "Discard changes");
    d.settle();
    const Json made = saveAs(d, "two-buildings.json");
    requireThat(rooms(made) > 3 && made.contains("terrain"), "the new level has the buildings");
    {
        std::ifstream in(older);
        requireThat(Json::parse(in) == kept, "the file of the level before is not touched");
    }

    // Other rulers and another snap, the same level.
    pressControl(d, "Display");
    choose(d, "Preset", "Preset Platforming");
    openDialog(d);
    press(d, "Generate");
    d.settle();
    const Json again = saveAs(d, "again.json");
    requireThat(again == made, "generated again it is the same");
    openDialog(d);
    press(d, "Generate visuals");
    press(d, "Generate");
    d.settle();
    const Json plain = saveAs(d, "plain.json");
    requireThat(plain != made && rooms(plain) == rooms(made), "without visuals the same rooms");

    // Opened again without the profile, and edited.
    std::filesystem::remove(profile);
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.measure();
    d.drag(d.x(d.cameraX - 3), d.y(-30), d.x(d.cameraX + 3), d.y(-26));
    requireThat(rooms(d.save()) == rooms(plain) + 1, "a level like any other: a room is added");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr,
                     "usage: playground_tool_tests <empty.json> <scratch folder> <sample profile.json>\n");
        return 2;
    }
    namespace fs = std::filesystem;
    const fs::path sample = fs::absolute(argv[3]);
    std::string level = fs::absolute(argv[1]).string(), scratch = fs::absolute(argv[2]).string();
    fs::create_directories(scratch);
    fs::current_path(scratch);
    char* args[] = {argv[0], level.data(), scratch.data(), nullptr};
    return runEditorTest(3, args, "playground tool", "before.json", [&](EditorDriver& d) { run(d, sample); });
}
