#include "game/frameRate.hpp"

#include <algorithm>
#include <array>
#include <cstdio>

namespace seedAndSprocket {
bool FrameRate::count(Uint64 now, double workMs, const prkos::paint::TerrainCoverage& rock) {
    ++frames_;
    workMs_ += workMs;
    worstMs_ = std::max(worstMs_, workMs);
    const double seconds = static_cast<double>(now - since_) * 1e-9;
    if (seconds < periodSeconds) {
        return false;
    }
    std::array<char, 128> line{};
    std::snprintf(line.data(), line.size(), "%.0f fps  frame %.1f ms, slowest %.1f ms", frames_ / seconds,
                  workMs_ / frames_, worstMs_);
    text = line.data();
    if (rock.late > 0) {
        std::snprintf(line.data(), line.size(), "  rock: %zu tiles late, %.0f %% empty", rock.late,
                      100 * rock.uncovered / std::max(1., rock.wanted));
        text += line.data();
    }
    begin(now);
    return true;
}
} // namespace seedAndSprocket
