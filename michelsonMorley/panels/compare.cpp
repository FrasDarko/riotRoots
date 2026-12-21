// The A/B comparison's panels (work order 11): the compact bar above the viewport, A and B in the viewport
// (toggle, split, side by side with the same zoom, the difference), and the full panel of the Lighting
// workspace: Pin A, B = current, the differing inputs before the images, the image differences with their
// spaces, incomplete marks, Re-run A, the experiment matrix of 11.3, the apply lock and export. The state and
// its rules are the workbench's CompareBench (app/compare.hpp) and studio/compareSession.hpp.
#include "app/workbench.hpp"
#include "panels/panels.hpp"
#include "panels/style.hpp"
#include "studio/lighting.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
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

std::string slotText(const CompareSlot& s) {
    std::string text = s.name + " | step " + std::to_string(s.step) + " | " +
                       channelInfo(shownChannel(s.render.channel, false, false)).title;
    switch (s.render.fog) {
    case aether::FogMode::None:
        text += " | no fog";
        break;
    case aether::FogMode::Ambient:
        text += " | ambient fog";
        break;
    case aether::FogMode::Transfer:
        text += " | R-HRC";
        break;
    }
    return text;
}

void incompleteBadge(const CompareSlot& s) {
    if (s.capture.incomplete.empty()) {
        style::badge("*", "repeatable", style::good);
        style::tip("Nothing happened that its inputs cannot repeat");
    } else {
        std::string all;
        for (const std::string& r : s.capture.incomplete) {
            all += (all.empty() ? "" : "\n") + r;
        }
        style::badge("!", "incomplete (" + std::to_string(s.capture.incomplete.size()) + ")", style::warning);
        style::tip(all);
    }
}

void differenceRow(const char* title, const ImageDifference& d) {
    if (!d.comparable) {
        badgeLine("~", std::string(title) + ": not compared: " + d.reason, style::warning);
        return;
    }
    ImGui::TextWrapped("%s: max %s, mean %s, rms %s; %zu of %zu pixels differ", title,
                       number(d.maxAbs).c_str(), number(d.meanAbs).c_str(), number(d.rms).c_str(),
                       d.differing, d.pixels);
    style::note("  in " + d.space);
}

void labelAt(ImDrawList* draw, ImVec2 at, const std::string& text, ImU32 colour) {
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    draw->AddRectFilled({at.x - 4, at.y - 2}, {at.x + size.x + 4, at.y + size.y + 2}, IM_COL32(0, 0, 0, 170),
                        3);
    draw->AddText(at, colour, text.c_str());
}

void image(ImDrawList* draw, view::ScreenTexture& texture, const ImageFit& fit, float u0 = 0, float u1 = 1) {
    if (texture.empty() || !(fit.width > 0)) {
        return;
    }
    const float left = float(fit.left + fit.width * u0), right = float(fit.left + fit.width * u1);
    draw->AddImage(texture.id(), {left, float(fit.top)}, {right, float(fit.top + fit.height)}, {u0, 0},
                   {u1, 1});
}
} // namespace

void setChannel(Workbench& bench, LightingChannel channel) {
    PreviewView& view = bench.preview().view;
    const ChannelInfo& info = channelInfo(channel);
    view.channel = info.view;
    view.linearHdr = channel == LightingChannel::LinearHdr;
    view.clean = channel == LightingChannel::Clean;
}

