// Interface test of the rulers and the grid: a movement profile loaded in the Display tab (a damaged one
// refused), the Platforming preset, rooms drawn in running jumps and jump heights at two zooms, the origin at
// a room's corner and back, a group moved by one common way, a terrain point on the grid, and a level that no
// setting has moved. It drives a hidden Foundry window with synthetic SDL input, saves with Ctrl+S after
// every step and checks the saved level.
//
//   grid_tool_tests <empty.json> <scratch folder> <sample profile.json>
//
// It needs a desktop session and a GPU. Without them it exits with 77, which ctest reports as
// skipped.
#include "editorDriver.hpp"

#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace {
using namespace foundry::testing;
using Box = std::array<double, 4>;         ///< Left, right, top, bottom.
constexpr double acrossM = .42, upM = .14; ///< A tenth of the sample's running jump and jump height.

std::vector<Box> rooms(const Json& level) {
    std::vector<Box> found;
    if (level.contains("buildingsV1")) {
        for (const auto& room : level.at("buildingsV1").value("rooms", Json::array())) {
            const auto& b = room.contains("bounds") ? room.at("bounds") : room;
            found.push_back({b.at("left").get<double>(), b.at("right").get<double>(),
                             b.at("top").get<double>(), b.at("bottom").get<double>()});
        }
    }
    return found;
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-6;
}
bool near(const Box& a, const Box& b) {
    return near(a[0], b[0]) && near(a[1], b[1]) && near(a[2], b[2]) && near(a[3], b[3]);
}
bool onGrid(double value, double step, double origin = 0) {
    return near(std::remainder(value - origin, step), 0);
}
bool onGrid(const Box& b, double x = 0, double y = 0) {
    return onGrid(b[0], acrossM, x) && onGrid(b[1], acrossM, x) && onGrid(b[2], upM, y) &&
           onGrid(b[3], upM, y);
}

/// Scroll the inspector until the middle of `label` lies inside it, down or up, and return where.
std::pair<float, float> reveal(EditorDriver& d, const std::string& label) {
    const float x = 1050, y = 400; // in the inspector of the test's window, between its controls
    const auto inside = [&] {
        const auto at = d.controls.find(label);
        return at != d.controls.end() && at->second.second > 110 && at->second.second < 670;
    };
    d.measure();
    for (const float notches : {-1.f, 1.f}) {
        for (int i = 0; i < 30 && !inside(); ++i) {
            d.wheel(x, y, notches);
            d.measure();
        }
    }
    requireThat(inside(), ("the inspector has " + label).c_str());
    return d.controls[label];
}
void pressControl(EditorDriver& d, const std::string& label) {
    const auto [x, y] = reveal(d, label);
    d.click(x, y);
    d.frame();
}
void choose(EditorDriver& d, const std::string& combo, const std::string& choice) {
    pressControl(d, combo);
    d.measure();
    requireThat(d.controls.contains(choice), ("the menu offers " + choice).c_str());
    const auto [x, y] = d.controls[choice];
    d.click(x, y);
    d.frame();
}
void holdControl(EditorDriver& d, bool down) {
    d.key(SDLK_LCTRL, SDL_SCANCODE_LCTRL, down, down ? SDL_KMOD_LCTRL : SDL_KMOD_NONE);
}

