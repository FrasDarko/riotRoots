#include "riot/build_info.hpp"

#include <cstdio>

int riot::printBuildInfo(const char* application) {
    return std::printf("%s %s (N2)\n", application, RIOT_VERSION) < 0 ? 1 : 0;
}
