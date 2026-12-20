// The rulers and the grid without a window: the units, what a point and a group's common way snap to, the
// presets, how zoom thins the lines without touching the step, and what a profile that is damaged, lacks a
// measure or is replaced by another leaves of the settings.
//
//   grid_tests <sample profile.json> <file to write>
#include "editing/gridSettings.hpp"
#include "editing/loadedProfile.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {
using namespace foundry;
using prkos::WorldPoint;
using prkos::profile::Measure;

void require(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}
bool near(double a, double b) {
    return std::abs(a - b) < 1e-9;
}
bool near(WorldPoint a, WorldPoint b) {
    return near(a.x, b.x) && near(a.y, b.y);
}

void metres() {
    GridSettings grid;
    require(near(snapGrid(grid, nullptr).at({1.3, -.8}), {1.5, -1}), "half a metre a step from the start");
    grid.x.unit = {GridUnit::Kind::Centimetre, {}};
    grid.x.snapStep = 20;
    require(near(snapGrid(grid, nullptr).at({1.29, -1.3}), {1.2, -1.5}),
            "each axis has its own unit, and negative places round to the nearest step too");
    grid.x.unit = GridUnit::of(Measure::JD);
    require(snapGrid(grid, nullptr).x.step == 0, "a unit without its profile snaps nothing");
    require(!unavailable(grid.x.unit, nullptr).empty() && unavailable(GridUnit{}, nullptr).empty(),
            "and the menu says why; metres need no profile");
    for (const GridUnit unit : gridUnits()) {
        require(unit.kind != GridUnit::Kind::Measure ||
                    prkos::profile::info(unit.measure).quantity == prkos::profile::Quantity::Length,
                "speeds and times are no units");
    }
    require(gridUnits().size() == 2 + 14, "metres, centimetres and fourteen lengths");
}

void characterUnits(const prkos::profile::MovementProfile& her) {
    GridSettings grid;
    applyPreset(grid, GridPreset::Platforming);
    require(grid.x.major == 1 && grid.x.minor == .1 && grid.x.snapStep == .1, "Platforming's divisions");
    grid.x.snapStep = grid.y.snapStep = .05;
    grid.origin = {2, -1};
    const SnapGrid snap = snapGrid(grid, &her);
    require(near(snap.x.step, .21) && near(snap.y.step, .07), "a twentieth of JD and of JH");
    require(near(snap.at({2.34, -1.11}), {2.42, -1.14}), "a point snaps from the local origin");
    grid.y.snap = false;
    require(near(snapGrid(grid, &her).at({2.34, -1.11}), {2.42, -1.11}),
            "an axis switched off is left alone");

    // Two things moved together keep their distance, wherever they lie on the grid.
    const WorldPoint by = snap.by({.3, -.1}), a{.13, .4}, b{5.91, -2.17};
    require(near(by, {.21, -.07}), "a common way is a whole number of steps");
    require(near((b.x + by.x) - (a.x + by.x), b.x - a.x), "and no thing is rounded on its own");

    // Zoom takes lines away and never changes the step or where a line lies.
    double last = 0;
    for (const double zoom : {400., 120., 30., 8., 1.}) {
        const RulerLines lines = rulerLines(grid.x, &her, zoom, 36, 9);
        require(lines.major * lines.unitM * zoom >= 36 && lines.major >= last, "strong lines keep apart");
        require(lines.minor == 0 || lines.minor * lines.unitM * zoom >= 9, "faint ones too");
        require(near(std::remainder(lines.major, grid.x.major), 0), "a strong line is a whole division");
        require(near(snapGrid(grid, &her).x.step, .21), "the step stays");
        last = lines.major;
    }
    require(rulerLines(grid.x, &her, 120, 36, 9).minor == .1 && rulerLines(grid.x, &her, 8, 36, 9).minor == 0,
            "the faint lines are left out where they would crowd");
    require(readout(grid.x, &her, 2, 6.2) == "1 JD (4.2 m)" && readout({}, nullptr, 0, -1.25) == "-1.25 m",
            "the readout gives the metres beside the unit");
}

