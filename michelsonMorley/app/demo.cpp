#include "app/demo.hpp"

#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "studio/effectModel.hpp"
#include "studio/sceneEdit.hpp"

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

/// `slit-wall`: the work order's second flow (05.4 point 5) on the Fog Chamber, through the Scene workspace's
/// own viewport tools. The burst starts at 0 s and the full wall is switched off; at the flash (step 9, or
/// `--step`) the Add Obstacle tool drags a Slit Wall from (-3.2, -8) to (-2.8, 8), between the explosion and
/// the right side, and its gap is set to 0.5 m as the Inspector does (Inspect Lighting shows its occlusion at
/// once); then the Select tool drags it right and up in three steps, each shown before the next, and lets go
/// (one history entry). `slit-wall-place` stops after placing it. `scene`: the same flash with the chamber's
/// own three-slit variant switched on and selected (tree and Obstacle Inspector).
class SceneDemo final : public Demo {
public:
    enum class Mode { Scene, SlitPlace, SlitMove };
    SceneDemo(const Options& options, Mode shown) : target(options.step.value_or(9)), mode(shown) {}

    void frame(Workbench& bench) override {
        ++frames;
        Preview& preview = bench.preview();
        Document* doc = bench.store().find(document);
        switch (stage) {
        case Stage::Open:
            document = bench.open("michelsonMorley/scenes/fog-chamber.scene.json");
            bench.showWorkspace("Scene");
            stage = Stage::Loaded;
            break;
        case Stage::Loaded:
            if (doc && !doc->flags().loading) {
                SceneReadResult read = readScene(doc->text());
                if (!read.ok()) {
                    stage = Stage::Done;
                    break;
                }
                bench.activate(document);
                bench.setSceneDocument(document);
                bench.selection("Scene").document = document;
                setUp(*doc, std::move(read.scene));
                preview.playScene();
                preview.clock().pause();
                preview.clock().seekStep(target);
                shownFrom(Stage::AtFlash);
            }
            break;
        case Stage::AtFlash:
            if (doc && shown(preview, false)) {
                if (mode == Mode::Scene) {
                    bench.selection("Scene").only("obstacles[slits]");
                    stage = Stage::Done;
                    break;
                }
                chooseSceneAddTool(bench.workspace(), ShapeKind::SlitWall);
                point(bench, {-3.2, -8}, Press);
                stage = Stage::AddDrag;
            }
            break;
        case Stage::AddDrag:
            point(bench, {-2.8, 8}, Hold);
            stage = Stage::AddRelease;
            break;
        case Stage::AddRelease:
            point(bench, {-2.8, 8}, Release);
            widenGap(*doc);
            bench.workspace().activeTool = 0; // Select
            shownFrom(Stage::Placed);
            break;
        case Stage::Placed:
            if (doc && shown(preview, true)) {
                if (mode == Mode::SlitPlace) {
                    stage = Stage::Done;
                    break;
                }
                point(bench, grab, Press);
                shownFrom(Stage::Moving);
            }
            break;
        case Stage::Moving: {
            const bool next = moves == 0 || shown(preview, true);
            if (next && moves == 3) {
                point(bench, at, Release);
                stage = Stage::Done;
                break;
            }
            if (next) {
                ++moves;
                at = {grab.x + .5 * moves, grab.y - .25 * moves};
                waitFrom = frames;
            }
            point(bench, at, Hold); // held while the picture of this step is made
            break;
        }
        case Stage::Done:
            break;
        }
    }
    bool done() const override {
        return stage == Stage::Done;
    }

private:
    enum class Stage { Open, Loaded, AtFlash, AddDrag, AddRelease, Placed, Moving, Done };
    enum Button { Press, Hold, Release };

