#include "atlas/rhizome/presets.hpp"
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace atlas::rhizome {
namespace {
using Json = nlohmann::json;
struct Reader {
    const Json& common;
    const Json& own;
    std::string where;

    [[noreturn]] void fail(const char* key, const std::string& what) const {
        throw std::runtime_error(where + ": " + key + " " + what);
    }
    double number(const char* key, double low, double high, double otherwise, bool needed) const {
        const auto* from = own.contains(key) ? &own : common.contains(key) ? &common : nullptr;
        if (!from) {
            if (needed) {
                fail(key, "is missing");
            }
            return otherwise;
        }
        const auto& value = from->at(key);
        if (!value.is_number()) {
            fail(key, "is not a number");
        }
        const double n = value.get<double>();
        if (!(n >= low && n <= high)) {
            fail(key, "is out of its range");
        }
        return n;
    }
    double share(const char* key, bool needed = true) const {
        return number(key, 0, 100, 0, needed) / 100;
    }
};
} // namespace

const Preset* Presets::find(std::string_view id) const {
    const auto found = std::ranges::find(all, id, &Preset::id);
    return found == all.end() ? nullptr : &*found;
}
Presets loadPresets(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) {
        throw std::runtime_error("Cannot open " + file.string());
    }
    const auto document = Json::parse(in, nullptr, false);
    if (!document.is_object() || document.value("schema", 0) != 1 || !document.contains("presets") ||
        !document.contains("common")) {
        throw std::runtime_error(file.string() + " is not a list of presets of schema 1");
    }
    Presets out;
    for (const auto& entry : document["presets"]) {
        Preset preset;
        preset.id = entry.value("id", "");
        preset.name = entry.value("name", preset.id);
        preset.version = entry.value("version", 1);
        if (preset.id.empty() || out.find(preset.id)) {
            throw std::runtime_error(file.string() + ": a preset without an id of its own");
        }
        const Reader read{document["common"], entry, file.string() + ": " + preset.id};
        auto& r = preset.rules;
        r.rateH = read.number("rateHPerSecond", .001, 20, 0, true);
        r.tickS = 1 / read.number("ticksPerSecond", 1, 240, 0, true);
        r.substeps = int(read.number("substeps", 1, 1024, 0, true));
        r.decideH = read.number("decideH", .005, 1, 0, true);
        r.turnDegPerH = read.number("turnDegPerH", 1, 3600, 0, true);
        r.candidates = int(read.number("candidates", 3, prkos::rhizome::mostCandidates, 0, true));
        r.ahead = read.share("ahead");
        r.structure = read.share("structure");
        r.axis = read.share("axis");
        r.edge = read.share("edge");
        r.climb = read.share("climb");
        r.wrap = read.share("wrap");
        r.goal = read.share("goal");
        r.organic = read.share("organic");
        r.wideTurnDeg = read.number("wideTurnDeg", 0, 180, 0, true);
        r.wideH = read.number("wideH", .05, 100, 0, true);
        r.fineTurnDeg = read.number("fineTurnDeg", 0, 180, 0, true);
        r.fineH = read.number("fineH", .02, 100, 0, true);
        r.spiralH = read.number("spiralH", .01, 100, 0, true);
        r.edgeReachH = read.number("edgeReachH", .01, 10, 0, true);
        r.goalH = read.number("goalH", .001, 1, 0, true);
        r.fewerVisits = read.share("fewerVisits", false);
        r.innerOnly = entry.value("innerOnly", false);
        r.hand = entry.value("hand", document["common"].value("hand", "right")) == "left" ? -1 : 1;
        out.all.push_back(std::move(preset));
    }
    return out;
}
} // namespace atlas::rhizome