void drawCompareBar(Workbench& bench) {
    CompareBench& ab = bench.compare();
    ImGui::AlignTextToFramePadding();
    style::badge("*", "A/B", style::teal);
    ImGui::SameLine();
    if (ab.a()) {
        style::faintText("A: " + slotText(*ab.a()));
        ImGui::SameLine();
        style::faintText(ab.bLive() ? "| B: current preview"
                                    : "| B: " + (ab.b() ? ab.b()->name : std::string("-")));
    } else {
        style::badge("~", "no A pinned", style::warning);
    }
    ImGui::SameLine(0, 12);
    int mode = int(ab.mode);
    const char* modes[] = {"Toggle", "Split", "Side by side", "Difference"};
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.5f);
    if (ImGui::Combo("##abmode", &mode, modes, 4)) {
        ab.mode = CompareBench::Mode(mode);
    }
    style::tip("Toggle A and B, a split with a slider, side by side with the same zoom, or |A - B| (only for "
               "comparable grids)");
    ImGui::SameLine();
    if (ab.mode == CompareBench::Mode::Toggle) {
        if (ImGui::Button(ab.showA ? "Showing A" : "Showing B")) {
            ab.showA = !ab.showA;
        }
        style::tip("Flip between A and B in the same place");
    } else if (ab.mode == CompareBench::Mode::Split) {
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
        ImGui::SliderFloat("##split", &ab.split, 0, 1, "A | B at %.2f");
        style::tip("Where A ends and B begins across the picture");
    } else if (ab.mode == CompareBench::Mode::Difference) {
        int space = int(ab.space);
        const char* spaces[] = {"linear HDR", "display"};
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6);
        if (ImGui::Combo("##abspace", &space, spaces, 2)) {
            ab.space = DifferenceSpace(space);
        }
        style::tip("Linear HDR before exposure and tone mapping, or the display picture after them");
    }
    ImGui::SameLine();
    if (ImGui::Button("Close A/B")) {
        ab.open = false;
    }
    if (ab.running()) {
        ImGui::SameLine();
        style::badge("~", ab.status(), style::warning);
    }
}

ImageFit drawComparePicture(Workbench& bench, ImDrawList* draw, ImVec2 panelMin, ImVec2 panelMax,
                            const ImageFit& fit) {
    CompareBench& ab = bench.compare();
    view::ScreenTexture& b = ab.bLive() ? bench.previewTexture() : ab.textureB();
    const std::string bName =
        ab.bLive() ? "B: current preview" : "B: " + (ab.b() ? ab.b()->name : std::string("-"));
    const std::string aName = ab.a() ? "A: " + ab.a()->name : "A: not pinned (Pin A)";
    const ImVec2 top{panelMin.x + 8, panelMin.y + 6 + ImGui::GetFontSize() * 3 + 16};
    ImageFit bFit = fit;
    switch (ab.mode) {
    case CompareBench::Mode::Toggle:
        image(draw, ab.showA ? ab.textureA() : b, fit);
        labelAt(draw, top, ab.showA ? aName : bName, style::teal);
        break;
    case CompareBench::Mode::Split: {
        image(draw, ab.textureA(), fit, 0, ab.split);
        image(draw, b, fit, ab.split, 1);
        const float x = float(fit.left + fit.width * ab.split);
        draw->AddLine({x, float(fit.top)}, {x, float(fit.top + fit.height)}, style::teal, 2);
        labelAt(draw, {std::max(panelMin.x + 8, x - ImGui::CalcTextSize(aName.c_str()).x - 10), top.y}, aName,
                style::teal);
        labelAt(draw, {x + 8, top.y}, bName, style::teal);
        break;
    }
    case CompareBench::Mode::SideBySide: {
        const Layout& layout = bench.layout();
        const float half = (panelMax.x - panelMin.x) / 2;
        const ImageFit left =
            fitImage(panelMin.x, panelMin.y, half - 2, panelMax.y - panelMin.y, fit.imageWidth,
                     fit.imageHeight, layout.viewZoom, {layout.viewPan.x / 2, layout.viewPan.y});
        bFit = fitImage(panelMin.x + half + 2, panelMin.y, half - 2, panelMax.y - panelMin.y, fit.imageWidth,
                        fit.imageHeight, layout.viewZoom, {layout.viewPan.x / 2, layout.viewPan.y});
        draw->PushClipRect(panelMin, {panelMin.x + half - 2, panelMax.y}, true);
        image(draw, ab.textureA(), left);
        draw->PopClipRect();
        draw->PushClipRect({panelMin.x + half + 2, panelMin.y}, panelMax, true);
        image(draw, b, bFit);
        draw->PopClipRect();
        draw->AddLine({panelMin.x + half, panelMin.y}, {panelMin.x + half, panelMax.y}, style::teal, 2);
        labelAt(draw, top, aName, style::teal);
        labelAt(draw, {panelMin.x + half + 10, top.y}, bName, style::teal);
        break;
    }
    case CompareBench::Mode::Difference:
        if (!ab.difference().empty()) {
            image(draw, ab.textureDifference(), fit);
        }
        labelAt(draw, top, ab.difference().label.empty() ? "|A - B|: pin A first" : ab.difference().label,
                ab.difference().empty() ? style::warning : style::teal);
        break;
    }
    if (ab.a() && ab.a()->shown.width != fit.imageWidth && ab.mode != CompareBench::Mode::Difference) {
        labelAt(draw, {top.x, top.y + ImGui::GetFontSize() + 8},
                "! A is " + std::to_string(ab.a()->shown.width) + " x " +
                    std::to_string(ab.a()->shown.height) + ", B " + std::to_string(fit.imageWidth) + " x " +
                    std::to_string(fit.imageHeight) + ": not the same grid, each is fitted",
                style::warning);
    }
    return bFit;
}