    void shownFrom(Stage next) {
        waitFrom = frames;
        stage = next;
    }
    /// The picture of the latest inputs at the flash (and, when asked, an Inspect Lighting one).
    bool shown(const Preview& preview, bool inspected) const {
        return frames > waitFrom + 2 && preview.settled() && preview.result() && preview.result()->frame &&
               preview.result()->frame->step == target && preview.result()->frame->inspected == inspected;
    }
    /// The left button at a plane point, given to the active viewport tool as the viewport would. The
    /// window units are the picture's own pixels: the tool only needs them to be consistent.
    void point(Workbench& bench, WorldPoint world, Button button) {
        const DisplayImage& picture = bench.preview().picture();
        ViewportFrame frame;
        frame.fit = {0, 0, double(picture.width), double(picture.height), picture.width, picture.height};
        frame.map = picture.map;
        frame.picture = !picture.empty();
        frame.panelMax = {float(picture.width), float(picture.height)};
        ViewportPointer p;
        p.panel = frame.toPanel(world);
        p.world = world;
        p.hovered = true;
        p.pressed = button == Press;
        p.down = button != Release;
        p.released = button == Release;
        if (ViewportTool* tool = bench.workspace().tool()) {
            tool->pointer(bench, frame, p);
        }
    }
    /// The burst starts with the scene; the full wall is off (the slit variant on for `scene`).
    void setUp(Document& doc, PreviewScene scene) {
        for (SceneInstance& in : scene.instances) {
            in.startSeconds = 0.0;
        }
        for (SceneObstacle& o : scene.obstacles) {
            const bool on = mode == Mode::Scene && o.id == "slits";
            o.enabled = on;
            o.visible = on;
        }
        doc.edit("Set up the flash experiment", "", writeScene(scene));
    }
    /// The Inspector's Gap field: 0.5 m openings (12.5 cells of the medium profile's transfer grid).
    void widenGap(Document& doc) {
        SceneReadResult read = readScene(doc.text());
        const int i = obstacleIndex(read.scene, "slit-wall");
        if (i >= 0) {
            read.scene.obstacles[std::size_t(i)].shape.gapM = .5;
            doc.edit("Set gapM of slit-wall", "obstacles[slit-wall]", writeScene(read.scene));
        }
    }

    std::int64_t target;
    Mode mode;
    Stage stage = Stage::Open;
    DocumentId document = 0;
    WorldPoint grab{-3, 2}, at{-3, 2}; ///< On a solid part of the wall (its centre is the middle slit).
    int moves = 0;
    std::uint64_t frames = 0, waitFrom = 0;
};

/// `lighting`: the Fog Chamber in the Lighting workspace with the three-slit wall at the flash (step 9, or
/// `--step`), the Light channel (raw R-HRC) and the probe on a point behind the wall (3, 0), shown in the
/// Probe tab. `compare`: the same flash in the Final channel; the A/B runs ambient fog (A) against R-HRC (B)
/// and no medium at that step, shown split in the viewport with the Compare tab. `experiment`: the first
/// experiment of 06.3 through its guided panel, steps 1 and 2 (the full wall, with its measured check).
class LightingDemo final : public Demo {
public:
    enum class Mode { Probe, Compare, Experiment };
    LightingDemo(const Options& options, Mode shown) : target(options.step.value_or(9)), mode(shown) {}

