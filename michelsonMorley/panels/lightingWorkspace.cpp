// The Lighting workspace (06): on the left the channels (what is looked at), the contribution switches (what
// is drawn, each with its scope and owner, the unavailable ones disabled with their reasons) and the display
// settings the preview owns; on the right the pixel probe, the first repeatable experiment of 06.3 as a
// guided panel, and the A/B comparison (11); at the bottom the order in which to check the diagnostic
// channels and the A/B shortcuts. The viewport tools are the Probe (hover reads the kept grids, a click
// probes with the run) and View (pan). The rules are in studio/lighting.hpp and studio/compareSession.hpp
// with their tests.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "studio/lighting.hpp"
#include "studio/sceneEdit.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
constexpr const char* workspaceName = "Lighting";
constexpr const char* tabNames[] = {"Probe", "Experiment", "Compare"};

std::string number(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

/// A badge that wraps in a narrow column ("glyph text" in a colour).
void badgeLine(const char* glyph, const std::string& text, ImU32 colour) {
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::TextWrapped("%s %s", glyph, text.c_str());
    ImGui::PopStyleColor();
}

/// What the workspace's panels and its tool share: how they look and what a gesture holds.
struct LightingState {
    std::optional<WorldPoint> hover{};
    int hoverFrame = -10;
    int tab = 0;
    bool tabChosen = false;
    bool transferWanted = true; ///< R-HRC's switch while the fog is off.
    // The first experiment.
    int step = 0;
    int pendingStep = 0;           ///< Waits for its scene document to load.
    bool compareWhenReady = false; ///< Step 5: the A/B runs once the step's picture is there.
    DocumentId experimentDoc = 0;
    ExperimentLocks locks{};
    bool locked = false;
};

class ProbeTool final : public ViewportTool {
public:
    explicit ProbeTool(LightingState& shared) : state(shared) {}
    const char* name() const override {
        return "Probe";
    }
    const char* hint() const override {
        return "Hover: the kept grids under the pointer (no new render). Click: the run probes that point "
               "(medium, velocity and masks too; one paused render). Esc clears it. Paused frames only";
    }
    bool pointer(Workbench& bench, const ViewportFrame&, const ViewportPointer& p) override {
        if (p.hovered && p.world) {
            state.hover = p.world;
            state.hoverFrame = ImGui::GetFrameCount();
        }
        if (p.pressed && p.world) {
            if (bench.preview().clock().playing()) {
                bench.note("Probe: pause first (a reading belongs to one paused frame)",
                           Message::Level::Warning);
            } else {
                bench.preview().view.probe = *p.world;
                state.tab = 0;
                state.tabChosen = true;
            }
            return true;
        }
        return p.down;
    }
    void overlay(Workbench& bench, const ViewportFrame& frame) override {
        if (!frame.picture) {
            return;
        }
        if (const auto at = bench.preview().view.probe) {
            const ImVec2 c = frame.toPanel(*at);
            frame.draw->AddLine({c.x - 9, c.y}, {c.x + 9, c.y}, style::teal, 2);
            frame.draw->AddLine({c.x, c.y - 9}, {c.x, c.y + 9}, style::teal, 2);
            frame.draw->AddCircle(c, 5, style::teal, 0, 1.5f);
            frame.draw->AddText({c.x + 8, c.y + 4}, style::teal, "probe");
        }
        if (state.hover && ImGui::GetFrameCount() - state.hoverFrame <= 1) {
            frame.draw->AddCircle(frame.toPanel(*state.hover), 3, style::faint);
        }
    }
    bool cancel(Workbench& bench) override {
        if (bench.preview().view.probe) {
            bench.preview().view.probe.reset();
            return true;
        }
        return false;
    }

private:
    LightingState& state;
};

class LightingWorkspace final : public Workspace {
public:
    LightingWorkspace() {
        tools.push_back(std::make_unique<ProbeTool>(state));
        tools.push_back(makePanTool());
    }
    const char* name() const override {
        return workspaceName;
    }
    DocumentKind saves() const override {
        return DocumentKind::Scene;
    }
    const char* inspectorLabel(const Workbench& bench) const override {
        (void)bench;
        return tabNames[state.tab];
    }
    void left(Workbench& bench) override;
    void right(Workbench& bench) override;
    void bottom(Workbench& bench) override;
    void viewportBar(Workbench& bench) override;

    bool setUp(Workbench& bench, int step);
    void chooseTab(int tab) {
        state.tab = std::clamp(tab, 0, 2);
        state.tabChosen = true;
    }

private:
    void channels(Workbench& bench);
    void contributions(Workbench& bench);
    void displaySettings(Workbench& bench);
    void probe(Workbench& bench);
    void experiment(Workbench& bench);
    void wallCheck(Workbench& bench);
    void slitStep(Workbench& bench, Document* doc);
    Document* experimentDocument(Workbench& bench);
    void apply(Workbench& bench, Document& doc, int step);
    void pending(Workbench& bench);

    LightingState state;
};

// ---- Left: channels, contributions, display
// ------------------------------------------------------------------

void LightingWorkspace::left(Workbench& bench) {
    pending(bench);
    if (ImGui::CollapsingHeader("Channels", ImGuiTreeNodeFlags_DefaultOpen)) {
        channels(bench);
    }
    if (ImGui::CollapsingHeader("Contributions", ImGuiTreeNodeFlags_DefaultOpen)) {
        contributions(bench);
    }
    if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
        displaySettings(bench);
    }
}

