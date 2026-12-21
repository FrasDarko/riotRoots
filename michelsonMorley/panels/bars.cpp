// The toolbar (the workspace's viewport tools, the grid, then its commands) and the status bar (only real
// readings: validation, particles, CPU times of the reference, GPU N/A, memory as planned beside what is
// measured, UI FPS, warnings).
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "studio/labRunner.hpp"

#include <imgui.h>

#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
std::string megabytes(std::uint64_t bytes) {
    char text[32];
    std::snprintf(text, sizeof text, "%.1f MiB", double(bytes) / (1024.0 * 1024.0));
    return text;
}

/// The process's resident memory, read at most once a second (a real reading; empty where unknown).
std::optional<std::uint64_t> residentNow() {
    static std::optional<std::uint64_t> last;
    static double readAt = -1;
    const double now = ImGui::GetTime();
    if (readAt < 0 || now - readAt >= 1) {
        readAt = now;
        last = processResidentBytes();
    }
    return last;
}

void separatorGap() {
    ImGui::SameLine(0, 10);
    ImGui::TextDisabled("|");
    ImGui::SameLine(0, 10);
}
} // namespace

void drawToolbar(Workbench& bench) {
    Workspace& space = bench.workspace();
    for (std::size_t i = 0; i < space.tools.size(); ++i) {
        const bool active = space.activeTool == i;
        ImGui::PushStyleColor(ImGuiCol_Button, active ? style::toVec(IM_COL32(30, 90, 86, 255))
                                                      : ImGui::GetStyleColorVec4(ImGuiCol_Button));
        if (ImGui::Button(space.tools[i]->name())) {
            if (space.tool() && space.activeTool != i) {
                space.tool()->cancel(bench);
            }
            space.activeTool = i;
        }
        ImGui::PopStyleColor();
        style::tip(space.tools[i]->hint());
        ImGui::SameLine();
    }
    ImGui::Checkbox("Grid", &bench.layout().grid);
    style::tip("A 1 m grid over the picture (an overlay: never in clean captures)");
    separatorGap();
    space.toolbar(bench);
}