void drawComparePanel(Workbench& bench) {
    CompareBench& ab = bench.compare();
    style::heading("A/B comparison");
    style::note(
        "Pin A locks the shown paused frame and its inputs (a clean capture); B is the current preview, "
        "changed by you, or a run of the matrix below. Runs go one after the other on the one preview "
        "worker; your selection and playback come back after them.");
    if (ImGui::Button("Pin A")) {
        if (std::string why = ab.pinA(bench); !why.empty()) {
            bench.note("Pin A: " + why, Message::Level::Warning);
        } else {
            ab.open = true;
        }
    }
    style::tip("A = the shown frame (paused, current), with every input that decided it");
    ImGui::SameLine();
    if (style::buttonOr("Clear A", ab.a().has_value(), "Nothing pinned")) {
        ab.clearA();
    }
    ImGui::SameLine();
    if (style::buttonOr("B = current", !ab.bLive(), "B follows the current preview already")) {
        ab.followPreview();
    }
    style::tip("B follows the preview: change a parameter, a profile, a revision or a switch and compare");
    ImGui::SameLine();
    if (style::buttonOr("Swap", ab.a() && ab.b(), "Needs A and B")) {
        ab.swap();
    }
    if (style::buttonOr("Re-run A", ab.a().has_value() && !ab.running(),
                        "Pin A first (or wait for the runs)")) {
        if (std::string why = ab.rerunA(bench); !why.empty()) {
            bench.note("Re-run A: " + why, Message::Level::Warning);
        }
    }
    style::tip(
        "Run A again from an empty world at step 0 with its own inputs: the logical inputs must be equal "
        "and, on this CPU reference, the linear image too");
    ImGui::SameLine();
    if (style::buttonOr("Export", ab.a().has_value(), "Pin A first")) {
        std::string error;
        const std::filesystem::path file = ab.exportCaptures(bench, &error);
        if (file.empty()) {
            bench.note("Export: " + error, Message::Level::Error);
        } else {
            bench.note("Exported clean PNGs and their descriptions to " + file.parent_path().string());
        }
    }
    style::tip(
        "Clean PNGs of A and B (the display picture, no overlays) with JSON descriptions of their inputs "
        "and of the comparison, in the local folder's captures/ (the linear HDR is not saved)");
    ImGui::SameLine();
    ImGui::Checkbox("In viewport", &ab.open);
    style::tip("Show A and B in the viewport (also the viewport's A/B button)");

    bool locked = ab.locked();
    if (ImGui::Checkbox("Lock inputs while comparing", &locked)) {
        ab.setLocked(bench, locked);
    }
    style::tip(
        "Held, a new valid revision of a document (yours or an outside tool's) is prepared and waits; it "
        "applies when the lock is released. Runs of the comparison hold it while they run");
    for (const std::string& name : ab.waiting(bench)) {
        badgeLine("~", name + ": a new revision waits for the comparison to end", style::warning);
    }
    if (ab.running()) {
        badgeLine("~", ab.status(), style::warning);
        ImGui::SameLine();
        if (ImGui::Button("Cancel runs")) {
            ab.cancel(bench);
        }
    } else if (!ab.status().empty()) {
        style::faintText(ab.status());
    }

    ImGui::Separator();
    if (ab.a()) {
        incompleteBadge(*ab.a());
        ImGui::SameLine();
        ImGui::TextWrapped("A: %s", slotText(*ab.a()).c_str());
    }
    if (ab.b()) {
        incompleteBadge(*ab.b());
        ImGui::SameLine();
        ImGui::TextWrapped("B: %s", (ab.bLive() ? "current preview | step " + std::to_string(ab.b()->step)
                                                : slotText(*ab.b()))
                                        .c_str());
    } else if (ab.a()) {
        style::faintText("B: waiting for a current, paused picture");
    }
    if (const auto& c = ab.comparison()) {
        // The differing inputs come first, before any image.
        int logical = 0;
        for (const InputDifference& d : c->inputs) {
            logical += d.logical ? 1 : 0;
        }
        style::heading(logical == 0 ? "Inputs: no logical difference" : "Differing inputs");
        if (!c->inputs.empty() &&
            ImGui::BeginTable(
                "abInputs", 3,
                ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY |
                    ImGuiTableFlags_Resizable,
                {0, std::min(ImGui::GetTextLineHeightWithSpacing() * (float(c->inputs.size()) + 1.5f),
                             ImGui::GetTextLineHeightWithSpacing() * 9)})) {
            ImGui::TableSetupColumn("Field");
            ImGui::TableSetupColumn("A");
            ImGui::TableSetupColumn("B");
            ImGui::TableHeadersRow();
            for (const InputDifference& d : c->inputs) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                if (d.logical) {
                    ImGui::TextUnformatted(d.field.c_str());
                } else {
                    style::faintText(d.field + " (label)");
                }
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", d.a.c_str());
                ImGui::TableNextColumn();
                ImGui::TextWrapped("%s", d.b.c_str());
            }
            ImGui::EndTable();
        }
        style::heading("Images");
        differenceRow("HDR", c->hdr);
        differenceRow("Display", c->display);
        if (!c->complete()) {
            style::heading("Incomplete");
            for (const std::string& r : c->incomplete) {
                badgeLine("!", r, style::warning);
            }
        }
    }
    if (ab.rerun().done) {
        style::heading("Re-run A");
        if (ab.rerun().matches) {
            badgeLine("*", "the same logical inputs and the same linear image", style::good);
        } else {
            badgeLine("x", "differs from A", style::error);
            for (const InputDifference& d : ab.rerun().inputs) {
                if (d.logical) {
                    style::note(d.field + ": " + d.a + " / " + d.b);
                }
            }
            if (ab.rerun().hdr.comparable) {
                style::note(std::to_string(ab.rerun().hdr.differing) + " pixels differ in linear HDR");
            }
        }
    }

    ImGui::Separator();
    style::heading("Experiment matrix (11.3)");
    for (const ExperimentPreset& p : ab.presets(bench)) {
        ImGui::PushID(p.id.c_str());
        if (style::buttonOr("Run", p.available && !ab.running(),
                            p.available ? "A comparison is running" : p.unavailable.c_str())) {
            if (std::string why = ab.runPreset(bench, p.id); !why.empty()) {
                bench.note(p.question + ": " + why, Message::Level::Warning);
            } else {
                ab.open = true;
            }
        }
        ImGui::SameLine();
        ImGui::TextWrapped("%s", p.question.c_str());
        style::tip("Varies: " + p.varies + "\nHeld equal: " + p.heldEqual +
                   (p.opticalOnly ? "\nOne history: the same state is drawn again"
                                  : "\nEach builds its own history"));
        if (!p.available) {
            style::note("unavailable: " + p.unavailable);
        }
        ImGui::PopID();
    }
    if (!ab.runs().empty()) {
        style::heading("Runs");
        for (std::size_t i = 0; i < ab.runs().size(); ++i) {
            const CompareSlot& s = ab.runs()[i];
            ImGui::PushID(int(i));
            if (ImGui::SmallButton("A")) {
                ab.chooseA(i);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("B")) {
                ab.chooseB(i);
            }
            ImGui::SameLine();
            ImGui::TextUnformatted(s.name.c_str());
            ImGui::SameLine();
            incompleteBadge(s);
            if (!s.exact) {
                ImGui::SameLine();
                badgeLine("~", "inexact", style::warning);
            }
            if (!s.note.empty()) {
                style::tip(s.note);
            }
            ImGui::PopID();
        }
    }
}
} // namespace michelsonMorley
