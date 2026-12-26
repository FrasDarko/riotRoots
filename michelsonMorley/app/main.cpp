// MichelsonMorley: the workbench of Aether effects (see README.md of this folder).
#include "app/gpuReport.hpp"
#include "app/options.hpp"
#include "app/shell.hpp"

#include "prkos/buildInfo/buildInfo.hpp"

#include <cstdio>
#include <exception>
#include <variant>

int main(int argc, char** argv) {
    const auto parsed = michelsonMorley::parseOptions({argv + 1, argv + argc});
    if (const std::string* error = std::get_if<std::string>(&parsed)) {
        std::fprintf(stderr, "michelson-morley: %s\n%s", error->c_str(), michelsonMorley::usage());
        return 2;
    }
    const michelsonMorley::Options& options = std::get<michelsonMorley::Options>(parsed);
    if (options.version) {
        return prkos::printBuildInfo("michelson-morley");
    }
    try {
        if (!options.gpuReport.empty()) {
            return michelsonMorley::runGpuReport(options);
        }
        return michelsonMorley::runShell(options);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "michelson-morley: %s\n", error.what());
        return 1;
    }
}
