#include "app/options.hpp"

#include "workbench/playback.hpp"

#include <charconv>
#include <string_view>

namespace puppetworks {

const char* usage() {
    return "usage: puppetworks [--page course|layers|rig|curves] [--course name|file.json] [--frames N]\n"
           "                   [--capture file.png] [--strip file.png] [--speed X] [--hidden] [--demo]\n"
           "       puppetworks --version\n";
}

std::variant<Options, std::string> parseOptions(std::span<char* const> arguments) {
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string_view option = arguments[i];
        const bool hasValue = i + 1 < arguments.size();
        if (option == "--version") {
            options.version = true;
        } else if (option == "--hidden") {
            options.hidden = true;
        } else if (option == "--demo") {
            options.demo = true;
        } else if (option == "--page" && hasValue) {
            options.page = arguments[++i];
        } else if (option == "--course" && hasValue) {
            options.course = arguments[++i];
        } else if (option == "--capture" && hasValue) {
            options.capture = arguments[++i];
        } else if (option == "--strip" && hasValue) {
            options.strip = arguments[++i];
        } else if (option == "--speed" && hasValue) {
            const std::string value = arguments[++i];
            std::size_t read = 0;
            try {
                options.speed = std::stod(value, &read);
            } catch (const std::exception&) {
                read = 0;
            }
            if (read == 0 || read != value.size() ||
                !(options.speed >= Playback::slowest && options.speed <= Playback::fastest)) {
                return "--speed takes a number from 0.05 to 2, not '" + value + "'";
            }
        } else if (option == "--frames" && hasValue) {
            const std::string_view value = arguments[++i];
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (error != std::errc{} || end != value.data() + value.size() || options.frames < 1) {
                return "--frames takes a positive whole number, not '" + std::string(value) + "'";
            }
        } else {
            return "unknown option or missing value: '" + std::string(option) + "'";
        }
    }
    if (!options.strip.empty()) {
        if (options.page.empty()) {
            options.page = "layers";
        } else if (options.page != "layers") {
            return "--strip is of the Layers page";
        }
    }
    if (!(options.capture.empty() && options.strip.empty()) && options.frames == 0) {
        options.frames = 60;
    }
    return options;
}

} // namespace puppetworks