void drawStatusBar(Workbench& bench) {
    const Preview& preview = bench.preview();
    ImGui::AlignTextToFramePadding();

    // Validation of the document Save applies to.
    if (const Document* d = bench.store().find(bench.saveTarget())) {
        const DocumentFlags f = d->flags();
        std::size_t errors = 0, warnings = 0;
        for (const Problem& p : d->problems()) {
            (p.blocking ? errors : warnings) += 1;
        }
        if (f.loading) {
            style::badge("~", d->title() + ": loading", style::faint);
        } else if (f.validating) {
            style::badge("~", d->title() + ": validating", style::faint);
        } else if (errors > 0) {
            style::badge("x",
                         d->title() + ": " + std::to_string(errors) + (errors == 1 ? " error" : " errors"),
                         style::error);
        } else if (d->validation()) {
            style::badge("*",
                         d->title() + ": valid" +
                             (warnings ? " (" + std::to_string(warnings) + " warnings)" : ""),
                         style::good);
        }
        if (f.previewOutdated) {
            ImGui::SameLine(0, 10);
            style::badge("~", "preview outdated", style::warning);
            style::tip(
                "The preview plays an earlier valid revision (the working text is newer, invalid or being "
                "checked, or pictures await a refresh)");
        }
        separatorGap();
    }

    if (const auto& r = preview.result(); r && r->frame) {
        const PreviewFrame& f = *r->frame;
        ImGui::Text("particles %d", f.renderFrame.particles);
        style::tip("Live particles in the frame shown (Aether's telemetry)");
        separatorGap();
        if (f.cpu.steps > 0) {
            ImGui::Text("CPU step %.1f ms (%d)", f.cpu.stepsMs / f.cpu.steps, f.cpu.steps);
        } else {
            ImGui::TextUnformatted("CPU step -");
        }
        ImGui::SameLine(0, 8);
        ImGui::Text("%s %.0f ms", f.renderer == Renderer::Gpu ? "CPU inputs" : "render",
                    f.cpu.renderMs + f.cpu.masksMs + f.cpu.frameMs + f.cpu.viewMs);
        style::tip(
            f.renderer == Renderer::Gpu
                ? "Measured on this machine with steady_clock: Aether's CPU simulation per step, and the "
                  "masks and the paused frame that feed the GPU's picture"
                : "Measured on this machine with steady_clock: Aether's CPU simulation per step and the "
                  "CPU reference renderer for this picture. Not GPU times.");
        separatorGap();
        if (f.gpu) {
            const char* lighting = !f.reference.transferRan ? "ambient/off"
                                   : f.gpu->localLights     ? "direct"
                                                            : "R-HRC";
            if (f.gpuPicture) {
                ImGui::Text("GPU playback  %s%s", lighting, f.gpu->lightingReused ? " cached" : "");
                style::tip("Playback overlaps GPU rendering with CPU simulation. Pause to time the selected "
                           "profile.");
            } else {
                ImGui::Text("GPU %.2f ms (fence)  %s%s", f.gpu->frameMs, lighting,
                            f.gpu->lightingReused ? " cached" : "");
                style::tip(std::string("The whole Aether frame on ") + f.gpu->device + ". " +
                           GpuTimes::method);
            }
        } else {
            ImGui::TextUnformatted("GPU N/A");
            style::tip("Drawn by the CPU reference: no GPU time (View > Draw on the GPU; never shown as 0)");
        }
        separatorGap();
        const auto levels = f.gpu && f.gpu->localLights ? 0 : f.plan.transferBytes;
        ImGui::Text("memory planned %s (estimate)", megabytes(f.plan.imageBytes + levels).c_str());
        style::tip("Aether's plan for this picture: its images (" + megabytes(f.plan.imageBytes) +
                   ") and the transfer's levels (" + megabytes(levels) + "). An estimate, not a measurement");
        ImGui::SameLine(0, 8);
        if (f.gpu) {
            ImGui::Text("GPU holds %s", megabytes(f.gpu->residentBytes).c_str());
            style::tip("The textures and buffers the GPU path made for this plan (after shared memory), "
                       "counted as created; not the driver's own allocation");
        } else {
            ImGui::TextUnformatted("measured: Aether N/A");
            style::tip(
                "Drawn by the CPU reference: what the GPU path would hold is not measured, and Aether's "
                "telemetry only repeats its plan");
        }
        if (const std::optional<std::uint64_t> resident = residentNow()) {
            ImGui::SameLine(0, 8);
            ImGui::Text("process %s", megabytes(*resident).c_str());
            style::tip(
                "Measured: the resident memory of the whole MichelsonMorley process (the CPU reference's "
                "images, the documents, the window), read once a second");
        }
        separatorGap();
    } else {
        ImGui::TextUnformatted("no preview frame yet");
        separatorGap();
    }
    ImGui::Text("UI %.0f fps", ImGui::GetIO().Framerate);
    style::tip("Frames of the window per second (Dear ImGui's average); the preview's pictures come slower");

    // The newest message, and the log on hover.
    const auto& log = bench.messages();
    std::size_t warnings = 0;
    for (const Message& m : log) {
        warnings += m.level != Message::Level::Info ? 1 : 0;
    }
    if (!log.empty()) {
        separatorGap();
        const Message& last = log.back();
        const ImU32 colour = last.level == Message::Level::Error     ? style::error
                             : last.level == Message::Level::Warning ? style::warning
                                                                     : style::faint;
        const char* glyph = last.level == Message::Level::Error     ? "x"
                            : last.level == Message::Level::Warning ? "!"
                                                                    : "-";
        style::badge(glyph, last.text, colour);
        if (ImGui::IsItemHovered()) {
            ImGui::BeginTooltip();
            ImGui::Text("%zu messages, %zu warnings or errors", log.size(), warnings);
            ImGui::Separator();
            const std::size_t from = log.size() > 25 ? log.size() - 25 : 0;
            for (std::size_t i = from; i < log.size(); ++i) {
                ImGui::Text("%6.1f s  %s", log[i].atSeconds, log[i].text.c_str());
            }
            ImGui::EndTooltip();
        }
    }
}
} // namespace michelsonMorley
