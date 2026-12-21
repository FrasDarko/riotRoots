// The viewport: the preview's picture fitted into the centre, its own pan and zoom (not the scene camera),
// the header (channel, scene, reference camera, the real R-HRC grid), the overlays drawn after the picture,
// the "Aether only" label, and the active workspace tool (app/viewportTool.hpp).
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
std::string sizeText(aether::GridSize s) {
    return std::to_string(s.width) + " x " + std::to_string(s.height);
}

void header(Workbench& bench) {
    Preview& preview = bench.preview();
    const LightingChannel shown =
        shownChannel(preview.view.channel, preview.view.linearHdr, preview.view.clean);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10);
    if (ImGui::BeginCombo("##channel", channelInfo(shown).title)) {
        for (const ChannelInfo& c : lightingChannels()) {
            if (ImGui::Selectable(c.title, shown == c.channel)) {
                setChannel(bench, c.channel);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s\nScale: %s\nGrid: %s", c.shows, c.scale, c.grid);
            }
        }
        ImGui::EndCombo();
    }
    style::tip(
        "What the picture shows. Diagnostic channels come with a display scale for seeing, not measuring; "
        "they change nothing that is drawn or simulated");
    ImGui::SameLine();
    CompareBench& ab = bench.compare();
    if (ImGui::Button(ab.open ? "A/B *" : "A/B")) {
        if (ab.open) {
            ab.open = false;
        } else {
            if (!ab.a()) {
                if (std::string why = ab.pinA(bench); !why.empty()) {
                    bench.note("A/B: " + why, Message::Level::Warning);
                }
            }
            ab.open = true;
        }
    }
    style::tip(
        "A/B comparison: Pin A (the shown paused frame), then change something: B is the current preview. "
        "The full panel is the Lighting workspace's Compare tab");
    ImGui::SameLine();
    if (ImGui::Button(bench.layout().fullViewport ? "Panels" : "Full")) {
        bench.layout().fullViewport = !bench.layout().fullViewport;
    }
    style::tip("The viewport over the whole window (Tab)");
    ImGui::SameLine(0, 14);
    const PreviewScene& scene = preview.scene();
    std::string what;
    switch (preview.mode()) {
    case PreviewMode::Empty:
        what = "No effect previewed";
        break;
    case PreviewMode::Solo:
        what = "Preview Solo: " + preview.soloEffect() + " in " + preview.baseScene().name;
        break;
    case PreviewMode::Scene:
        what = "Scene: " + scene.name;
        break;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(what.c_str());
    style::tip("Scene from " + preview.baseSource() +
               (scene.scaleNote.empty() ? "" : "; scale: " + scene.scaleNote));
    const float room = ImGui::GetWindowWidth() - ImGui::GetItemRectMax().x + ImGui::GetWindowPos().x;
    if (room >= 205) {
        ImGui::SameLine(0, 14);
        style::faintText("camera " + std::to_string(scene.camera.viewportWidth) + "x" +
                         std::to_string(scene.camera.viewportHeight) + " x" +
                         std::to_string(scene.camera.zoom).substr(0, 4));
        style::tip(
            "The reference camera: the simulation always sees this viewport, whatever the preview's size");
    }
    if (const auto& r = preview.result(); room >= 490 && r && r->frame) {
        const aether::TargetPlan& plan = r->frame->plan;
        ImGui::SameLine(0, 14);
        if (plan.transferOn && plan.light.map.size.cells() > 0) {
            style::faintText("R-HRC " + sizeText(plan.light.map.size) + " (" +
                             aether::profileName(plan.profile) + ", " +
                             std::to_string(plan.transferCellM).substr(0, 5) + " m/cell)");
            style::tip("The transfer grid Aether actually planned for this picture");
        } else {
            style::badge("~", "R-HRC off", style::warning);
            style::tip(plan.transferOff.empty() ? "the fog mode does not run the transfer"
                                                : plan.transferOff);
        }
    }
    bench.workspace().viewportBar(bench);
    if (bench.compare().open) {
        drawCompareBar(bench);
    }
}

void drawGrid(const ViewportFrame& frame) {
    const double unitsPerMetre = frame.unitsPerMetre();
    if (unitsPerMetre < 4) {
        return;
    }
    const aether::PlaneRect area = frame.map.area;
    const ImU32 line = IM_COL32(120, 140, 150, 60), axis = IM_COL32(46, 196, 182, 110);
    for (double x = std::ceil(area.left); x <= area.right; x += 1) {
        const ImVec2 a = frame.toPanel({x, area.top}), b = frame.toPanel({x, area.bottom});
        frame.draw->AddLine(a, b, std::abs(x) < 1e-9 ? axis : line);
    }
    for (double y = std::ceil(area.top); y <= area.bottom; y += 1) {
        const ImVec2 a = frame.toPanel({area.left, y}), b = frame.toPanel({area.right, y});
        frame.draw->AddLine(a, b, std::abs(y) < 1e-9 ? axis : line);
    }
}

