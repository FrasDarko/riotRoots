// MichelsonMorley: the workbench of Aether effects (see ../README.md).
#include "prkos/core/buildInfo.hpp"

#include <cstdio>
#include <string_view>

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--version") {
        return prkos::printBuildInfo("michelson-morley");
    }
    std::fprintf(stderr, "michelson-morley: not built yet\n");
    return 2;
}
