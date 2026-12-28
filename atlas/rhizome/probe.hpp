/// @file
/// @brief What a test of RHIZOME is handed: a scene of its own, a clock, and a place for what it finds out.
/// @details Every test runs the same Growth as the game does. Probe::grow() lets it tick and looks at it
/// after every tick with checks that know nothing of how it came to its result; whatever else a test expects
/// it says itself. A check of one name may be made a thousand times: the worst of them is kept, and the first
/// that failed. Nothing here draws or waits for a frame.
///
/// @code
///   void straightOn(Probe& t) {
///       auto& scene = t.scene("S0");
///       Growth growth;
///       growth.setRules(t.plain());
///       growth.plant(scene.surfaces, scene.anchor("plane")->at, {1, 0, 0});
///       t.grow(growth, scene, {.heights = 6});
///       t.near("length over the floor", growth.lengthM(), 6 * t.H, .0001 * t.H, "m");
///   }
/// @endcode
#pragma once
#include "atlas/rhizome/presets.hpp"
#include "atlas/rhizome/scene.hpp"
#include "prkos/rhizome/plant.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::rhizome {
class Library;
class Reference;

enum class Status : std::uint8_t { Waiting, Running, Passed, Failed, Blocked, Skipped, Aborted };
inline constexpr std::size_t statusCount = 7;
std::string_view nameOf(Status status);
std::optional<Status> statusFrom(std::string_view name);

/// @brief Which case: a test, one of its variants, and what may be chosen besides. The same key, the same
/// run.
struct CaseKey {
    std::string test, variant;
    std::uint64_t seed = 37;
    /// Rules other than the test's own, for "again with what the sliders say": then it is another case.
    std::optional<rz::GrowthRules> rules;
    std::string text() const; ///< "MOVE-09/lower-left/seed=37"; with rules a hash of them behind it.
    bool operator==(const CaseKey&) const = default;
};

/// @brief One expectation and the worst that was found.
struct Assertion {
    std::string name, unit;
    double expected{}, actual{}, tolerance{};
    bool passed = true;
    std::uint64_t made{};        ///< So many times.
    std::int64_t firstTick = -1; ///< Of the first failure; -1: not during growth.
    std::string note;
};
struct Metric {
    std::string name, unit;
    double value{};
};
/// @brief A line as it was found, in the level's frame.
struct LinePoint {
    rz::Point3 at, normal;
    float alongM{};
    bool gap{}; ///< Nothing is drawn from here to the next.
};
struct Line {
    std::string label;
    std::vector<LinePoint> points;
};
/// @brief The place to look at when a case failed.
struct Failure {
    std::string assertion;
    std::int64_t tick = -1;
    double alongM{};
    Vec3 at{}, normal{}; ///< Level metres.
    bool placed{};
};
struct RunResult {
    CaseKey key;
    int version = 1; ///< Of the test.
    Status status = Status::Waiting;
    std::string reason; ///< Why it is Blocked, Skipped or Aborted, or what was thrown.
    std::string scene;
    std::uint64_t geometry{}; ///< A hash of the shapes: another number, another scene.
    std::string preset;
    int presetVersion{};
    rz::GrowthRules rules; ///< In force at the end.
    double seconds{};      ///< Of this computer.
    std::uint64_t ticks{}; ///< Of its clock.
    std::vector<Assertion> assertions;
    std::vector<Metric> metrics;
    std::vector<std::string> warnings, events, unavailable;
    std::optional<Failure> first;
    std::vector<Line> lines;
    std::vector<rz::Decision> decisions; ///< The last ones before the end, for a failure.
    std::shared_ptr<const Scene> place;  ///< As it stood at the end.

    bool passed() const {
        return status == Status::Passed;
    }
    const Metric* metric(std::string_view name) const;
    /// @return The number that says most: the failed assertion, else the first metric, else the first check.
    std::string brief() const;
};

/// Thrown by a test that can not be made here, with the reason.
struct CannotRun : std::runtime_error {
    using std::runtime_error::runtime_error;
};
/// Thrown out of a test whose run is broken off.
struct BrokenOff {};

inline rz::Plant::Line lineOf(const rz::Growth& growth) {
    return {growth.trail().pages(), growth.trail().points()};
}

