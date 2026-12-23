#include "finishJson.hpp"
#include "prkos/procgen/terrain/finishControls.hpp"
#include <algorithm>
#include <nlohmann/json.hpp>
#include <type_traits>
namespace prkos {
namespace {
using Json = nlohmann::json;
constexpr std::array profiles{"low", "balanced", "high"};
void check(bool valid, const char* key) {
    if (!valid) {
        throw std::invalid_argument(std::string("Invalid terrainDetail.") + key);
    }
}
const Json& group(const Json& parent, const char* key) {
    static const Json empty = Json::object();
    if (!parent.contains(key)) {
        return empty;
    }
    const auto& item = parent.at(key);
    check(item.is_object(), key);
    return item;
}
const char* section(terrain::Process p) {
    return p < terrain::Process::Strata ? "plate" : "rock";
}
} // namespace

terrain::Finish readFinish(const Json& j) {
    terrain::Finish f;
    f.enabled = j.value("enabled", false);
    f.strength = j.value("strength", 1.);
    if (j.contains("seed")) {
        const auto& seed = j.at("seed");
        check(seed.is_number_unsigned() && seed.get<std::uint64_t>() <= UINT32_MAX, "seed");
        f.seed = seed;
    }
    const auto profile = j.value("quality", std::string("balanced"));
    const auto found = std::ranges::find(profiles, profile);
    check(found != profiles.end(), "quality");
    f.quality = static_cast<terrain::FinishQuality>(found - profiles.begin());
    for (const auto part : {"plate", "rock"}) {
        const auto& record = group(j, part);
        if (record.contains("strength")) {
            (part == std::string_view("plate") ? f.plateStrength : f.rockStrength) =
                record.at("strength").get<double>();
        }
    }
    terrain::visitFinish(
        f, [&](terrain::Process p, const char* key, const char*, bool& enabled, auto fields) {
            const auto& item = group(group(j, section(p)), key);
            enabled = item.value("enabled", true);
            fields([&](const char* name, const char*, auto& value, double low, double high, bool) {
                if (!item.contains(name)) {
                    return;
                }
                const auto& v = item.at(name);
                using Type = std::decay_t<decltype(value)>;
                if constexpr (std::is_integral_v<Type>) {
                    check(v.is_number_integer() && v >= low && v <= high, name);
                } else if constexpr (std::is_array_v<Type> || !std::is_arithmetic_v<Type>) {
                    check(v.is_array() && v.size() == value.size(), name);
                } else {
                    check(v.is_number(), name);
                }
                v.get_to(value);
            });
        });
    f.validate();
    return f;
}
Json saveFinish(const terrain::Finish& f) {
    f.validate();
    Json j{{"version", 1},
           {"enabled", f.enabled},
           {"strength", f.strength},
           {"seed", f.seed},
           {"quality", profiles[static_cast<size_t>(f.quality)]}};
    if (f.plateStrength) {
        j["plate"]["strength"] = *f.plateStrength;
    }
    if (f.rockStrength) {
        j["rock"]["strength"] = *f.rockStrength;
    }
    terrain::visitFinish(f, [&](terrain::Process p, const char* key, const char*, bool enabled, auto fields) {
        auto& item = j[section(p)][key];
        item["enabled"] = enabled;
        fields([&](const char* name, const char*, const auto& value, double, double, bool) {
            item[name] = value;
        });
    });
    return j;
}
} // namespace prkos
