#include "prkos/procgen/terrain/finishControls.hpp"
#include <algorithm>
#include <stdexcept>
#include <string>
#include <type_traits>
namespace prkos::terrain {
void Finish::validate() const {
    const auto check = [](bool pass, const char* key) {
        if (!pass) {
            throw std::invalid_argument(std::string("Invalid terrainDetail.") + key);
        }
    };
    check(quality >= FinishQuality::Low && quality <= FinishQuality::High, "quality");
    for (double value : {strength, plateStrength.value_or(1), rockStrength.value_or(1)}) {
        check(value >= 0 && value <= 1, "strength");
    }
    visitFinish(*this, [&](Process, const char*, const char*, bool, auto fields) {
        fields([&](const char* name, const char*, const auto& value, double low, double high, bool ordered) {
            auto valid = [&](double v) { return v >= low && v <= high; };
            if constexpr (std::is_arithmetic_v<std::decay_t<decltype(value)>>) {
                check(valid(value), name);
            } else {
                check(std::ranges::all_of(value, valid) && (!ordered || std::ranges::is_sorted(value)), name);
            }
        });
    });
}
} // namespace prkos::terrain
