#include "riot/build_info.hpp"

#include <cstdio>

int riot::print_build_info(const char* application) {
    return std::printf("%s %s (N1)\n", application, RIOT_VERSION) < 0 ? 1 : 0;
}