void presets(const prkos::profile::MovementProfile& her) {
    GridSettings grid;
    for (const GridPreset preset : gridPresets) {
        applyPreset(grid, preset);
        if (preset != GridPreset::Custom) {
            require(presetOf(grid) == preset, "a preset is recognised: " + std::string(nameOf(preset)));
            require(problemOf(grid.x, &her).empty() && problemOf(grid.y, &her).empty(), "and valid");
        }
        require(unavailable(preset, &her).empty(), "this profile has every measure");
        require(unavailable(preset, nullptr).empty() ==
                    (preset == GridPreset::World || preset == GridPreset::Custom),
                "without one, only the presets in metres");
    }
    grid.x.snapStep = .33;
    require(presetOf(grid) == GridPreset::Custom, "any other choice is Custom");
    for (const double wrong : {0., -1., .00001, 1e6, std::nan("")}) {
        GridAxis axis;
        axis.snapStep = wrong;
        require(!problemOf(axis, nullptr).empty(), "a step of no use is refused");
    }
    GridAxis axis;
    axis.minor = 2;
    require(!problemOf(axis, nullptr).empty(), "a minor division is no longer than the major");
}

void profiles(const std::filesystem::path& sample, const std::filesystem::path& path) {
    const auto write = [&](const std::string& from, const std::string& to) {
        std::ifstream in(sample);
        std::string text(std::istreambuf_iterator<char>(in), {});
        const auto at = text.find(from);
        require(at != std::string::npos, "the sample holds " + from);
        std::ofstream(path) << text.replace(at, from.size(), to);
    };
    LoadedProfile profile;
    GridSettings grid;
    applyPreset(grid, GridPreset::WallJump);
    grid.origin = {2, -1};
    require(profile.load(sample) && profile.problem().empty(), "the sample loads");

    write("\"jumpDistance\": 4.2", "\"jumpDistance\": 0");
    require(!profile.load(path), "a running jump of no length is refused");
    require(profile.problem().find("jumpDistance") != std::string::npos, "by its name");
    require(profile.get() && profile.get()->at(Measure::JD) == 4.2 && profile.path() == sample,
            "the last valid profile stays in force");
    std::ofstream(path) << "{ \"characterHeight\": 1.7";
    require(!profile.load(path) && profile.get(), "and so it does after half a file");

    write("\"jumpDistance\": 4.2", "\"jumpDistance\": 4.25");
    require(profile.load(path) && profile.get()->at(Measure::JD) == 4.25, "a file is read");
    write("\"jumpDistance\": 4.2", "\"jumpDistance\": 4.15");
    require(profile.load(path) && profile.get()->at(Measure::JD) == 4.15, "and the same one read again");
    require(settleUnits(grid, profile.get()).empty() && presetOf(grid) == GridPreset::WallJump,
            "units the new profile has stay");

    write("\"wallJumpDistance\": 3.2, ", "");
    require(profile.load(path), "a character without a wall jump has a profile");
    require(!unavailable(GridUnit::of(Measure::WJD), profile.get()).empty() &&
                !unavailable(GridPreset::WallJump, profile.get()).empty() &&
                unavailable(GridPreset::Platforming, profile.get()).empty() &&
                unavailable(GridUnit::of(Measure::WJH), profile.get()).empty(),
            "which takes only what needs it");
    require(!settleUnits(grid, profile.get()).empty() && grid.x.unit == GridUnit{} &&
                grid.y.unit == GridUnit::of(Measure::WJH) && near(grid.origin, {2, -1}),
            "an axis that counted in it counts in metres again, and only that one");
    write("\"grabReachX\": 0.3", "\"grabReachX\": 0");
    require(profile.load(path) && !unavailable(GridUnit::of(Measure::GRX), profile.get()).empty(),
            "a length of 0 is no unit");
    std::filesystem::remove(path);
    require(!profile.load(path) && profile.get(), "a file that has gone changes nothing");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "usage: grid_tests <sample profile.json> <file to write>");
        const auto her = prkos::profile::load(argv[1]);
        metres();
        characterUnits(her);
        presets(her);
        profiles(argv[1], argv[2]);
        std::puts("grid: all checks passed");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
}
