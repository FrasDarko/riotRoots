#include "prkos/buildInfo/buildInfo.hpp"

#include <cstdio>
#include <string>
#include <string_view>

namespace {
struct Component {
    std::string_view group;  // "engine" or "workspace"
    std::string_view name;   // module or program
    std::string_view number; // commits that changed its folder; empty without a git history
};

// engineVersion, commit and components, written into the build folder by writeVersionData.cmake.
#include <versionData.inc>

constexpr std::string_view separator = " · ";

// One line "  group: name number · name number ...", without the application itself. Empty without numbers.
std::string groupLine(std::string_view group, std::string_view application) {
    std::string line;
    for (const Component& component : components) {
        if (component.group != group || component.number.empty() || component.name == application) {
            continue;
        }
        line += line.empty() ? "  " + std::string(group) + ": " : std::string(separator);
        line.append(component.name).append(" ").append(component.number);
    }
    return line.empty() ? line : line + "\n";
}
} // namespace

int prkos::printBuildInfo(const char* application) {
    std::string text = application;
    for (const Component& component : components) {
        if (component.name == application && !component.number.empty()) {
            text.append(" ").append(component.number);
        }
    }
    text.append(separator).append("Prkos Engine ").append(engineVersion);
    text.append(separator).append(commit).append("\n");
    text += groupLine("engine", application) + groupLine("workspace", application);
    return std::fputs(text.c_str(), stdout) < 0 ? 1 : 0;
}
