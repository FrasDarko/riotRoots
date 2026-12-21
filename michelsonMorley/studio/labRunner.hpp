/// @file
/// @brief The Performance Lab on a thread of its own: start a fixed series, follow its progress and its
/// samples as they are taken, cancel it, take the report; the report's files; the process's own memory.
/// @details `LabRunner` runs `runSeries` (performanceLab.hpp) on its own thread, never on the UI thread and
/// never on the preview's worker: it builds its own `PreviewRun`s, so the preview's library, system and
/// history are untouched, and the series description it was given is immutable (the inputs measured stay
/// locked by construction while it runs). The UI polls it each frame: `progress()`, the samples taken so far
/// (`samplesFrom` returns only the new ones, for live graphs) and, once the run ends, `report()`. `cancel()`
/// stops before the next measured frame; the report then is partial with where it stopped. The destructor
/// cancels and joins.
///
/// `writeLabReport` writes the samples as CSV and the summary as JSON (`labCsv`, `labJson`) into a folder of
/// the user's (the app gives `<local folder>/reports`), never into the content.
///
/// `processResidentBytes` is a real reading: the resident memory of this whole process (Linux:
/// /proc/self/statm), not Aether's images (those are planned, never measured here); empty elsewhere.
///
/// @code
///   using namespace michelsonMorley;
///   LabRunner lab;
///   lab.start(std::make_shared<const SeriesDescription>(series), preview.setup().callbacks);
///   // each frame:
///   for (const LabSample& s : lab.samplesFrom(shown)) { graph.add(s); ++shown; }
///   if (const auto report = lab.report()) { table(report->summaries); }
///   if (cancelPressed) { lab.cancel(); }
///   LabFiles files = writeLabReport(local / "reports", labReportStem(series.label, now), *report, &series);
/// @endcode
#pragma once
#include "studio/performanceLab.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace michelsonMorley {
/// @brief Versions written into the report.
struct LabVersions {
    std::string app = "unknown", engine = "unknown";
};

class LabRunner {
public:
    LabRunner() = default;
    /// @brief Cancels a running series and joins its thread.
    ~LabRunner();
    LabRunner(const LabRunner&) = delete;
    LabRunner& operator=(const LabRunner&) = delete;

    /// @brief Run a series on the runner's thread. @return False, and nothing starts, while one runs.
    bool start(std::shared_ptr<const SeriesDescription> series, RunCallbacks callbacks = {},
               LabVersions versions = {});
    /// @brief Continue the last series after it was cancelled: its `remainingSeries` on the runner's thread,
    /// then one report of both (`joinReports`). The samples kept from before come first, so the graphs go on
    /// where they were. `series()` stays the whole description. @return False, and nothing starts, while one
    /// runs or when the last report is not partial.
    bool resume(RunCallbacks callbacks = {}, LabVersions versions = {});
    /// @return Whether the last run ended cancelled and can be continued.
    bool resumable() const;
    /// @brief Stop before the next measured frame (the report is marked partial).
    void cancel();
    /// @return Whether a series is being measured.
    bool running() const;
    /// @return Whether cancel was asked of the current or last run.
    bool cancelling() const;
    /// @return Where the run is (measured frames done of all).
    LabProgress progress() const;
    /// @return How many samples the current or last run has taken.
    std::size_t sampleCount() const;
    /// @return Copies of the samples from index `from` on.
    std::vector<LabSample> samplesFrom(std::size_t from) const;
    /// @return The report of the last run once it ended; null while running or before any run.
    std::shared_ptr<const LabReport> report() const;
    /// @return The series of the current or last run; null before any.
    std::shared_ptr<const SeriesDescription> series() const;
    /// @return Grows with every start.
    std::uint64_t runSerial() const {
        return serial;
    }

private:
    bool launch(std::shared_ptr<const SeriesDescription> run, std::shared_ptr<const LabReport> earlier,
                RunCallbacks callbacks, LabVersions versions);

    struct State {
        std::mutex lock;
        LabProgress progress{};
        std::vector<LabSample> samples{};
        std::shared_ptr<const LabReport> report{};
        std::atomic<bool> cancel{false};
        std::atomic<bool> running{false};
    };
    std::shared_ptr<State> state = std::make_shared<State>();
    std::shared_ptr<const SeriesDescription> current{};
    std::thread thread{};
    std::uint64_t serial = 0;
};

/// @return "lab-<label>-YYYYMMDD-HHMMSS" (UTC), with the label reduced to letters, digits and '-'.
std::string labReportStem(std::string_view label, std::chrono::system_clock::time_point at);

/// @brief Where the report went.
struct LabFiles {
    std::filesystem::path csv{}, json{};
    std::string error{}; ///< Empty on success.
};
/// @brief Write `<stem>.csv` (every sample) and `<stem>.json` (description, summaries, marks, units).
LabFiles writeLabReport(const std::filesystem::path& folder, const std::string& stem, const LabReport& report,
                        const SeriesDescription* series);

/// @return The resident memory of this process in bytes, a measurement; empty where it cannot be read.
std::optional<std::uint64_t> processResidentBytes();
} // namespace michelsonMorley
