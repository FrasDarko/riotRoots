#include "app/options.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string_view>

namespace michelsonMorley {
namespace {
template <class Number> bool wholeNumber(std::string_view text, Number& out) {
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc{} && end == text.data() + text.size();
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}
} // namespace

const char* usage() {
    return "usage: michelson-morley [--content <folder>] [--open <file>]...\n"
           "                        [--workspace effect|scene|lighting|performance] [--step <k>]\n"
           "                        [--channel <name>] [--frames N] [--hidden] [--capture <file.png>]\n"
           "                        [--clean-capture <file.png>] [--demo <name>] [--no-session]\n"
           "       michelson-morley --gpu-report <folder> [--quick] [--content <folder>]\n"
           "       michelson-morley --gpu-compare <folder> [--scene <id>] [--content <folder>]\n"
           "       michelson-morley --gpu-display <folder> [--scene <id>] [--content <folder>]\n"
           "       michelson-morley --version\n";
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
        } else if (option == "--no-session") {
            options.noSession = true;
        } else if (option == "--content" && hasValue) {
            options.content = arguments[++i];
        } else if (option == "--open" && hasValue) {
            options.open.emplace_back(arguments[++i]);
        } else if (option == "--workspace" && hasValue) {
            const std::string name = lower(arguments[++i]);
            if (name != "effect" && name != "scene" && name != "lighting" && name != "performance") {
                return "--workspace takes effect, scene, lighting or performance, not '" + name + "'";
            }
            options.workspace = std::string(1, char(std::toupper(name[0]))) + name.substr(1);
        } else if (option == "--step" && hasValue) {
            std::int64_t step = 0;
            const std::string_view value = arguments[++i];
            if (!wholeNumber(value, step) || step < 0) {
                return "--step takes a step index (0 or more), not '" + std::string(value) + "'";
            }
            options.step = step;
        } else if (option == "--channel" && hasValue) {
            options.channel = lower(arguments[++i]);
        } else if (option == "--capture" && hasValue) {
            options.capture = arguments[++i];
        } else if (option == "--clean-capture" && hasValue) {
            options.cleanCapture = arguments[++i];
        } else if ((option == "--gpu-report" || option == "--gpu-compare" || option == "--gpu-display") &&
                   hasValue) {
            options.gpuReport = arguments[++i];
            options.comparePlayback = option != "--gpu-report";
            options.compareDisplay = option == "--gpu-display";
        } else if (option == "--scene" && hasValue) {
            options.compareScene = arguments[++i];
        } else if (option == "--quick") {
            options.quick = true;
        } else if (option == "--demo" && hasValue) {
            options.demo = arguments[++i];
        } else if (option == "--frames" && hasValue) {
            const std::string_view value = arguments[++i];
            if (!wholeNumber(value, options.frames) || options.frames < 1) {
                return "--frames takes a positive whole number, not '" + std::string(value) + "'";
            }
        } else {
            return "unknown option or missing value: '" + std::string(option) + "'";
        }
    }
    if (!options.compareScene.empty() && !options.comparePlayback) {
        return "--scene belongs to --gpu-compare or --gpu-display";
    }
    if (options.quick && (options.gpuReport.empty() || options.comparePlayback)) {
        return "--quick belongs to --gpu-report";
    }
    if ((!options.capture.empty() || !options.cleanCapture.empty()) && options.frames == 0) {
        options.frames = 60;
    }
    return options;
}
} // namespace michelsonMorley
