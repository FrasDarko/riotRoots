#include "app/demo.hpp"

#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "studio/effectModel.hpp"

namespace michelsonMorley {
namespace {
/// `effect`: open furnace-burst, Preview Solo, pause at the flash, raise `power`, show the Artist inspector.
/// `effect-fields`: the same flash; widen the sparks' speed in the Advanced inspector and show their colour
/// curve in the Curves tab. `effect-texture`: the same flash; the fireball atlas with its cells and Frame
/// Info. `effect-play`: play from the start until step 40 (small Low pictures).
class EffectDemo final : public Demo {
public:
    enum class Mode { Artist, Fields, Texture, Play };
    EffectDemo(const Options& options, Mode shown) : target(options.step.value_or(9)), mode(shown) {}

    void frame(Workbench& bench) override {
        ++frames;
        Preview& preview = bench.preview();
        Document* doc = bench.store().find(document);
        switch (stage) {
        case Stage::Open:
            document = bench.open("effects/furnace-burst.json");
            bench.showWorkspace("Effect");
            stage = Stage::Loaded;
            break;
        case Stage::Loaded:
            if (doc && doc->active()) {
                preview.solo(doc->stableId());
                if (mode == Mode::Play) {
                    preview.clock().restart();
                    preview.clock().play();
                    stage = Stage::Playing;
                    break;
                }
                preview.clock().pause();
                preview.clock().seekStep(target);
                stage = Stage::AtFlash;
            }
            break;
        case Stage::Playing:
            if (preview.clock().step() >= 40 && preview.reachedStep() >= 30) {
                stage = Stage::Done;
            }
            break;
        case Stage::AtFlash:
            if (preview.settled() && preview.result() && preview.result()->frame &&
                preview.result()->frame->step == target) {
                stage = Stage::Edited;
                edit(bench, *doc);
            }
            break;
        case Stage::Edited:
            if (doc && doc->active() && doc->active()->serial != revision) {
                waitFrom = frames;
                stage = Stage::Shown;
            }
            break;
        case Stage::Shown:
            if (frames > waitFrom + 2 && preview.settled()) {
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
    enum class Stage { Open, Loaded, Playing, AtFlash, Edited, Shown, Done };

    void edit(Workbench& bench, Document& doc) {
        revision = doc.active() ? doc.active()->serial : 0;
        if (mode == Mode::Texture) {
            bench.selection("Effect").only("textures[fireball]");
            showEffectTab(bench.workspace(), 1);
            stage = Stage::Shown;
            return;
        }
        if (mode == Mode::Fields) {
            doc.setValue("/emitters/1/particle/speed", Json::array({6, 14}), "Set sparks speed");
            bench.selection("Effect").only("emitters[sparks]/particle");
            showEffectTab(bench.workspace(), 1);
            focusEffectCurve(bench.workspace(), "/emitters/1/particle/colourOverLife");
            return;
        }
        if (const JsonText* json = doc.json()) {
            for (const ArtistParameter& p : artistParameters(json->value())) {
                if (p.name == "power") {
                    doc.setValue(p.pointer + "/default", 2.5, "Set power");
                }
            }
        }
        bench.selection("Effect").only("parameters[power]");
        showEffectTab(bench.workspace(), 0);
    }

    std::int64_t target;
    Mode mode;
    Stage stage = Stage::Open;
    DocumentId document = 0;
    std::uint64_t revision = 0;
    std::uint64_t frames = 0, waitFrom = 0;
};
} // namespace

std::unique_ptr<Demo> makeDemo(std::string_view name, const Options& options) {
    if (name == "effect") {
        return std::make_unique<EffectDemo>(options, EffectDemo::Mode::Artist);
    }
    if (name == "effect-fields") {
        return std::make_unique<EffectDemo>(options, EffectDemo::Mode::Fields);
    }
    if (name == "effect-texture") {
        return std::make_unique<EffectDemo>(options, EffectDemo::Mode::Texture);
    }
    if (name == "effect-play") {
        return std::make_unique<EffectDemo>(options, EffectDemo::Mode::Play);
    }
    return nullptr;
}

std::vector<std::string> demoNames() {
    return {"effect", "effect-fields", "effect-texture", "effect-play"};
}
} // namespace michelsonMorley