void LightingWorkspace::channels(Workbench& bench) {
    Preview& preview = bench.preview();
    style::note("A channel only chooses what is looked at: nothing simulated or drawn changes.");
    const LightingChannel shown =
        shownChannel(preview.view.channel, preview.view.linearHdr, preview.view.clean);
    const char* group = "";
    for (const ChannelInfo& c : lightingChannels()) {
        if (std::string_view(group) != c.group) {
            group = c.group;
            style::faintText(group);
        } else {
            // The group's channels flow on one line while they fit.
            ImGui::SameLine();
            const float wide = ImGui::CalcTextSize(c.title).x + ImGui::GetFrameHeight() +
                               ImGui::GetStyle().ItemInnerSpacing.x;
            if (ImGui::GetContentRegionAvail().x < wide) {
                ImGui::NewLine();
            }
        }
        if (ImGui::RadioButton(c.title, shown == c.channel)) {
            setChannel(bench, c.channel);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s\nScale: %s\nGrid: %s", c.shows, c.scale, c.grid);
        }
    }
    const ChannelInfo& info = channelInfo(shown);
    style::note(std::string("Scale: ") + info.scale);
    if (shown != LightingChannel::Final && shown != LightingChannel::Clean) {
        ImGui::Checkbox("Automatic scale", &preview.view.scale.automatic);
        style::tip("Automatic: the brightest value to white (HDR channels); 0..1 channels stay at 1");
        if (!preview.view.scale.automatic) {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::SliderFloat("##scale", &preview.view.scale.scale, .01f, 100, "x %.3g",
                               ImGuiSliderFlags_Logarithmic);
        }
    }
    if (!preview.picture().label.empty()) {
        style::note("Shown: " + preview.picture().label);
    }
}

void LightingWorkspace::contributions(Workbench& bench) {
    Preview& preview = bench.preview();
    PreviewView& view = preview.view;
    style::note(
        "Switches change what is drawn (or, for Obstacles, what is simulated); each says its scope and "
        "who owns it.");
    auto row = [&](const char* id, bool* value, bool enabled = true, const char* why = "") {
        const ContributionSwitch& s = contributionSwitch(id);
        const bool changed = style::checkboxOr(s.title, value, enabled, why);
        style::tip(std::string("Scope: ") + s.scope + "\nOwner: " + s.owner);
        ImGui::SameLine();
        style::faintText(s.replays ? "history" : std::string_view(id) == "bloom" ? "screen" : "picture");
        return changed;
    };
    bool fog = fogShown(view.fog);
    bool transfer = fog ? transferShown(view.fog) : state.transferWanted;
    if (row("fog", &fog)) {
        view.fog = fogModeFor(fog, transfer);
    }
    if (row("rhrc", &transfer, fog, "the fog is off: there is nothing to light")) {
        state.transferWanted = transfer;
        view.fog = fogModeFor(fog, transfer);
    }
    if (!preview.scene().fog.visible) {
        badgeLine("~", "the scene hides its fog (the scene document's Fog > visible)", style::warning);
    }
    row("emission", &view.effectLights);
    row("sceneLights", &view.sceneLights);
    row("bloom", &preview.display.bloom);
    row("particles", &view.directParticles);
    row("prerendered", &view.prerendered, view.directParticles,
        "dynamic particles are off: no sprite is drawn");
    row("occlusion", &view.rhrcOcclusion);
    bool obstacles = preview.obstacles();
    if (row("obstacles", &obstacles)) {
        preview.setObstacles(obstacles);
    }
    style::faintText("Unavailable");
    for (const ContributionSwitch& s : contributionSwitches()) {
        if (s.available) {
            continue;
        }
        bool off = false;
        style::checkboxOr(s.title, &off, false, s.reason);
        if (std::string_view(s.id) == "upscaling") {
            ImGui::SameLine();
            if (ImGui::SmallButton("1:1 source")) {
                setChannel(bench, LightingChannel::Light);
            }
            style::tip("Show the raw transfer grid cell for cell (the Light channel, nearest sampling)");
        }
    }
}