/// @brief What whoever runs a test may do meanwhile: stop it, or hold it.
struct Control {
    std::atomic<bool> stop{}, hold{};
    std::atomic<std::uint64_t> ticks{};
};

/// @brief One case under way.
class Probe {
public:
    /// The heroine's height: the measure of everything.
    static constexpr double H = 1.75;

    Probe(const Library& library, RunResult& result, Control& control);
    ~Probe();

    const std::string& variant() const {
        return result_.key.variant;
    }
    std::uint64_t seed() const {
        return result_.key.seed;
    }
    const Library& library() const {
        return library_;
    }

    /// @brief A scene of this case alone: its shapes are shared, where they stand is not.
    Scene& scene(std::string_view id);
    /// @return The anchor. @throws CannotRun when the scene has none of that name.
    const Anchor& anchor(const Scene& scene, std::string_view name) const;

    /// @brief Rules with nothing that pulls but to go on: for paths that must be exact.
    rz::GrowthRules plain() const;
    /// @brief A preset with this case's seed, or what the case asks for instead.
    rz::GrowthRules preset(std::string_view id);

    // What was expected and found. `false`: it does not hold.
    bool is(std::string_view name, bool holds, std::string_view note = {});
    bool near(std::string_view name, double actual, double expected, double tolerance, std::string_view unit);
    bool atMost(std::string_view name, double actual, double most, std::string_view unit);
    bool atLeast(std::string_view name, double actual, double least, std::string_view unit);
    void metric(std::string_view name, double value, std::string_view unit);
    void warn(std::string text);
    void event(std::string text); ///< With the tick it happened at.
    void unavailable(std::string what);

    struct Until {
        double heights = 12;
        int ticks = 600;
        bool settle = true; ///< Pay off what is owed at the end.
    };
    /// @brief Tick a planted tip until it stops, is long enough or time is up, and look at it after every
    /// one.
    /// @param before What happens before a tick, by its number from 0: after transforms, before it reads
    /// them.
    rz::GrowthState grow(rz::Growth& growth, Scene& scene, const Until& until,
                         const std::function<void(int)>& before = {});
    /// @brief The same without looking, for measuring.
    static void run(rz::Growth& growth, const Scene& scene, double heights, int ticks);

    /// @brief Keep a line for the picture and the comparison.
    void keep(const rz::Plant::Line& line, const Scene& scene, std::string label);
    void keep(const rz::Growth& growth, const Scene& scene, std::string label) {
        keep(lineOf(growth), scene, std::move(label));
    }
    /// @brief All branches of a plant as one line with gaps.
    void keep(const rz::Plant& plant, const Scene& scene, const std::string& label);
    /// @brief Compare lines with a surface that was found another way, between their points as well.
    /// @param toleranceM By the role of the patch a stretch lies on.
    /// @param inCorners The share of it that may lie further off than that: tolerance("shell.corner").
    void onSurface(std::span<const rz::Plant::Line> lines, const Scene& scene, const Reference& reference,
                   const std::function<double(rz::Role)>& toleranceM, double inCorners = 0);
    void onSurface(const rz::Growth& growth, const Scene& scene, const Reference& reference,
                   const std::function<double(rz::Role)>& toleranceM) {
        const auto line = lineOf(growth);
        onSurface({&line, 1}, scene, reference, toleranceM);
    }
    /// @brief Remember where to look if the next check fails.
    void look(const Scene& scene, const rz::SurfaceRef& at);
    void look(Vec3 level, Vec3 normal = {0, 0, -1}) {
        focus_ = Failure{{}, tick_, 0, level, normal, true};
    }

    /// @brief Let whoever is in charge stop or hold the run. Called by grow(); call it in other long loops.
    void breathe();
    std::int64_t tick() const {
        return tick_;
    }

private:
    class Watch;
    Assertion& record(std::string_view name, bool passed, double actual, double expected, double tolerance,
                      std::string_view unit, double badness);
    const Library& library_;
    RunResult& result_;
    Control& control_;
    std::vector<std::shared_ptr<Scene>> scenes_;
    std::vector<double> badness_; ///< By assertion.
    std::int64_t tick_ = -1;
    std::optional<Failure> focus_;
    std::vector<rz::Decision> ring_;
    std::size_t ringAt_{};
};
} // namespace atlas::rhizome