std::string waitingText(const Workbench& bench) {
    const Preview& preview = bench.preview();
    if (!preview.connected()) {
        return "Documents only: " + bench.documentsOnlyReason();
    }
    const WorkerProgress p = preview.progress();
    if (p.busy && p.total > 0) {
        return std::string(p.replaying ? "Replaying" : "Stepping") + " " + std::to_string(p.done) + " / " +
               std::to_string(p.total);
    }
    if (preview.mode() == PreviewMode::Empty) {
        return "Click an effect in the library to preview it";
    }
    return preview.view.renderer == Renderer::Gpu ? "Rendering the first picture (Aether's GPU passes)..."
                                                  : "Rendering the first picture (Aether's CPU reference)...";
}
} // namespace

void drawViewport(Workbench& bench) {
    Preview& preview = bench.preview();
    Layout& layout = bench.layout();
    ImGui::SetCursorPos({6, 4});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6, 4});
    header(bench);
    ImGui::PopStyleVar();
    const float top = ImGui::GetCursorScreenPos().y + 2;
    const ImVec2 windowPos = ImGui::GetWindowPos(), windowSize = ImGui::GetWindowSize();
    const ImVec2 panelMin{windowPos.x, top}, panelMax{windowPos.x + windowSize.x, windowPos.y + windowSize.y};
    const ImVec2 panelSize{panelMax.x - panelMin.x, panelMax.y - panelMin.y};
    if (panelSize.x < 10 || panelSize.y < 10) {
        return;
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(panelMin, panelMax, IM_COL32(10, 12, 13, 255));

    // The picture's texture follows the preview's picture, uploaded only when it changes.
    const DisplayImage& picture = preview.picture();
    if (preview.pictureSerial() != bench.previewTexture().source) {
        bench.previewTexture().source = preview.pictureSerial();
        const bool nearest = !preview.result() || !preview.result()->frame ||
                             preview.result()->frame->channelView != aether::View::Final;
        if (!nearest && preview.result()->frame->gpuPicture) {
            if (!bench.previewTexture().present(*preview.result()->frame->gpuPicture)) {
                preview.disableGpuDisplay();
                bench.note("Switching to CPU display conversion. " + bench.previewTexture().error());
            }
        } else {
            bench.previewTexture().upload(picture.width, picture.height, picture.rgba, nearest);
        }
    }

    // Input first (so this frame's pan and zoom place the picture), over the whole panel.
    ImGui::SetCursorScreenPos(panelMin);
    ImGui::InvisibleButton("##picture", panelSize,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImGuiIO& io = ImGui::GetIO();
    ImageFit fit = fitImage(panelMin.x, panelMin.y, panelSize.x, panelSize.y, picture.width, picture.height,
                            layout.viewZoom, layout.viewPan);
    if (hovered && io.MouseWheel != 0 && fit.width > 0) {
        // Zoom the picture about the pointer.
        const double factor = std::pow(1.15, double(io.MouseWheel));
        const double zoom = std::clamp(layout.viewZoom * factor, .25, 40.0);
        const double applied = zoom / layout.viewZoom;
        const ImVec2 centre{(panelMin.x + panelMax.x) / 2, (panelMin.y + panelMax.y) / 2};
        const double cx = fit.left + fit.width / 2, cy = fit.top + fit.height / 2;
        const double nx = io.MousePos.x - (io.MousePos.x - cx) * applied;
        const double ny = io.MousePos.y - (io.MousePos.y - cy) * applied;
        layout.viewZoom = zoom;
        layout.viewPan = {nx - centre.x, ny - centre.y};
        fit = fitImage(panelMin.x, panelMin.y, panelSize.x, panelSize.y, picture.width, picture.height,
                       layout.viewZoom, layout.viewPan);
    }
    if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0)) {
        layout.viewPan.x += io.MouseDelta.x;
        layout.viewPan.y += io.MouseDelta.y;
    }

    ViewportFrame frame;
    frame.fit = fit;
    frame.map = picture.map;
    frame.picture = preview.mode() != PreviewMode::Empty && !bench.previewTexture().empty() && fit.width > 0;
    frame.panelMin = panelMin;
    frame.panelMax = panelMax;
    frame.draw = draw;

    draw->PushClipRect(panelMin, panelMax, true);
    if (frame.picture && bench.compare().open) {
        frame.fit = drawComparePicture(bench, draw, panelMin, panelMax, fit);
    } else if (frame.picture) {
        draw->AddImage(bench.previewTexture().id(), {float(fit.left), float(fit.top)},
                       {float(fit.left + fit.width), float(fit.top + fit.height)});
    } else {
        const std::string text = waitingText(bench);
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        draw->AddText({(panelMin.x + panelMax.x - size.x) / 2, (panelMin.y + panelMax.y - size.y) / 2},
                      style::faint, text.c_str());
    }

    // Overlays: after the picture, never in clean captures nor in the Clean channel.
    const bool overlays = !preview.view.clean;
    if (frame.picture && layout.grid && overlays) {
        drawGrid(frame);
    }
    ViewportTool* tool = bench.workspace().tool();
    ViewportPointer pointer;
    pointer.panel = io.MousePos;
    pointer.world = frame.toWorld(io.MousePos);
    pointer.hovered = hovered;
    pointer.pressed = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    pointer.down = active && ImGui::IsMouseDown(ImGuiMouseButton_Left);
    pointer.released = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    pointer.doubleClicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    pointer.rightPressed = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    pointer.dragDelta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0);
    pointer.shift = io.KeyShift;
    pointer.ctrl = io.KeyCtrl;
    pointer.alt = io.KeyAlt;
    if (tool && (hovered || active)) {
        tool->pointer(bench, frame, pointer);
    }
    if (tool && overlays) {
        tool->overlay(bench, frame);
    }
    if ((hovered || ImGui::IsWindowFocused()) && !io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape) &&
        tool) {
        tool->cancel(bench);
    }

    // Labels: what this picture is.
    const ImVec2 corner{panelMin.x + 8, panelMin.y + 6};
    draw->AddRectFilled({corner.x - 4, corner.y - 2}, {corner.x + 96, corner.y + ImGui::GetFontSize() + 2},
                        IM_COL32(0, 0, 0, 150), 3);
    draw->AddText(corner, style::teal, "Aether only");
    if (ImGui::IsMouseHoveringRect({corner.x - 4, corner.y - 2},
                                   {corner.x + 96, corner.y + ImGui::GetFontSize() + 2})) {
        ImGui::SetTooltip(
            "No game renderer or 3D view is connected: the picture is Aether's output over a flat "
            "stand-in scene (background and obstacle silhouettes)");
    }
    float y = corner.y + ImGui::GetFontSize() + 6;
    const auto label = [&](const std::string& text, ImU32 colour) {
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        draw->AddRectFilled({corner.x - 4, y - 1}, {corner.x + size.x + 4, y + size.y + 1},
                            IM_COL32(0, 0, 0, 150), 3);
        draw->AddText({corner.x, y}, colour, text.c_str());
        y += ImGui::GetFontSize() + 4;
    };
    if (const auto& r = preview.result(); !overlays) {
        label("Clean: no handles, outlines, grid or labels", style::faint);
    } else if (r && r->frame) {
        const PreviewFrame& f = *r->frame;
        char line[160];
        std::snprintf(line, sizeof line, "step %lld  |  %d x %d  |  %s%s", static_cast<long long>(f.step),
                      f.plan.output.width, f.plan.output.height, aether::profileName(f.plan.profile),
                      f.inspected ? "  |  Inspect Lighting" : "");
        label(line, style::faint);
        if (f.channelView != aether::View::Final && !picture.label.empty()) {
            label(picture.label, style::warning);
        }
        if (!preview.current()) {
            label("~ updating (the picture is of an earlier request)", style::warning);
        }
        if (!r->error.empty()) {
            label("x " + r->error, style::error);
        }
    } else if (const auto& r2 = preview.result();
               r2 && !r2->error.empty() && preview.mode() != PreviewMode::Empty) {
        label("x " + r2->error, style::error);
    }
    draw->PopClipRect();
}

/// The Effect workspace's viewport tool: the left button pans the picture too (nothing to select there).
class PanTool final : public ViewportTool {
public:
    const char* name() const override {
        return "View";
    }
    const char* hint() const override {
        return "Drag to pan the picture, wheel to zoom it, F to fit (the scene camera does not move)";
    }
    bool pointer(Workbench& bench, const ViewportFrame&, const ViewportPointer& p) override {
        if (p.down) {
            const ImVec2 d = ImGui::GetIO().MouseDelta;
            bench.layout().viewPan.x += d.x;
            bench.layout().viewPan.y += d.y;
            return true;
        }
        return false;
    }
};

std::unique_ptr<ViewportTool> makePanTool() {
    return std::make_unique<PanTool>();
}
} // namespace michelsonMorley