void LightingWorkspace::displaySettings(Workbench& bench) {
    DisplaySettings& d = bench.preview().display;
    style::note("The preview owns the screen conversion because no game renderer is connected (Aether only): "
                "bloom, exposure and tone mapping are each applied once, in that order, then sRGB.");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##exposure", &d.exposureEv, -6, 6, "exposure %.2f EV");
    style::tip("Times 2^EV before tone mapping; never re-renders Aether");
    ImGui::Checkbox("Bloom", &d.bloom);
    style::tip("The halo from the output's bloom share; the one place bloom happens");
    ImGui::BeginDisabled(!d.bloom);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::SliderFloat("##bloomStrength", &d.bloomStrength, 0, 3, "strength %.2f");
    float radius = float(d.bloomRadiusM);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::SliderFloat("##bloomRadius", &radius, .01f, 2, "radius %.2f m",
                           ImGuiSliderFlags_Logarithmic)) {
        d.bloomRadiusM = radius;
    }
    style::tip("Standard deviation of the halo in plane metres, so it does not change with the resolution");
    ImGui::EndDisabled();
    int tone = d.toneMap == ToneMap::Reinhard ? 0 : 1;
    const char* tones[] = {"Reinhard x / (1 + x)", "Clip at white"};
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::Combo("##tone", &tone, tones, 2)) {
        d.toneMap = tone == 0 ? ToneMap::Reinhard : ToneMap::Clip;
    }
    ImGui::Checkbox("Stand-in scene", &d.standInScene);
    style::tip("The background and the obstacles' flat silhouettes behind Aether (off: black)");
    if (ImGui::Button("Reset display")) {
        d = DisplaySettings{};
    }
}

// ---- Right: probe, experiment, compare
// -----------------------------------------------------------------------

void LightingWorkspace::right(Workbench& bench) {
    if (ImGui::BeginTabBar("lightingTabs")) {
        for (int i = 0; i < 3; ++i) {
            const ImGuiTabItemFlags flags =
                state.tabChosen && state.tab == i ? ImGuiTabItemFlags_SetSelected : 0;
            if (ImGui::BeginTabItem(tabNames[i], nullptr, flags)) {
                if (!state.tabChosen) {
                    state.tab = i;
                }
                ImGui::BeginChild("tab", {0, 0}, ImGuiChildFlags_None);
                if (i == 0) {
                    probe(bench);
                } else if (i == 1) {
                    experiment(bench);
                } else {
                    drawComparePanel(bench);
                }
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        state.tabChosen = false;
        ImGui::EndTabBar();
    }
}

void probeTable(const char* id, const std::vector<ProbeLine>& lines) {
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
        return;
    }
    ImGui::TableSetupColumn("What", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 9);
    ImGui::TableSetupColumn("Raw value");
    for (const ProbeLine& l : lines) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", l.name.c_str());
        ImGui::TableNextColumn();
        if (l.available) {
            ImGui::TextWrapped("%s", l.value.c_str());
        } else {
            ImGui::TextDisabled("not available");
            style::tip(l.reason);
        }
        if (!l.where.empty()) {
            ImGui::PushTextWrapPos(0);
            style::faintText(l.where);
            ImGui::PopTextWrapPos();
        }
    }
    ImGui::EndTable();
}

