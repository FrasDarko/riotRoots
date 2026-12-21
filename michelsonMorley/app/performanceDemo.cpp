// The Performance workspace's demos (`--demo profile`, `--demo lab`), played through the same commands the
// panels send; see app/demo.hpp.
#include "app/demo.hpp"
#include "app/workbench.hpp"
#include "panels/performance.hpp"

namespace michelsonMorley {
namespace {
/// `profile`: furnace-burst in Preview Solo, paused at the flash (step 9, or `--step`); the Performance
/// workspace with the Medium profile document open, its passes table shown, then a memory budget of 24 MiB
/// applied: Aether answers with a smaller transfer than Medium asks for, and the table gives both sizes and
/// the reason. `lab`: the same flash, then a short series (control, 1, 5 and 10 instances, a few frames at
/// Low, 320 x 180) measured on the lab's thread, and its graphs and table.
class PerformanceDemo final : public Demo {
public:
    enum class Mode { Profile, Lab };
    PerformanceDemo(const Options& options, Mode shown) : target(options.step.value_or(9)), mode(shown) {}

    void frame(Workbench& bench) override {
        ++frames;
        Preview& preview = bench.preview();
        Document* effect = bench.store().find(effectDoc);
        Document* profile = bench.store().find(profileDoc);
        switch (stage) {
        case Stage::Open:
            bench.showWorkspace("Performance");
            effectDoc = bench.load("effects/furnace-burst.json");
            if (mode == Mode::Profile) {
                profileDoc = bench.load("michelsonMorley/profiles/medium.profile.json");
            }
            bench.layout().bottom = .46f; // room for the table or the graphs
            showPerformanceTab(bench.workspace(), mode == Mode::Profile ? 0 : 1);
            stage = Stage::Loaded;
            break;
        case Stage::Loaded:
            if (effect && effect->active() && (mode == Mode::Lab || (profile && !profile->flags().loading))) {
                preview.solo(effect->stableId());
                preview.clock().pause();
                preview.clock().seekStep(target);
                waitFrom = frames;
                stage = Stage::AtFlash;
            }
            break;
        case Stage::AtFlash:
            if (frames > waitFrom + 2 && preview.settled() && preview.result() && preview.result()->frame &&
                preview.result()->frame->step == target) {
                if (mode == Mode::Profile) {
                    applyProfileMemory(bench.workspace(), bench, std::uint64_t(24) << 20);
                    waitFrom = frames;
                    stage = Stage::Applied;
                } else {
                    stage = Stage::Measure;
                }
            }
            break;
        case Stage::Applied:
            // The picture planned with the budget (its plan names the limit).
            if (frames > waitFrom + 2 && preview.settled() && preview.result() && preview.result()->frame &&
                !preview.result()->frame->plan.limitedBy.empty()) {
                stage = Stage::Done;
            }
            break;
        case Stage::Measure:
            // The effect's text may still be on its way to the lab: try until the series starts.
            if (startShortSeries(bench.workspace(), bench, "furnace-burst", {1, 5, 10}, 6)) {
                stage = Stage::Measuring;
            }
            break;
        case Stage::Measuring:
            if (seriesEnded(bench.workspace())) {
                stage = Stage::Done;
            }
            break;
        case Stage::Done:
            break;
        }
    }
    bool done() const override {
        return stage == Stage::Done;
    }

private:
    enum class Stage { Open, Loaded, AtFlash, Applied, Measure, Measuring, Done };

    std::int64_t target;
    Mode mode;
    Stage stage = Stage::Open;
    DocumentId effectDoc = 0, profileDoc = 0;
    std::uint64_t frames = 0, waitFrom = 0;
};
} // namespace

std::unique_ptr<Demo> makePerformanceDemo(std::string_view name, const Options& options) {
    if (name == "profile") {
        return std::make_unique<PerformanceDemo>(options, PerformanceDemo::Mode::Profile);
    }
    if (name == "lab") {
        return std::make_unique<PerformanceDemo>(options, PerformanceDemo::Mode::Lab);
    }
    return nullptr;
}

std::vector<std::string> performanceDemoNames() {
    return {"profile", "lab"};
}
} // namespace michelsonMorley
