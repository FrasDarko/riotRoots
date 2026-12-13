#include "riot/core/buildInfo.hpp"

#include <cstdio>

int riot::printBuildInfo(const char* application) {
    return std::printf("%s %s\n", application, RIOT_VERSION) < 0 ? 1 : 0;
}

const char* riot::engineVersion() {
    return RIOT_VERSION;
}
