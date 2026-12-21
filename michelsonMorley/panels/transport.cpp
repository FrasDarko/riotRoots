// The transport bar (03.2): play, steps, restart, the preview's commands on an instance, loop, speed, seed,
// the step index with t = k dt, the reached step and replay progress, dropped time. Present in every
// workspace: they all share the one clock.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "toolkit/numericInput.hpp"

#include <imgui.h>

#include <algorithm>

#include <chrono>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace {
/// The instance the transport's instance commands act on: Solo's, else the scene's selected or first one.
std::string targetInstance(Workbench& bench) {
    Preview& preview = bench.preview();
    if (preview.mode() == PreviewMode::Solo) {
        return preview.soloInstance();
    }
    for (const std::string& item : bench.selection().items) {
        if (item.rfind("instances[", 0) == 0) {
            const std::size_t end = item.find(']');
            if (end != std::string::npos) {
                return item.substr(10, end - 10);
            }
        }
    }
    const PreviewScene& scene = preview.scene();
    return scene.instances.empty() ? std::string() : scene.instances.front().id;
}

const char* speedText(double speed) {
    if (speed == .1) {
        return "0.1x";
    }
    if (speed == .25) {
        return "0.25x";
    }
    if (speed == .5) {
        return "0.5x";
    }
    if (speed == 1) {
        return "1x";
    }
    if (speed == 2) {
        return "2x";
    }
    return "custom";
}
} // namespace

