// aether-backdrop: a backdrop as a picture, without a game, a window or a GPU.
//
//     aether-backdrop <backdrop.json> <out.ppm> [name value]...
//
//     day, twilight   the hour, 0 to 1 each (default 1, 0: full day; 0 0 is night)
//     light           -1 the light comes from the left, 1 from the right
//     sunx, suny      the sun in the view, 0 to 1; sun 0 hides it
//     x, y, height    the camera, metres
//     seconds, w, h   the time, and the picture's size in pixels
//     only            the index of one layer, to see it alone
//
// Exit status 1 with one line per problem when the file is wrong.
#include "prkos/aether/backdrop.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>

int main(int argc, char** argv) {
    if (argc < 3 || argc % 2 == 0) {
        std::fprintf(stderr, "usage: aether-backdrop <backdrop.json> <out.ppm> [name value]...\n");
        return 2;
    }
    using namespace prkos::aether;
    std::ifstream in(argv[1], std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    BackdropFile file = parseBackdrop(text.str(), argv[1]);
    for (const Problem& problem : file.problems) {
        std::fprintf(stderr, "%s\n", problem.text().c_str());
    }
    if (!file.backdrop) {
        return 1;
    }
    std::map<std::string, double> given{
        {"day", 1}, {"twilight", 0}, {"light", -1},  {"sunx", .3}, {"suny", .25}, {"sun", 1},  {"x", 0},
        {"y", 0},   {"height", 9},   {"seconds", 0}, {"w", 1280},  {"h", 720},    {"only", -1}};
    for (int i = 3; i + 1 < argc; i += 2) {
        if (!given.contains(argv[i])) {
            std::fprintf(stderr, "aether-backdrop: no value called %s\n", argv[i]);
            return 2;
        }
        given[argv[i]] = std::strtod(argv[i + 1], nullptr);
    }
    BackdropDefinition& backdrop = *file.backdrop;
    if (given["only"] >= 0) {
        for (std::size_t i = 0; i < backdrop.layers.size(); ++i) {
            if (double(i) != given["only"]) {
                backdrop.layers[i].opacity = {0, 0, 0};
            }
        }
    }
    const GridSize size{std::clamp(int(given["w"]), 16, 8192), std::clamp(int(given["h"]), 16, 8192)};
    const auto start = std::chrono::steady_clock::now();
    const auto pictures = paintBackdrop(backdrop);
    const std::chrono::duration<double, std::milli> painted = std::chrono::steady_clock::now() - start;
    const BackdropPass pass = placeBackdrop(backdrop,
                                            {.centre = {given["x"], given["y"]},
                                             .heightM = given["height"],
                                             .aspect = double(size.width) / size.height,
                                             .seconds = given["seconds"],
                                             .day = given["day"],
                                             .twilight = given["twilight"],
                                             .lightFrom = given["light"],
                                             .sunX = given["sunx"],
                                             .sunY = given["suny"],
                                             .sunShown = given["sun"],
                                             .sunColour = {1, .86F, .62F}},
                                            size.height);
    const Grid<Rgb> picture = renderBackdrop(backdrop, pass, pictures, size);
    std::ofstream out(argv[2], std::ios::binary);
    out << "P6\n" << size.width << ' ' << size.height << "\n255\n";
    for (const Rgb& c : picture.cells) {
        for (const float value : {c.r, c.g, c.b}) {
            out.put(char(std::uint8_t(std::clamp(value, 0.F, 1.F) * 255 + .5F)));
        }
    }
    std::printf("%zu pictures painted in %.0f ms, %s\n", pictures.size(), painted.count(), argv[2]);
    return out ? 0 : 1;
}