void LightingWorkspace::probe(Workbench& bench) {
    Preview& preview = bench.preview();
    style::heading("Pixel probe");
    style::note("With the Probe tool: hovering reads the grids the shown frame kept (no new render); a click "
                "has the run read that point too (the medium's density and velocity, the obstacle masks), in "
                "one paused render. Values are raw; channel scales are only for the screen.");
    if (activeTool != 0 && ImGui::Button("Use the Probe tool")) {
        activeTool = 0;
    }
    const auto& r = preview.result();
    const PreviewFrame* frame = r && r->frame ? r->frame.get() : nullptr;
    const std::string why =
        probeUnavailable(preview.clock().playing(), frame, preview.clock().step(), preview.current());
    if (!why.empty()) {
        badgeLine("~", "Probe unavailable: " + why, style::warning);
        return;
    }
    style::faintText("Result #" + std::to_string(r->generation) + " of step " + std::to_string(frame->step) +
                     (frame->inspected ? " (Inspect Lighting)" : ""));
    if (preview.view.probe) {
        style::heading("Probe (clicked)");
        if (frame->probe && frame->probe->world.x == preview.view.probe->x &&
            frame->probe->world.y == preview.view.probe->y) {
            probeTable("probeRun", probeLines(*frame->probe, true));
        } else {
            badgeLine("~", "the run is reading this point", style::warning);
        }
        if (ImGui::Button("Clear probe")) {
            preview.view.probe.reset();
        }
    } else {
        style::faintText("Click the picture to probe a point with the run");
    }
    if (state.hover && ImGui::GetFrameCount() - state.hoverFrame <= 2) {
        style::heading("Under the pointer");
        probeTable("probeHover", probeLines(probeFrame(*frame, *state.hover), false));
    }
}

Document* LightingWorkspace::experimentDocument(Workbench& bench) {
    if (Document* d = bench.store().find(state.experimentDoc)) {
        return d;
    }
    for (const DocumentId id : bench.store().documents()) {
        Document* d = bench.store().find(id);
        if (d && d->kind() == DocumentKind::Scene && d->stableId() == experimentSceneId && !d->recovered()) {
            state.experimentDoc = id;
            return d;
        }
    }
    CatalogQuery query;
    query.kind = DocumentKind::Scene;
    for (const CatalogEntry* e : bench.catalog().search(query)) {
        if (e->id == experimentSceneId) {
            state.experimentDoc = bench.open(e->relativePath);
            return bench.store().find(state.experimentDoc);
        }
    }
    state.experimentDoc = bench.store().create(DocumentKind::Scene, writeScene(experimentScene(1)),
                                               std::string(experimentSceneId));
    bench.note("A new scene document, first-experiment, for the experiment of 06.3: Save Scene keeps it in "
               "michelsonMorley/scenes");
    return bench.store().find(state.experimentDoc);
}

bool LightingWorkspace::setUp(Workbench& bench, int step) {
    if (step < 1 || step > int(firstExperimentSteps().size())) {
        return false;
    }
    Document* doc = experimentDocument(bench);
    if (!doc) {
        bench.note("First experiment: its scene document could not be made", Message::Level::Error);
        return false;
    }
    if (doc->flags().loading) {
        state.pendingStep = step;
        return true;
    }
    apply(bench, *doc, step);
    return true;
}

void LightingWorkspace::pending(Workbench& bench) {
    if (state.pendingStep != 0) {
        if (Document* doc = bench.store().find(state.experimentDoc); doc && !doc->flags().loading) {
            apply(bench, *doc, state.pendingStep);
        }
    }
    Preview& preview = bench.preview();
    // Step 5 compares the step's own picture: once the preview shows the experiment's scene at its step.
    if (state.compareWhenReady && preview.settled() && preview.scene().id == experimentSceneId &&
        preview.clock().step() == state.locks.step && !bench.compare().running()) {
        state.compareWhenReady = false;
        if (std::string why = bench.compare().runFogModes(bench); !why.empty()) {
            bench.note("First experiment, step 5: " + why, Message::Level::Warning);
        }
    }
}

