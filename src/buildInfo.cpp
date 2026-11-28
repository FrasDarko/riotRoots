#include "riot/buildInfo.hpp"

#include <cstdio>

int riot::printBuildInfo(const char* application) {
    return std::printf("%s %s (N7A)\n", application, RIOT_VERSION) < 0 ? 1 : 0;
}
