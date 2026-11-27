#include "riot/buildInfo.hpp"

#include <cstdio>

int riot::printBuildInfo(const char* application) {
    return std::printf("%s %s (N3B)\n", application, RIOT_VERSION) < 0 ? 1 : 0;
}
