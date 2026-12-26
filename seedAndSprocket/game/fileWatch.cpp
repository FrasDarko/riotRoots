#include "game/fileWatch.hpp"

namespace seedAndSprocket {
namespace {
constexpr Uint64 betweenLooks = 250'000'000;
} // namespace

bool FileWatch::follow(Uint64 now) {
    if (now < next_) {
        return false;
    }
    next_ = now + betweenLooks;
    std::error_code missing;
    const auto written = std::filesystem::last_write_time(path_, missing);
    if (missing || written == seen_) {
        return false;
    }
    seen_ = written;
    try {
        read_(path_);
    } catch (const std::exception& error) {
        SDL_Log("Everything stays as it is. %s", error.what());
        return false;
    }
    SDL_Log("Read: %s", path_.string().c_str());
    return true;
}
} // namespace seedAndSprocket
