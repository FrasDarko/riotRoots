/// @file
/// @brief The preview run on its own thread: the UI submits requests and reads the newest result.
/// @details The worker owns a `PreviewRun` (and through it the `EffectLibrary` and `EffectSystem`); nothing
/// else touches them. The UI thread never blocks on it:
///
/// - `submit` stores the request as the newest and returns its generation at once. Only the newest request
///   is kept: older ones not yet taken are dropped.
/// - While a long replay or seek runs, a newer request that changes the history, or whose target lies
///   behind what the run has already passed, aborts it; a newer request with the same history and a target
///   still ahead redirects it without starting again.
/// - When the run has reached the request's target it renders (if asked) and publishes one immutable
///   `PreviewResult` with the request's generation. Results are published in generation order; one whose
///   generation is older than `submitted()` is not current, and the UI shows it as outdated (or waits).
/// - `progress()` says what the worker is doing now (for "Replaying 120 / 400").
/// - The destructor aborts what runs and joins the thread.
///
/// The app's image callbacks (`RunCallbacks`) are called on the worker's thread.
///
/// @code
///   using namespace michelsonMorley;
///   PreviewWorker worker({.images = probe, .sampler = sampler, .contentRoot = content});
///   std::uint64_t g = worker.submit({.scenario = scenario, .targetStep = clock.step(),
///                                    .view = {.output = {480, 270}}});
///   // each UI frame:
///   if (auto result = worker.latest(); result && result->frame) {
///       bool current = result->generation == worker.submitted();
///       showPicture(displayFinal(*result->frame, displaySettings), current);
///   }
///   WorkerProgress p = worker.progress();   // p.done / p.total while replaying
/// @endcode
#pragma once
#include "studio/previewRun.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace michelsonMorley {
/// @brief What the UI asks for. Immutable once submitted.
struct PreviewRequest {
    std::shared_ptr<const RunScenario> scenario{};
    std::int64_t targetStep = 0;
    bool render = true;
    RenderRequest view{};
    /// Inspect Lighting: render with the optical inputs of this scene over the run's kept history (the
    /// worker then keeps its scenario even when this request's scenario has another history). Null: normal.
    std::shared_ptr<const PreviewScene> inspect{};
    /// With `inspect`: keep the current state as it is (no seek), whatever `targetStep` says.
    bool inspectOnly = false;
};

/// @brief One published result. Immutable.
struct PreviewResult {
    std::uint64_t generation = 0;
    std::int64_t step = 0;
    double seconds = 0;
    bool reachedTarget = false;
    bool replayed = false; ///< The run started a new world for this result.
    std::uint64_t historyKey = 0;
    std::shared_ptr<const PreviewFrame> frame{}; ///< Null when nothing was rendered.
    std::vector<prkos::aether::StageReport> stageReports{};
    std::vector<std::string> notes{};
    std::vector<AppliedAction> applied{}; ///< Scene actions applied so far in this history.
    std::string error{};                  ///< An exception the run threw; the worker carries on.
};

/// @brief What the worker is doing now.
struct WorkerProgress {
    std::uint64_t generation = 0; ///< Of the request in hand.
    std::int64_t done = 0, total = 0;
    std::int64_t step = 0; ///< The run's step now.
    bool replaying = false;
    bool busy = false;
};

class PreviewWorker {
public:
    explicit PreviewWorker(RunCallbacks callbacks = {});
    ~PreviewWorker();
    PreviewWorker(const PreviewWorker&) = delete;
    PreviewWorker& operator=(const PreviewWorker&) = delete;

    /// @return The request's generation (1, 2, 3, ...).
    std::uint64_t submit(PreviewRequest request);
    /// @return The newest published result, or null.
    std::shared_ptr<const PreviewResult> latest() const;
    /// @return The generation of the newest submitted request.
    std::uint64_t submitted() const;
    WorkerProgress progress() const;
    /// @return The step of the newest result (for the clock's lead limit); 0 before any.
    std::int64_t reachedStep() const;
    /// @return Whether Aether's library and system exist on the worker (from its first scenario on): the
    /// only condition under which the app may say "Aether connected". False before any scenario, and after
    /// a request whose scenario failed before a system was made.
    bool aetherReady() const {
        return ready.load();
    }
    /// @brief Wait until a result of `generation` or newer is published (tests, captures, measurements).
    /// @return It, or null after `timeout`.
    std::shared_ptr<const PreviewResult> waitFor(std::uint64_t generation,
                                                 std::chrono::milliseconds timeout) const;

private:
    void loop();
    void process(const PreviewRequest& request, std::uint64_t generation);
    void publish(std::shared_ptr<const PreviewResult> result);

    PreviewRun run{};
    mutable std::mutex lock{};
    mutable std::condition_variable wake{}, published{};
    std::optional<PreviewRequest> waiting{};
    std::uint64_t waitingGeneration = 0;
    std::uint64_t generations = 0;
    std::shared_ptr<const PreviewResult> newest{};
    WorkerProgress now{};
    bool stopping = false;
    std::atomic<bool> ready{false};
    std::thread thread{}; // last: starts after everything above exists
};
} // namespace michelsonMorley