void run(EditorDriver& d, const std::filesystem::path& sample) {
    // The editor proposes movement-profile.json in the folder it was started in.
    const std::filesystem::path profile = "movement-profile.json";
    const auto give = [&](const std::string& from, const std::string& to) {
        std::ifstream in(sample);
        std::string text(std::istreambuf_iterator<char>(in), {});
        if (const auto at = text.find(from); !from.empty() && at != std::string::npos) {
            text.replace(at, from.size(), to);
        }
        std::ofstream(profile) << text;
    };
    d.settle();
    d.measure();
    const auto display = [&] { pressControl(d, "Display"); };
    display();

    // Without a profile the presets in its units are out of reach; after a damaged one still.
    give("\"jumpDistance\": 4.2", "\"jumpDistance\": 0");
    pressControl(d, "Load profile");
    choose(d, "Preset", "Preset Platforming");
    d.press(SDLK_ESCAPE, SDL_SCANCODE_ESCAPE);
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(-6.1), d.y(1.2), d.x(.2), d.y(5.1));
    auto saved = d.save();
    requireThat(rooms(saved).size() == 1 && near(rooms(saved)[0], {-6, 0, 1, 5}),
                "half a metre a step until a valid profile is loaded");
    const auto first = rooms(saved)[0];

    give("", "");
    display();
    pressControl(d, "Load profile");
    choose(d, "Preset", "Preset Platforming");
    d.settle();
    requireThat(rooms(d.save())[0] == first, "another unit moves nothing");
    d.drag(d.x(4.1), d.y(-5.1), d.x(9.1), d.y(-2.2));
    saved = d.save();
    requireThat(rooms(saved).size() == 2 && onGrid(rooms(saved)[1]),
                "a room is drawn in tenths of a running jump and of a jump's height");

    // The same step at another zoom.
    d.wheel(d.x(0), d.y(0), 4);
    d.measure();
    d.drag(d.x(-4.45), d.y(-4.3), d.x(-1.15), d.y(-2.2));
    saved = d.save();
    requireThat(rooms(saved).size() == 3 && onGrid(rooms(saved)[2]), "zoom does not change the step");
    d.wheel(d.x(0), d.y(0), -4);
    d.measure();

    // Counted from the first room's lower right corner.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(-.8), d.y(4.4));
    display();
    pressControl(d, "Origin at vertex");
    requireThat(rooms(d.save()) == rooms(saved), "another origin moves nothing");
    d.press(SDLK_B, SDL_SCANCODE_B);
    d.drag(d.x(4.1), d.y(.9), d.x(9.1), d.y(3.8));
    saved = d.save();
    requireThat(rooms(saved).size() == 4 && onGrid(rooms(saved)[3], first[1], first[3]) &&
                    !onGrid(rooms(saved)[3]),
                "a room counts from the local origin");

    // Two rooms that lie on different grids move by one common way.
    d.press(SDLK_V, SDL_SCANCODE_V);
    d.click(d.x(-3), d.y(3));
    holdControl(d, true);
    d.click(d.x(6.6), d.y(2.3));
    holdControl(d, false);
    const auto before = rooms(saved);
    d.drag(d.x(-3), d.y(3), d.x(-4), d.y(3.5));
    const auto after = rooms(d.save());
    const double dx = after[0][0] - before[0][0], dy = after[0][2] - before[0][2];
    requireThat(dx < -.5 && dy > .2 && onGrid(dx, acrossM) && onGrid(dy, upM),
                "a group moves by whole steps");
    for (const size_t i : {size_t(0), size_t(3)}) {
        requireThat(
            near(after[i], {before[i][0] + dx, before[i][1] + dx, before[i][2] + dy, before[i][3] + dy}),
            "and keeps its distances");
    }

    // Back to the world's origin, with the terrain's points on the grid as well.
    display();
    pressControl(d, "Global origin");
    d.press(SDLK_T, SDL_SCANCODE_T);
    d.frame();
    d.measure();
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, true, SDL_KMOD_LSHIFT);
    d.drag(d.x(-9), d.y(7.1), d.x(9), d.y(7.1));
    d.key(SDLK_LSHIFT, SDL_SCANCODE_LSHIFT, false);
    d.settle();
    const auto points = [&] {
        std::vector<std::array<double, 2>> found;
        const Json level = d.save();
        for (const auto& point : level.at("terrain").at("curves").at(0).at("points")) {
            found.push_back({point.at("x").get<double>(), point.at("y").get<double>()});
        }
        return found;
    };
    const auto line = points();
    requireThat(!onGrid(line.back()[0], acrossM) || !onGrid(line.back()[1], upM), "a line is drawn freely");
    d.measure();
    const auto [x, y] = d.controls.at("Snap terrain");
    d.click(x, y);
    const auto pull = [&](double byX, double byY, bool alt = false) {
        const auto from = points().back();
        d.key(SDLK_LALT, SDL_SCANCODE_LALT, alt, alt ? SDL_KMOD_LALT : SDL_KMOD_NONE);
        d.drag(d.x(from[0]), d.y(from[1]), d.x(from[0] + byX), d.y(from[1] + byY));
        d.key(SDLK_LALT, SDL_SCANCODE_LALT, false);
        d.settle();
        return points().back();
    };
    const auto end = pull(1.1, -.9);
    requireThat(onGrid(end[0], acrossM) && onGrid(end[1], upM) && end[0] > line.back()[0] + .5 &&
                    end[1] < line.back()[1] - .5,
                "with Snap on, a dragged point of it lands on the grid");
    const auto freely = pull(.31, .19, true);
    requireThat(!onGrid(freely[0], acrossM) || !onGrid(freely[1], upM), "and not while Alt is held");
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 4) {
        std::fprintf(stderr, "usage: grid_tool_tests <empty.json> <scratch folder> <sample profile.json>\n");
        return 2;
    }
    namespace fs = std::filesystem;
    const fs::path sample = fs::absolute(argv[3]);
    std::string level = fs::absolute(argv[1]).string(), scratch = fs::absolute(argv[2]).string();
    fs::create_directories(scratch);
    fs::current_path(scratch);
    char* args[] = {argv[0], level.data(), scratch.data(), nullptr};
    return runEditorTest(3, args, "grid tool", "grid-tool.json", [&](EditorDriver& d) { run(d, sample); });
}