void LightingWorkspace::apply(Workbench& bench, Document& doc, int step) {
    const ExperimentStep& s = firstExperimentSteps()[std::size_t(step - 1)];
    state.pendingStep = 0;
    if (doc.readOnly()) {
        bench.note("First experiment: " + doc.readOnlyReasons().front().text, Message::Level::Warning);
        return;
    }
    if (std::string text = writeScene(experimentScene(step)); text != doc.text()) {
        if (doc.live()) {
            doc.commitLive();
        }
        const EditOutcome e =
            doc.edit("First experiment, step " + std::to_string(step) + ": " + s.title, "", text);
        if (!e.ok) {
            bench.note("First experiment: " + e.error, Message::Level::Warning);
            return;
        }
    }
    bench.activate(doc.id());
    if (bench.sceneDocument() != doc.id()) {
        bench.setSceneDocument(doc.id());
    }
    Preview& preview = bench.preview();
    preview.playScene();
    if (!state.locked) {
        state.locks = {.camera = experimentScene(1).camera,
                       .exposureEv = 0,
                       .bloom = false,
                       .step = experimentStepIndex,
                       .seed = preview.seed().seed};
        state.locked = true;
    }
    preview.display.exposureEv = state.locks.exposureEv;
    preview.display.bloom = state.locks.bloom;
    preview.seed().locked = true;
    preview.setSeed(state.locks.seed);
    preview.clock().pause();
    preview.clock().seekStep(state.locks.step);
    preview.view.sceneLights = preview.view.effectLights = preview.view.directParticles = true;
    preview.view.prerendered = preview.view.rhrcOcclusion = true;
    preview.setObstacles(true);
    preview.view.fog = s.fog;
    setChannel(bench, s.channels.front());
    state.step = step;
    state.compareWhenReady = s.compares;
    if (s.compares) {
        bench.compare().mode = CompareBench::Mode::Split;
        bench.compare().open = true;
    }
}

void LightingWorkspace::wallCheck(Workbench& bench) {
    Preview& preview = bench.preview();
    style::heading("Full-wall check");
    const auto& r = preview.result();
    if (!r || !r->frame || !preview.current() || r->frame->step != preview.clock().step()) {
        badgeLine("~", "not measured: the picture of this step is being made", style::warning);
        return;
    }
    const PreviewScene& scene = preview.inspecting() ? *preview.inspected() : preview.scene();
    const OcclusionCheck c =
        checkFullWall(*r->frame, scene, experimentLight, experimentWall, preview.submittedRequest().view);
    if (!c.measured) {
        badgeLine("~", "not measured: " + c.unavailable, style::warning);
        style::note("Nothing is claimed without the data.");
        return;
    }
    ImGui::Text("In front (mean of %d cells): %s", c.frontCells, number(c.front).c_str());
    ImGui::Text("Behind (largest of %d cells): %s", c.behindCells, number(c.behind).c_str());
    ImGui::Text("Behind / front: %s, tolerance %s", number(c.behind / c.front).c_str(),
                number(c.tolerance).c_str());
    style::tip("The tolerance is " + c.format);
    if (!c.isolated) {
        badgeLine("~", "not isolated: no verdict", style::warning);
        for (const std::string& n : c.notIsolated) {
            style::note(n);
        }
    } else if (c.passed) {
        badgeLine("*", "within the tolerance: no direct light of the source behind the full wall",
                  style::good);
    } else {
        badgeLine("x", "light behind the wall above the tolerance", style::error);
    }
    style::note(
        "Ambient light is not part of the raw field (Aether adds it in the film) and bloom is the screen's; "
        "both are outside this check.");
}

