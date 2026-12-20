#include "editing/gridSettings.hpp"

#include <algorithm>
#include <cstdio>

namespace foundry {
namespace {
using prkos::profile::Measure;
using prkos::profile::MovementProfile;
using Kind = GridUnit::Kind;

struct Preset {
    GridPreset preset;
    std::string_view name;
    GridUnit x, y;
    double snapStep, minor;
};
const std::array<Preset, gridPresets.size() - 1> table{{
    {GridPreset::World, "World", {}, {}, .25, .25},
    {GridPreset::Architecture, "Architecture", GridUnit::of(Measure::H), GridUnit::of(Measure::H), .25, .25},
    {GridPreset::Character, "Character", GridUnit::of(Measure::W), GridUnit::of(Measure::H), .1, .1},
    {GridPreset::Platforming, "Platforming", GridUnit::of(Measure::JD), GridUnit::of(Measure::JH), .1, .1},
    {GridPreset::DoubleJump, "Double Jump", GridUnit::of(Measure::DJD), GridUnit::of(Measure::DJH), .1, .1},
    {GridPreset::WallJump, "Wall Jump", GridUnit::of(Measure::WJD), GridUnit::of(Measure::WJH), .1, .1},
    {GridPreset::Precision, "Precision", GridUnit::of(Measure::JD), GridUnit::of(Measure::JH), .025, .1},
}};

void take(GridAxis& axis, GridUnit unit, const Preset& preset) {
    axis.unit = unit;
    axis.major = 1;
    axis.minor = preset.minor;
    axis.snapStep = preset.snapStep;
}
bool sameScale(const GridAxis& a, const GridAxis& b) {
    return a.unit == b.unit && a.major == b.major && a.minor == b.minor && a.snapStep == b.snapStep;
}
} // namespace

const std::vector<GridUnit>& gridUnits() {
    static const std::vector<GridUnit> units = [] {
        std::vector<GridUnit> all{{}, {Kind::Centimetre, {}}};
        for (const auto& m : prkos::profile::measures()) {
            if (m.quantity == prkos::profile::Quantity::Length) {
                all.push_back(GridUnit::of(m.measure));
            }
        }
        return all;
    }();
    return units;
}

std::string_view symbolOf(GridUnit unit) {
    return unit.kind == Kind::Metre        ? "m"
           : unit.kind == Kind::Centimetre ? "cm"
                                           : prkos::profile::info(unit.measure).symbol;
}

std::string_view labelOf(GridUnit unit) {
    return unit.kind == Kind::Metre        ? "metres (the world's unit)"
           : unit.kind == Kind::Centimetre ? "centimetres"
                                           : prkos::profile::info(unit.measure).label;
}

std::optional<double> metresOf(GridUnit unit, const MovementProfile* profile) {
    if (unit.kind != Kind::Measure) {
        return unit.kind == Kind::Metre ? 1 : .01;
    }
    const auto length = profile ? (*profile)[unit.measure] : std::nullopt;
    return length && *length > 0 ? length : std::nullopt;
}

std::string unavailable(GridUnit unit, const MovementProfile* profile) {
    if (metresOf(unit, profile)) {
        return {};
    }
    const std::string symbol(symbolOf(unit));
    return !profile                    ? "needs a movement profile"
           : !(*profile)[unit.measure] ? "the profile has no " + symbol
                                       : symbol + " is 0 in the profile";
}

std::string problemOf(const GridAxis& axis, const MovementProfile* profile) {
    const auto unit = metresOf(axis.unit, profile);
    if (!unit) {
        return unavailable(axis.unit, profile);
    }
    const auto length = [](double value) { return std::isfinite(value) && value > 0; };
    if (!length(axis.major) || !length(axis.minor) || axis.minor > axis.major) {
        return "divisions must be greater than 0, the minor no longer than the major";
    }
    const double step = axis.snapStep * *unit;
    if (!length(step) || step < shortestStepM || step > longestStepM) {
        return "a snap step must be between 1 mm and 100 m";
    }
    return {};
}

std::string_view nameOf(GridPreset preset) {
    return preset == GridPreset::Custom ? "Custom" : table[std::size_t(preset)].name;
}

std::string unavailable(GridPreset preset, const MovementProfile* profile) {
    if (preset == GridPreset::Custom) {
        return {};
    }
    const Preset& p = table[std::size_t(preset)];
    const std::string x = unavailable(p.x, profile);
    return x.empty() ? unavailable(p.y, profile) : x;
}

void applyPreset(GridSettings& settings, GridPreset preset) {
    if (preset != GridPreset::Custom) {
        const Preset& p = table[std::size_t(preset)];
        take(settings.x, p.x, p);
        take(settings.y, p.y, p);
    }
}

GridPreset presetOf(const GridSettings& settings) {
    for (const Preset& p : table) {
        GridSettings there = settings;
        applyPreset(there, p.preset);
        if (sameScale(there.x, settings.x) && sameScale(there.y, settings.y)) {
            return p.preset;
        }
    }
    return GridPreset::Custom;
}

std::string settleUnits(GridSettings& settings, const MovementProfile* profile) {
    std::string said;
    const auto settle = [&](GridAxis& axis, const char* name) {
        const std::string why = problemOf(axis, profile);
        if (!why.empty()) {
            GridAxis metres;
            metres.snap = axis.snap;
            metres.labels = axis.labels;
            axis = metres;
            said += std::string(said.empty() ? "" : "; ") + name + " counts in metres: " + why;
        }
    };
    settle(settings.x, "X");
    settle(settings.y, "Y");
    return said;
}

SnapGrid snapGrid(const GridSettings& settings, const MovementProfile* profile) {
    const auto axis = [&](const GridAxis& a, double origin) {
        return AxisGrid{origin, a.snap ? metresOf(a.unit, profile).value_or(0) * a.snapStep : 0};
    };
    return {axis(settings.x, settings.origin.x), axis(settings.y, settings.origin.y)};
}

RulerLines rulerLines(const GridAxis& axis, const MovementProfile* profile, double pixelsPerMetre,
                      double leastMajorPx, double leastMinorPx) {
    const auto unit = metresOf(axis.unit, profile);
    RulerLines lines;
    lines.unitM = unit.value_or(1);
    lines.major = unit ? axis.major : 1;
    const double px = lines.unitM * pixelsPerMetre;
    // 1, 2, 5, 10, 20, 50 ... times the division until the lines are far enough apart.
    double decade = 1;
    const double division = lines.major;
    while (lines.major * px < leastMajorPx) {
        for (const double times : {2., 5., 10.}) {
            lines.major = division * decade * times;
            if (lines.major * px >= leastMajorPx) {
                break;
            }
        }
        decade *= 10;
    }
    if (unit && axis.minor < axis.major && lines.major == division && axis.minor * px >= leastMinorPx) {
        lines.minor = axis.minor;
    }
    return lines;
}

std::string plain(double value, int decimals) {
    char text[48];
    std::snprintf(text, sizeof text, "%.*f", decimals, value);
    std::string out = text;
    if (out.find('.') != std::string::npos) {
        out.erase(out.find_last_not_of('0') + 1);
        if (out.back() == '.') {
            out.pop_back();
        }
    }
    return out == "-0" ? "0" : out;
}

std::string readout(const GridAxis& axis, const MovementProfile* profile, double originM, double positionM) {
    const double metres = positionM - originM;
    const auto unit = metresOf(axis.unit, profile);
    if (!unit || axis.unit.kind == Kind::Metre) {
        return plain(metres, 2) + " m";
    }
    return plain(metres / *unit, 2) + " " + std::string(symbolOf(axis.unit)) + " (" + plain(metres, 2) +
           " m)";
}

} // namespace foundry