    void frame(Workbench& bench) override {
        ++frames;
        Preview& preview = bench.preview();
        Document* doc = bench.store().find(document);
        switch (stage) {
        case Stage::Open:
            bench.showWorkspace("Lighting");
            if (mode == Mode::Experiment) {
                target = experimentStepIndex;
                showLightingTab(bench.workspace(), 1);
                setUpLightingExperiment(bench, bench.workspace(), 1);
                shownFrom(Stage::Step1);
                break;
            }
            document = bench.open("michelsonMorley/scenes/fog-chamber.scene.json");
            stage = Stage::Loaded;
            break;
        case Stage::Loaded:
            if (doc && !doc->flags().loading) {
                SceneReadResult read = readScene(doc->text());
                if (!read.ok()) {
                    stage = Stage::Done;
                    break;
                }
                for (SceneInstance& in : read.scene.instances) {
                    in.startSeconds = 0.0;
                }
                for (SceneObstacle& o : read.scene.obstacles) {
                    o.enabled = o.visible = o.id == "slits"; // the three-slit wall instead of the full one
                }
                doc->edit("Set up the flash with the slit wall", "", writeScene(read.scene));
                bench.activate(document);
                bench.setSceneDocument(document);
                preview.playScene();
                preview.clock().pause();
                preview.clock().seekStep(target);
                setChannel(bench, mode == Mode::Probe ? LightingChannel::Light : LightingChannel::Final);
                if (mode == Mode::Probe) {
                    // The flash would take white alone: a display scale that shows the beams too.
                    preview.view.scale = {.automatic = false, .scale = 4};
                }
                shownFrom(Stage::AtFlash);
            }
            break;
        case Stage::AtFlash:
            if (shown(preview)) {
                if (mode == Mode::Probe) {
                    preview.view.probe = WorldPoint{3, 0}; // behind the middle slit
                    showLightingTab(bench.workspace(), 0);
                    shownFrom(Stage::Probed);
                } else {
                    CompareBench& ab = bench.compare();
                    ab.mode = CompareBench::Mode::Split;
                    ab.open = true;
                    ab.runFogModes(bench);
                    showLightingTab(bench.workspace(), 2);
                    shownFrom(Stage::Comparing);
                }
            }
            break;
        case Stage::Probed:
            if (shown(preview) && preview.result()->frame->probe) {
                stage = Stage::Done;
            }
            break;
        case Stage::Comparing:
            if (!bench.compare().running() && bench.compare().a() && bench.compare().b() && shown(preview)) {
                stage = Stage::Done;
            }
            break;
        case Stage::Step1:
            if (shown(preview)) {
                setUpLightingExperiment(bench, bench.workspace(), 2);
                shownFrom(Stage::Step2);
            }
            break;
        case Stage::Step2:
            if (shown(preview)) {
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
    enum class Stage { Open, Loaded, AtFlash, Probed, Comparing, Step1, Step2, Done };
    void shownFrom(Stage next) {
        waitFrom = frames;
        stage = next;
    }
    bool shown(const Preview& preview) const {
        return frames > waitFrom + 2 && preview.settled() && preview.result() && preview.result()->frame &&
               preview.result()->frame->step == target;
    }

    std::int64_t target;
    Mode mode;
    Stage stage = Stage::Open;
    DocumentId document = 0;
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
    if (name == "scene") {
        return std::make_unique<SceneDemo>(options, SceneDemo::Mode::Scene);
    }
    if (name == "slit-wall") {
        return std::make_unique<SceneDemo>(options, SceneDemo::Mode::SlitMove);
    }
    if (name == "slit-wall-place") {
        return std::make_unique<SceneDemo>(options, SceneDemo::Mode::SlitPlace);
    }
    if (name == "lighting") {
        return std::make_unique<LightingDemo>(options, LightingDemo::Mode::Probe);
    }
    if (name == "compare") {
        return std::make_unique<LightingDemo>(options, LightingDemo::Mode::Compare);
    }
    if (name == "experiment") {
        return std::make_unique<LightingDemo>(options, LightingDemo::Mode::Experiment);
    }
    if (std::unique_ptr<Demo> device = makeDeviceDemo(name, options)) {
        return device;
    }
    return makePerformanceDemo(name, options);
}

std::vector<std::string> demoNames() {
    std::vector<std::string> names = {"effect",  "effect-fields", "effect-texture",  "effect-play",
                                      "scene",   "slit-wall",     "slit-wall-place", "lighting",
                                      "compare", "experiment"};
    for (std::string& n : performanceDemoNames()) {
        names.push_back(std::move(n));
    }
    for (std::string& n : deviceDemoNames()) {
        names.push_back(std::move(n));
    }
    return names;
}
} // namespace michelsonMorley
