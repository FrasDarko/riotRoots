#include "game/options.hpp"

#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace seedAndSprocket {
std::string usage() {
    return "usage: seed-and-sprocket [level.json] [--detail quarter|half|full] [--focus x y widthM] "
           "[--frames N] "
           "[--capture file.png] [--hidden] [--version] [--help]\n"
           "\n"
           "  level.json    a level saved from Foundry (default: the staged example level)\n"
           "  --frames N    stop after N frames and print frame timings (vertical sync off)\n"
           "  --capture F   with --frames: save the last frame as a PNG picture\n"
           "  --detail D    paint the rock and load room surfaces at a quarter, half or the full\n"
           "                (default) resolution of the screen\n"
           "  --focus X Y W start centred on (X, Y) level metres, W metres across (play shows 16)\n"
           "  --hidden      do not show the window\n"
           "\n"
           "  arrows / WASD move the camera, mouse wheel or Q / E zoom, F frames the level, Esc quits\n";
}

Options parseOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--version") {
            options.version = true;
        } else if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument == "--hidden") {
            options.hidden = true;
        } else if (argument == "--frames") {
            if (i + 1 >= argc) {
                throw std::invalid_argument("--frames needs a number");
            }
            const std::string_view value = argv[++i];
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || options.frames < 1) {
                throw std::invalid_argument("--frames needs a positive whole number, got '" +
                                            std::string(value) + "'");
            }
        } else if (argument == "--detail") {
            const std::string_view value = i + 1 < argc ? argv[++i] : "";
            bool known = false;
            for (int d = 0; d < int(prkos::paint::Detail::Count); ++d) {
                if (value == prkos::paint::detailName(prkos::paint::Detail(d))) {
                    options.detail = prkos::paint::Detail(d);
                    known = true;
                }
            }
            if (!known) {
                throw std::invalid_argument("--detail needs quarter, half or full, got '" +
                                            std::string(value) + "'");
            }
        } else if (argument == "--focus") {
            double values[3]{};
            for (double& value : values) {
                const std::string_view text = i + 1 < argc ? argv[++i] : "";
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
                if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
                    !std::isfinite(value)) {
                    throw std::invalid_argument("--focus needs x, y and a width in metres, got '" +
                                                std::string(text) + "'");
                }
            }
            if (values[2] <= 0) {
                throw std::invalid_argument("--focus needs a positive width");
            }
            options.focus = prkos::WorldPoint{values[0], values[1]};
            options.focusWidthM = values[2];
        } else if (argument == "--capture") {
            if (i + 1 >= argc) {
                throw std::invalid_argument("--capture needs a file name");
            }
            options.capture = argv[++i];
        } else if (argument.starts_with("-")) {
            throw std::invalid_argument("unknown option '" + std::string(argument) + "'");
        } else if (options.level.empty()) {
            options.level = argument;
        } else {
            throw std::invalid_argument("only one level can be given, got a second: '" +
                                        std::string(argument) + "'");
        }
    }
    if (!options.capture.empty() && options.frames == 0) {
        throw std::invalid_argument("--capture needs --frames, so the game knows which frame to save");
    }
    return options;
}
} // namespace seedAndSprocket