void drawTransport(Workbench& bench) {
    Preview& preview = bench.preview();
    PreviewClock& clock = preview.clock();
    const bool connected = preview.connected();
    const float available = ImGui::GetContentRegionAvail().x;
    const char* offline = "The preview is unavailable (Documents only)";

    if (style::buttonOr(clock.playing() ? "Pause" : "Play", connected, offline, {64, 0})) {
        clock.playing() ? clock.pause() : clock.play();
    }
    style::tip("Space. While playing the picture is drawn small and at Low so the CPU reference keeps up; "
               "paused, at the chosen size and profile");
    ImGui::SameLine();
    if (style::buttonOr("<|", connected, offline)) {
        clock.pause();
        clock.stepBack();
    }
    style::tip("Step Back (comma): the step before, reconstructed by a replay from step 0");
    ImGui::SameLine();
    if (style::buttonOr("|>", connected, offline)) {
        clock.pause();
        clock.stepForward();
    }
    style::tip("Step Forward (period): exactly one step of dt, whatever the speed");
    ImGui::SameLine();
    if (style::buttonOr("Restart", connected, offline)) {
        clock.restart();
    }
    style::tip("Back to step 0 (or the loop's In) with the same seed: the scenario starts again");
    ImGui::SameLine(0, 14);
    const std::string instance = targetInstance(bench);
    const bool hasInstance = connected && !instance.empty();
    if (style::buttonOr("Stop Emission", hasInstance, "No instance plays")) {
        preview.addEvent(PreviewAction::StopEmission, instance);
    }
    style::tip("No new births of instance '" + instance + "' from this step; what lives finishes");
    ImGui::SameLine();
    if (style::buttonOr("Remove Instance", hasInstance, "No instance plays")) {
        preview.addEvent(PreviewAction::RemoveInstance, instance);
    }
    style::tip("Removes '" + instance +
               "' and its later events at this step; smoke it put into the medium stays, "
               "as in Aether");
    ImGui::SameLine();
    if (style::buttonOr("Reset Scene", connected, offline)) {
        preview.resetScene();
    }
    style::tip("Start over and clear temporary events and parameter overrides. Documents stay unchanged.");
    if (preview.hasLiveRevisions()) {
        ImGui::SameLine();
        if (ImGui::Button("Replay to Current Time")) {
            preview.replayToCurrentTime();
        }
        style::tip("Edits made while playing apply from the step they were made (as a hot reload: particles "
                   "already born keep their values). Replay the history with the newest texts to see them on "
                   "living particles");
    }

    ImGui::SameLine(0, 14);
    const bool menu = available < (clock.looping() ? 1050 : 895);
    if (menu && ImGui::Button("More...")) {
        ImGui::OpenPopup("playback-options");
    }
    if (!menu || ImGui::BeginPopup("playback-options")) {
        bool loop = clock.looping();
        if (ImGui::Checkbox("Loop", &loop)) {
            if (loop) {
                const std::int64_t out = std::max<std::int64_t>(
                    1, PreviewClock::nearestStep(preview.scene().durationSeconds, clock.stepSeconds()));
                clock.setLoop(0, out);
            } else {
                clock.clearLoop();
            }
        }
        style::tip("Half-open [In, Out): at Out the state at In is reconstructed; an event at In fires once "
                   "per pass");
        if (clock.looping()) {
            ImGui::SameLine();
            std::int64_t in = clock.loopIn(), out = clock.loopOut();
            ImGui::SetNextItemWidth(56);
            if (toolkit::inputNumber("In##loop", in) && in >= 0 && in < out) {
                clock.setLoop(in, out);
            }
            ImGui::SameLine();
            ImGui::SetNextItemWidth(56);
            if (toolkit::inputNumber("Out##loop", out) && out > in) {
                clock.setLoop(in, out);
            }
        }
        ImGui::SameLine(0, 14);
        ImGui::SetNextItemWidth(70);
        if (ImGui::BeginCombo("##speed", speedText(clock.speed()))) {
            for (const double s : PreviewClock::speeds()) {
                if (ImGui::Selectable(speedText(s), clock.speed() == s)) {
                    clock.setSpeed(s);
                }
            }
            ImGui::EndCombo();
        }
        style::tip("Speed: how fast steps are spent; one step is always dt");
        ImGui::SameLine();
        style::buttonOr(
            "Freeze Particles", false,
            "Freeze Particles is a pause here (paused frames: no births, no medium step). Running the "
            "medium while particles stand still needs a flag Aether does not have "
            "(e.g. FrameContext::freezeParticles)");
        if (menu) {
            ImGui::EndPopup();
        }
    }

    // Second row: where the clock is and what the picture shows.
    const std::int64_t k = clock.step();
    const double t = clock.seconds();
    ImGui::AlignTextToFramePadding();
    ImGui::PushStyleColor(ImGuiCol_Text, style::teal);
    ImGui::Text("Step %lld", static_cast<long long>(k));
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (available < 810) {
        ImGui::Text("%.3f s", t);
    } else {
        ImGui::Text("t = %.3f s  (dt = 1/%.0f s)", t, 1 / clock.stepSeconds());
    }
    style::tip("t = k dt; the time shown is rounded, comparisons use the step index");
    ImGui::SameLine(0, 14);
    const std::int64_t duration = std::max<std::int64_t>(
        1, PreviewClock::nearestStep(preview.scene().durationSeconds, clock.stepSeconds()));
    int scrub = int(k);
    // The rest of the row (time, seed, progress) keeps about 660 px; the slider takes what is left.
    ImGui::SetNextItemWidth(std::clamp(ImGui::GetContentRegionAvail().x - 660.f, 80.f, 420.f));
    if (ImGui::SliderInt("##scrub", &scrub, 0, int(std::max<std::int64_t>(duration, k)), "step %d")) {
        clock.pause();
        clock.seekStep(scrub);
    }
    style::tip("Go to a step (a step before the shown one replays from 0)");
    ImGui::SameLine();
    double typed = std::round(t * 1000) / 1000; // as the label shows it; Enter on it changes nothing
    ImGui::SetNextItemWidth(70);
    if (toolkit::inputNumber("s##time", typed) && typed >= 0) {
        clock.pause();
        clock.seekSeconds(typed);
    }
    style::tip("Type a time: the nearest step (a time half-way between goes to the later step)");
    ImGui::SameLine(0, 14);
    SeedControl& seed = preview.seed();
    std::uint32_t value = seed.seed;
    ImGui::SetNextItemWidth(80);
    ImGui::BeginDisabled(seed.locked);
    if (toolkit::inputNumber("Seed", value)) {
        preview.setSeed(value);
    }
    ImGui::EndDisabled();
    style::tip(seed.locked ? "Locked: every reconstruction uses this seed (unlock to change it)"
                           : "The scenario seed (Enter); the history replays with it");
    ImGui::SameLine();
    ImGui::Checkbox("Lock", &seed.locked);
    ImGui::SameLine();
    if (style::buttonOr("Randomize", !seed.locked, "The seed is locked")) {
        SeedControl next = seed;
        next.randomize(std::uint64_t(std::chrono::steady_clock::now().time_since_epoch().count()));
        preview.setSeed(next.seed);
        bench.note("New seed " + std::to_string(next.seed) + ": the history replays with it");
    }
    if (available < 710) {
        return;
    }
    ImGui::SameLine(0, 14);
    const WorkerProgress p = preview.progress();
    if (p.busy && p.total > 0) {
        style::badge("~",
                     std::string(p.replaying ? "replaying " : "stepping ") + std::to_string(p.done) + " / " +
                         std::to_string(p.total),
                     style::warning);
        ImGui::SameLine();
    }
    if (const auto& r = preview.result()) {
        const bool behind = r->step != k || !preview.current();
        style::faintText("shown: step " + std::to_string(r->step) + (behind ? " (catching up)" : ""));
    }
    if (clock.slowerThanRealTime()) {
        ImGui::SameLine();
        char text[96];
        std::snprintf(text, sizeof text, "preview slower than real time (%.1f s dropped)",
                      clock.droppedSeconds());
        style::badge("!", text, style::warning);
    }
}
} // namespace michelsonMorley