void LightingWorkspace::slitStep(Workbench& bench, Document* doc) {
    Preview& preview = bench.preview();
    const auto& r = preview.result();
    const PreviewScene& scene = preview.inspecting() ? *preview.inspected() : preview.scene();
    const double cell = r && r->frame && r->frame->plan.transferOn ? r->frame->plan.transferCellM : 0;
    if (cell > 0) {
        const double cells = openingCells(scene, cell);
        ImGui::Text("Openings: %s cells of the %s m transfer grid", number(cells).c_str(),
                    number(cell).c_str());
        if (cells >= 4) {
            badgeLine("*", "each opening is resolved", style::good);
        } else {
            badgeLine("!", "under 4 cells: the openings are not resolved", style::warning);
        }
    } else {
        badgeLine("~", "the transfer grid is not known yet (no R-HRC picture)", style::warning);
    }
    const int index = obstacleIndex(scene, experimentSlits);
    const bool can = doc && !doc->readOnly() && index >= 0 && !preview.clock().playing();
    for (const double dx : {.5, -.5}) {
        ImGui::PushID(dx > 0 ? 1 : 2);
        if (style::buttonOr(dx > 0 ? "Move the wall 0.5 m right" : "Move it 0.5 m left", can,
                            "pause on the experiment's scene first")) {
            SceneReadResult read = readScene(doc->text());
            const SceneItem item{SceneItemKind::Obstacle, std::string(experimentSlits)};
            if (read.ok() &&
                moveItems(read.scene, std::span(&item, 1), {dx, 0}, preview.clock().seconds()).changed > 0) {
                doc->edit("Move the slit wall " + number(dx) + " m", "obstacles[slits]",
                          writeScene(read.scene));
            }
        }
        ImGui::PopID();
        if (dx > 0) {
            ImGui::SameLine();
        }
    }
    if (r && r->frame && r->frame->inspected) {
        const auto& born = r->frame->renderFrame.born;
        const int births = std::accumulate(born.begin(), born.end(), 0);
        badgeLine(births == 0 ? "*" : "x",
                  "Inspect Lighting: the new optical result over the kept state, " + std::to_string(births) +
                      " births in this render",
                  births == 0 ? style::good : style::error);
    }
}

void LightingWorkspace::experiment(Workbench& bench) {
    Preview& preview = bench.preview();
    style::heading("First repeatable experiment (06.3)");
    style::note(
        "Each step sets up the experiment's own scene document with scene commands (one history entry) "
        "and locks the camera, exposure, time and seed.");
    Document* doc = bench.store().find(state.experimentDoc);
    if (doc) {
        style::note("Scene: " + documentLabel(*doc) +
                    (doc->base().exists ? "" : " (not saved yet: Save Scene in the top bar keeps it)"));
    }
    if (state.locked) {
        const std::vector<std::string> broken =
            brokenLocks(state.locks, preview.scene().camera, preview.display, preview.clock().step(),
                        preview.seed().seed);
        if (broken.empty()) {
            badgeLine("*",
                      "locked: camera, exposure " + number(state.locks.exposureEv) + " EV, bloom off, step " +
                          std::to_string(state.locks.step) + ", seed " + std::to_string(state.locks.seed),
                      style::good);
        } else {
            for (const std::string& b : broken) {
                badgeLine("!", b, style::warning);
            }
            if (ImGui::Button("Restore the locks") && state.step > 0) {
                setUp(bench, state.step);
            }
        }
    }
    for (const ExperimentStep& s : firstExperimentSteps()) {
        ImGui::PushID(s.number);
        const bool current = state.step == s.number;
        if (current) {
            ImGui::PushStyleColor(ImGuiCol_Button, style::toVec(style::tealDim));
        }
        const std::string label = "Step " + std::to_string(s.number);
        if (ImGui::Button(label.c_str())) {
            setUp(bench, s.number);
        }
        if (current) {
            ImGui::PopStyleColor();
        }
        style::tip(s.doThis);
        ImGui::SameLine();
        ImGui::TextWrapped("%s", s.title.c_str());
        if (current) {
            ImGui::Indent();
            style::note(s.doThis);
            ImGui::TextWrapped("Expect: %s", s.expect.c_str());
            const LightingChannel shown =
                shownChannel(preview.view.channel, preview.view.linearHdr, preview.view.clean);
            for (std::size_t i = 0; i < s.channels.size(); ++i) {
                if (i > 0) {
                    ImGui::SameLine();
                    if (ImGui::GetContentRegionAvail().x < ImGui::GetFontSize() * 6) {
                        ImGui::NewLine();
                    }
                }
                const ChannelInfo& c = channelInfo(s.channels[i]);
                if (shown == c.channel) {
                    ImGui::PushStyleColor(ImGuiCol_Button, style::toVec(style::tealDim));
                }
                if (ImGui::SmallButton(c.title)) {
                    setChannel(bench, c.channel);
                }
                if (shown == c.channel) {
                    ImGui::PopStyleColor();
                }
                style::tip(c.shows);
            }
            if (s.measuresWall) {
                wallCheck(bench);
            }
            if (s.number == 3) {
                slitStep(bench, doc);
            }
            if (s.compares) {
                CompareBench& ab = bench.compare();
                if (style::buttonOr("Run A / B / no medium", !ab.running(), "a comparison is running")) {
                    state.compareWhenReady = true;
                }
                style::tip(
                    "The same state three times: A ambient fog (R-HRC off), B R-HRC, and no medium; then A "
                    "and B split in the viewport");
                if (!ab.status().empty()) {
                    style::faintText(ab.status());
                }
                if (ImGui::SmallButton("Open the comparison")) {
                    chooseTab(2);
                }
            }
            ImGui::Unindent();
        }
        ImGui::PopID();
    }
    style::note(
        "Completion: paused, an obstacle moves and the optical result follows with no new births; behind "
        "a full wall the raw field holds no direct light of the isolated source within the format's "
        "tolerance. Where data are missing the panel says so and claims nothing.");
}

