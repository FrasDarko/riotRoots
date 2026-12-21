// What the preview's scenario is made of: effect texts from open documents and files, revisions while
// playing, mutes, the worker's "Aether connected" and the picture's own quality (work order 01.4, 03.1,
// 07.1).
#include "studio/previewInputs.hpp"
#include "studio/previewWorker.hpp"
#include "tests/studioFixtures.hpp"

#include "prkos/aether/library.hpp"

#include <algorithm>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;
namespace aether = prkos::aether;

namespace {
bool contains(const std::vector<std::string>& list, const std::string& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

const EffectText* textOf(const CollectedEffects& c, const std::string& id) {
    for (const EffectText& e : c.effects) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

EffectText effectText(std::string id, std::string text) {
    return {.id = std::move(id), .text = std::move(text)};
}
} // namespace

MM_TEST(sourcesPreferOpenDocumentsThenReadFiles) {
    const std::filesystem::path root = contentWithFixtures();
    writeText(root / "effects/caller.json", R"({"schema": "prkos.aether.effect/1", "id": "caller",
 "emitters": [{"id": "a", "bursts": [{"at": 0, "count": 1}], "events": [{"on": "death", "effect": "sparks"}]}]}
)");
    JobQueue jobs{JobQueue::Mode::Manual};
    Catalog catalog{CatalogRoots{root}, jobs};
    DocumentStore store{StoreSetup{root, &jobs, nullptr, &catalog, nullptr, {}, std::chrono::seconds(30)}};
    catalog.rescan();
    store.settle();
    const DocumentId open = store.open(root / "effects/explosion.json");
    store.settle();
    Document& doc = *store.find(open);
    require(doc.active().has_value(), "the explosion is valid and active");
    require(doc.setValue("/name", "Edited explosion").ok, "an edit of the open document");
    store.settle();

    EffectSources sources(jobs);
    const std::vector<std::string> wanted{"explosion", "caller", "ghost"};
    CollectedEffects first = sources.collect(wanted, store, catalog);
    require(textOf(first, "explosion") && textOf(first, "explosion")->text == doc.active()->text,
            "the open document's active revision, not the file");
    require(contains(first.fromDocuments, "explosion"), "and it says so");
    require(contains(first.reading, "caller"), "the caller's file is being read");
    require(contains(first.missing, "ghost"), "an id nobody has is missing");
    const std::uint64_t before = sources.serial();
    jobs.waitIdle();
    jobs.drain();
    require(sources.serial() > before, "the file's arrival is announced");

    CollectedEffects second = sources.collect(wanted, store, catalog);
    require(textOf(second, "caller") != nullptr, "the caller now comes from its file");
    require(textOf(second, "sparks") != nullptr || contains(second.reading, "sparks"),
            "what the caller's events start is collected too");
    jobs.waitIdle();
    jobs.drain();
    CollectedEffects third = sources.collect(wanted, store, catalog);
    require(textOf(third, "sparks") != nullptr && third.reading.empty(), "transitively, once read");
}

MM_TEST(recoveredTabPreviewsItsOwnRevision) {
    const auto root = contentWithFixtures();
    JobQueue jobs{JobQueue::Mode::Manual};
    Catalog catalog{CatalogRoots{root}, jobs};
    DocumentStore store{StoreSetup{root, &jobs, nullptr, &catalog, nullptr, {}}};
    EffectSources sources(jobs);
    const DocumentId source = store.open(root / "effects/sparks.json");
    store.settle();
    const Document& original = *store.find(source);
    Draft draft;
    draft.relativePath = original.relativePath();
    draft.base = original.base();
    draft.text = replaced(original.text(), "\"rate\": 120", "\"rate\": 0");
    const DocumentId restored = store.openDraft(draft);
    store.settle();
    const std::vector<std::string> wanted{"sparks"};
    const auto first = sources.collect(wanted, store, catalog, source);
    const auto second = sources.collect(wanted, store, catalog, restored);
    require(first.effects.size() == 1 && first.effects.front().text == original.text(), "original tab");
    require(second.effects.size() == 1 && second.effects.front().text == draft.text, "recovered tab");
    const auto serial = store.activeSerial();
    store.close(source);
    require(store.activeSerial() != serial, "closing a source invalidates the preview");
}

MM_TEST(editsWhilePlayingAreLiveRevisionsAndPausedEditsReplay) {
    PreviewEffects effects;
    const EffectText a1 = effectText("a", "{\"v\": 1}"), a2 = effectText("a", "{\"v\": 2}"),
                     a3 = effectText("a", "{\"v\": 3}"), b1 = effectText("b", "{\"w\": 1}");
    require(updatePreviewEffects(effects, std::vector{a1, b1}, 0, false), "the first texts are the base");
    require(effects.base.size() == 2 && effects.live.empty(), "two effects, nothing live");
    require(!updatePreviewEffects(effects, std::vector{a1, b1}, 10, true), "the same texts change nothing");

    require(updatePreviewEffects(effects, std::vector{a2, b1}, 30, true), "an edit while playing");
    require(effects.live.size() == 1 && effects.live[0].step == 30 && effects.live[0].effect.text == a2.text,
            "a live revision at the current step, as a hot reload");
    require(effects.base[0].text == a1.text, "the history before it keeps the old revision");
    updatePreviewEffects(effects, std::vector{a3, b1}, 30, true);
    require(effects.live.size() == 1 && effects.live[0].effect.text == a3.text,
            "one live revision per effect and step: the newest");
    require(effects.newest("a")->text == a3.text, "the newest text is the live one");

    require(updatePreviewEffects(effects, std::vector{a2, b1}, 40, false), "an edit while paused");
    require(effects.live.empty() && effects.base[0].text == a2.text,
            "paused: the history replays with the new revision");

    updatePreviewEffects(effects, std::vector{a3, b1}, 50, true);
    require(foldLiveRevisions(effects), "Replay to Current Time folds");
    require(effects.live.empty() && effects.base[0].text == a3.text, "into the base");
    require(updatePreviewEffects(effects, std::vector{a3}, 60, true) && effects.base.size() == 1,
            "a vanished effect changes the base even while playing");
}

MM_TEST(mutedEmittersEmitNothingAndStayValid) {
    const std::string text = readText(aetherFixtures() / "valid" / "explosion.json");
    const Json effect = Json::parse(text);
    std::set<std::string> all;
    for (const Json& e : effect["emitters"]) {
        all.insert(e["id"].get<std::string>());
    }
    require(all.size() >= 2, "the fixture has several emitters");
    const std::string first = *all.begin();
    const std::string muted = mutedVariant(text, {first});
    const aether::ParseResult parsed = aether::parseEffect(muted, "muted");
    require(parsed.definition != nullptr, "the variant is still a valid effect");
    const Json variant = Json::parse(muted);
    for (const Json& e : variant["emitters"]) {
        if (e["id"] == first) {
            require(e["rate"] == 0, "a muted emitter has no rate");
            require(!e.contains("bursts") || e["bursts"].empty(), "and no bursts");
        }
    }
    require(mutedVariant(text, {}) == text, "nothing muted: the text itself");

    const std::set<std::string> solo = soloMutes(effect, {first});
    require(solo.count(first) == 0 && solo.size() < all.size(), "Solo keeps the soloed emitter");
}

MM_TEST(workerIsReadyOnlyWithASystemAndPicturesHaveTheirOwnQuality) {
    PreviewScene scene = newScene("test", "Test");
    scene.marginM = .5;
    SceneInstance a;
    a.id = "a";
    a.effect = "sparks";
    scene.instances.push_back(a);
    EffectText sparks{.id = "sparks", .text = readText(aetherFixtures() / "valid" / "sparks.json")};
    const auto scenario =
        std::make_shared<RunScenario>(makeScenario(scene, {sparks}, {.profile = aether::Profile::Medium}));
    {
        PreviewWorker worker;
        require(!worker.aetherReady(), "no system before a scenario");
        const std::uint64_t g = worker.submit({.scenario = scenario, .targetStep = 2, .render = false});
        require(worker.waitFor(g, std::chrono::seconds(20)) != nullptr, "the run answered");
        for (int i = 0; i < 200 && !worker.aetherReady(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(worker.aetherReady(), "Aether's library and system exist now");
    }

    PreviewRun run;
    run.setScenario(scenario);
    run.seek(3);
    const std::uint64_t key = run.historyKey();
    const RenderRequest low{.output = {64, 36},
                            .fog = aether::FogMode::None,
                            .picture = QualityChoice{.profile = aether::Profile::Low}};
    const auto cheap = run.render(low);
    require(cheap->plan.profile == aether::Profile::Low, "the picture is planned at Low");
    require(run.historyKey() == key && run.step() == 3, "the history and the step stay");
    require(std::any_of(cheap->notes.begin(), cheap->notes.end(),
                        [](const std::string& n) { return n.find("simulation runs at medium") != n.npos; }),
            "the frame says the simulation kept its quality");
    const auto full = run.render({.output = {64, 36}, .fog = aether::FogMode::None});
    require(full->plan.profile == aether::Profile::Medium, "without it, the scenario's quality");
}
