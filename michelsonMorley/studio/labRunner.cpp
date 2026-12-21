#include "studio/labRunner.hpp"

#include "studio/files.hpp"

#include <cctype>
#include <ctime>
#include <fstream>

#if defined(__linux__)
#include <unistd.h>
#endif

namespace michelsonMorley {
LabRunner::~LabRunner() {
    state->cancel = true;
    if (thread.joinable()) {
        thread.join();
    }
}

bool LabRunner::start(std::shared_ptr<const SeriesDescription> series, RunCallbacks callbacks,
                      LabVersions versions) {
    if (!series || state->running) {
        return false;
    }
    current = series;
    return launch(std::move(series), nullptr, std::move(callbacks), std::move(versions));
}

bool LabRunner::resumable() const {
    const std::shared_ptr<const LabReport> last = report();
    return !state->running && current && last && last->partial && last->stoppedCount.has_value();
}

bool LabRunner::resume(RunCallbacks callbacks, LabVersions versions) {
    if (!resumable()) {
        return false;
    }
    const std::shared_ptr<const LabReport> earlier = report();
    std::optional<SeriesDescription> rest = remainingSeries(*current, *earlier);
    if (!rest) {
        return false;
    }
    return launch(std::make_shared<const SeriesDescription>(std::move(*rest)), earlier, std::move(callbacks),
                  std::move(versions));
}

bool LabRunner::launch(std::shared_ptr<const SeriesDescription> series, std::shared_ptr<const LabReport> earlier,
                       RunCallbacks callbacks, LabVersions versions) {
    if (thread.joinable()) {
        thread.join(); // the last run has ended: its thread only returns
    }
    // A fresh state: a late write of the last run can never reach the new one.
    state = std::make_shared<State>();
    state->running = true;
    if (earlier) {
        for (const LabSample& s : earlier->samples) {
            if (s.count != *earlier->stoppedCount) {
                state->samples.push_back(s);
            }
        }
    }
    ++serial;
    std::shared_ptr<State> shared = state;
    thread = std::thread([shared, series, earlier, callbacks = std::move(callbacks),
                          versions = std::move(versions)] {
        auto report = std::make_shared<LabReport>(runSeries(
            *series,
            [&](const LabProgress& p) {
                {
                    const std::lock_guard<std::mutex> hold(shared->lock);
                    shared->progress = p;
                }
                return !shared->cancel.load();
            },
            callbacks,
            [&](const LabSample& sample) {
                const std::lock_guard<std::mutex> hold(shared->lock);
                shared->samples.push_back(sample);
                ++shared->progress.done;
            }));
        report->appVersion = versions.app;
        report->engineVersion = versions.engine;
        report->notes.push_back("measured on a thread of its own while the editor's window ran (its UI and "
                                "the paused preview share the machine)");
        if (earlier) {
            report = std::make_shared<LabReport>(joinReports(*earlier, *report));
        }
        {
            const std::lock_guard<std::mutex> hold(shared->lock);
            shared->report = std::move(report);
        }
        shared->running = false;
    });
    return true;
}

void LabRunner::cancel() {
    state->cancel = true;
}

bool LabRunner::running() const {
    return state->running;
}

bool LabRunner::cancelling() const {
    return state->cancel;
}

LabProgress LabRunner::progress() const {
    const std::lock_guard<std::mutex> hold(state->lock);
    return state->progress;
}

std::size_t LabRunner::sampleCount() const {
    const std::lock_guard<std::mutex> hold(state->lock);
    return state->samples.size();
}

std::vector<LabSample> LabRunner::samplesFrom(std::size_t from) const {
    const std::lock_guard<std::mutex> hold(state->lock);
    if (from >= state->samples.size()) {
        return {};
    }
    return {state->samples.begin() + std::ptrdiff_t(from), state->samples.end()};
}

std::shared_ptr<const LabReport> LabRunner::report() const {
    const std::lock_guard<std::mutex> hold(state->lock);
    return state->report;
}

std::shared_ptr<const SeriesDescription> LabRunner::series() const {
    return current;
}

std::string labReportStem(std::string_view label, std::chrono::system_clock::time_point at) {
    std::string clean;
    for (const char c : label) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) {
            clean += char(std::tolower(u));
        } else if (!clean.empty() && clean.back() != '-') {
            clean += '-';
        }
    }
    while (!clean.empty() && clean.back() == '-') {
        clean.pop_back();
    }
    const std::time_t seconds = std::chrono::system_clock::to_time_t(at);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &utc);
    return "lab-" + (clean.empty() ? std::string("series") : clean) + "-" + stamp;
}

LabFiles writeLabReport(const std::filesystem::path& folder, const std::string& stem, const LabReport& report,
                        const SeriesDescription* series) {
    LabFiles files;
    files.csv = folder / (stem + ".csv");
    files.json = folder / (stem + ".json");
    files.error = writeOwnFile(files.csv, labCsv(report));
    if (files.error.empty()) {
        files.error = writeOwnFile(files.json, labJson(report, series).dump(2) + "\n");
    }
    if (!files.error.empty()) {
        files.csv.clear();
        files.json.clear();
    }
    return files;
}

std::optional<std::uint64_t> processResidentBytes() {
#if defined(__linux__)
    std::ifstream statm("/proc/self/statm");
    std::uint64_t size = 0, resident = 0;
    if (statm >> size >> resident) {
        const long page = sysconf(_SC_PAGESIZE);
        if (page > 0) {
            return resident * std::uint64_t(page);
        }
    }
#endif
    return std::nullopt;
}
} // namespace michelsonMorley