// ---- Bottom and the viewport's bar
// --------------------------------------------------------------------------

void LightingWorkspace::bottom(Workbench& bench) {
    Preview& preview = bench.preview();
    ImGui::AlignTextToFramePadding();
    style::faintText("Check in order:");
    const LightingChannel shown =
        shownChannel(preview.view.channel, preview.view.linearHdr, preview.view.clean);
    const std::vector<LightingChannel>& order = firstExperimentSteps().back().channels;
    for (std::size_t i = 0; i < order.size(); ++i) {
        ImGui::SameLine(0, i == 0 ? 8 : 4);
        if (i > 0) {
            style::faintText(">");
            ImGui::SameLine(0, 4);
        }
        const ChannelInfo& c = channelInfo(order[i]);
        if (shown == c.channel) {
            ImGui::PushStyleColor(ImGuiCol_Button, style::toVec(style::tealDim));
        }
        if (ImGui::Button(c.title)) {
            setChannel(bench, c.channel);
        }
        if (shown == c.channel) {
            ImGui::PopStyleColor();
        }
        style::tip(c.shows);
    }
    CompareBench& ab = bench.compare();
    if (ImGui::Button("Pin A")) {
        if (std::string why = ab.pinA(bench); !why.empty()) {
            bench.note("Pin A: " + why, Message::Level::Warning);
        } else {
            ab.open = true;
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("A/B in the viewport", &ab.open);
    ImGui::SameLine();
    if (ImGui::Button("Ambient vs R-HRC")) {
        if (std::string why = ab.runFogModes(bench); !why.empty()) {
            bench.note("A/B: " + why, Message::Level::Warning);
        } else {
            ab.open = true;
            ab.mode = CompareBench::Mode::Split;
        }
    }
    style::tip("A: this state with ambient fog (R-HRC off); B: with R-HRC; and a view without medium");
    ImGui::SameLine();
    if (ImGui::Button("Compare panel")) {
        chooseTab(2);
    }
    if (!ab.status().empty()) {
        ImGui::SameLine();
        style::faintText(ab.status());
    }
}

void LightingWorkspace::viewportBar(Workbench& bench) {
    Preview& preview = bench.preview();
    ImGui::AlignTextToFramePadding();
    const auto& r = preview.result();
    const std::string why =
        probeUnavailable(preview.clock().playing(), r && r->frame ? r->frame.get() : nullptr,
                         preview.clock().step(), preview.current());
    if (!why.empty()) {
        style::badge("~", "probe: paused frames only", style::warning);
        style::tip(why);
    } else if (preview.view.probe) {
        style::badge(
            "*", "probe at (" + number(preview.view.probe->x) + ", " + number(preview.view.probe->y) + ") m",
            style::teal);
    } else {
        style::faintText("Probe: hover or click the picture");
    }
}
} // namespace

std::unique_ptr<Workspace> makeLightingWorkspace() {
    return std::make_unique<LightingWorkspace>();
}

void showLightingTab(Workspace& workspace, int tab) {
    if (auto* lighting = dynamic_cast<LightingWorkspace*>(&workspace)) {
        lighting->chooseTab(tab);
    }
}

bool setUpLightingExperiment(Workbench& bench, Workspace& workspace, int step) {
    if (auto* lighting = dynamic_cast<LightingWorkspace*>(&workspace)) {
        return lighting->setUp(bench, step);
    }
    return false;
}
} // namespace michelsonMorley
