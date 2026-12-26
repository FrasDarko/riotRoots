// Puppetworks: the character and movement workbench (see ../README.md).
#include "app/options.hpp"
#include "app/shell.hpp"

#include "prkos/buildInfo/buildInfo.hpp"

#include <cstdio>
#include <exception>
#include <variant>

int main(int argc, char** argv) {
    const auto parsed = puppetworks::parseOptions({argv + 1, argv + argc});
    if (const std::string* error = std::get_if<std::string>(&parsed)) {
        std::fprintf(stderr, "puppetworks: %s\n%s", error->c_str(), puppetworks::usage());
        return 2;
    }
    const puppetworks::Options& options = std::get<puppetworks::Options>(parsed);
    if (options.version) {
        return prkos::printBuildInfo("puppetworks");
    }
    try {
        return puppetworks::runShell(options);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "puppetworks: %s\n", error.what());
        return 1;
    }
}
