#include "pages/layersPanel.hpp"

#include "pages/pageWidgets.hpp"
#include "prkos/motion/layers/animation.hpp"
#include "toolkit/paramPanel.hpp"

#include <imgui.h>

#include <cfloat>
#include <cstdio>
#include <filesystem>

namespace puppetworks {
LayersPanel::LayersPanel(SharedTuning& shared) : shared_(shared) {
    const std::string path = (std::filesystem::current_path() / "play-animation.json").string();
    std::snprintf(path_, sizeof path_, "%s", path.c_str());
}

void LayersPanel::draw(const prkos::layers::LayerCosts* costs) {
    if (!ImGui::CollapsingHeader("Layered animation", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::PushID("layers");
    ImGui::Checkbox("the batter is drawn by the layers", &shared_.session.batter.layered);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip(
            "off: the earlier animation. She moves and strikes the same either way. In the game: L");
    }
    list(costs);
    file();
    ImGui::PopID();
}

void LayersPanel::list(const prkos::layers::LayerCosts* costs) {
    if (costs) {
        usual_.follow(*costs, .05);
    }
    prkos::layers::LayerSettings& layers = shared_.session.batter.animation.layers;
    constexpr ImGuiTableFlags flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg;
    if (!ImGui::BeginTable("layers", costs ? 5 : 4, flags)) {
        return;
    }
    ImGui::TableSetupColumn("layer", ImGuiTableColumnFlags_WidthStretch, 1.4f);
    ImGui::TableSetupColumn("mute", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("solo", ImGuiTableColumnFlags_WidthFixed);
    ImGui::TableSetupColumn("weight", ImGuiTableColumnFlags_WidthStretch, 1.6f);
    if (costs) {
        ImGui::TableSetupColumn("cost", ImGuiTableColumnFlags_WidthFixed);
    }
    ImGui::TableHeadersRow();
    for (const prkos::layers::Layer layer : prkos::layers::allLayers()) {
        prkos::layers::LayerSetting& s = layers[layer];
        ImGui::PushID(int(layer));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        const std::string_view label = prkos::layers::labelOf(layer);
        const bool acts = layers.weight(layer) > 0;
        ImGui::PushStyleColor(ImGuiCol_Text,
                              ImGui::GetStyleColorVec4(acts ? ImGuiCol_Text : ImGuiCol_TextDisabled));
        ImGui::TextUnformatted(label.data(), label.data() + label.size());
        ImGui::PopStyleColor();
        ImGui::BeginDisabled(layer == prkos::layers::Layer::Base); // (what the others are laid on)
        ImGui::TableNextColumn();
        ImGui::Checkbox("##mute", &s.mute);
        ImGui::TableNextColumn();
        ImGui::Checkbox("##solo", &s.solo);
        ImGui::TableNextColumn();
        ImGui::SetNextItemWidth(-FLT_MIN);
        constexpr double none = 0, all = 1;
        ImGui::SliderScalar("##weight", ImGuiDataType_Double, &s.weight, &none, &all, "%.2f");
        ImGui::EndDisabled();
        if (costs) {
            ImGui::TableNextColumn();
            ImGui::Text("%5.1f \u00b5s", usual_[layer]);
        }
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (costs) {
        constexpr double frame = 1e6 / 60;
        ImGui::Text("The whole pose: %.0f \u00b5s, %.2f %% of a frame", usual_.microseconds(),
                    100 * usual_.microseconds() / frame);
    }
}

void LayersPanel::numbers() {
    prkos::layers::Animation& animation = shared_.session.batter.animation;
    prkos::layers::Animation plain;
    const auto own = prkos::layers::numbersOf(animation), builtIn = prkos::layers::numbersOf(plain);
    const auto specOf = [](const prkos::layers::Number& n) {
        return toolkit::SliderSpec{
            .label = n.label, .minimum = n.minimum, .maximum = n.maximum, .step = n.step, .unit = n.unit};
    };
    std::string_view section;
    bool open = false;
    for (std::size_t first = 0; first < own.size();) {
        std::size_t end = first;
        int changed = 0;
        for (;
             end < own.size() && own[end].section == own[first].section && own[end].group == own[first].group;
             ++end) {
            changed += *own[end].value != *builtIn[end].value;
        }
        if (own[first].section != section) {
            section = own[first].section;
            open = ImGui::CollapsingHeader(prkos::layers::sectionLabel(section).data());
        }
        if (open) {
            ImGui::PushID(int(first));
            const std::string_view title = own[first].group.empty() ? "Numbers" : own[first].groupLabel;
            if (toolkit::beginParamGroup(title, changed, own[first].group.empty())) {
                const bool reset = toolkit::paramGroupDefaults(changed);
                for (std::size_t i = first; i < end; ++i) {
                    const double fallback = *builtIn[i].value * own[i].shownPer;
                    double shown = reset ? fallback : *own[i].value * own[i].shownPer;
                    if (toolkit::paramSlider(specOf(own[i]), shown, fallback) || reset) {
                        *own[i].value = shown / own[i].shownPer;
                    }
                }
                toolkit::endParamGroup();
            }
            ImGui::PopID();
        }
        first = end;
    }
}

void LayersPanel::file() {
    prkos::layers::Animation& animation = shared_.session.batter.animation;
    const auto attempt = [&](const auto& what, const char* done) {
        try {
            what();
            written_ = prkos::layers::toJson(animation);
            message_ = std::string(done) + path_;
        } catch (const std::exception& error) {
            message_ = error.what();
            follows_ = false;
        }
    };
    const auto save = [&] { prkos::layers::save(animation, path_); };
    if (ImGui::Button("Save")) {
        attempt(save, "wrote ");
    }
    ImGui::SameLine();
    if (ImGui::Button("Open")) {
        attempt([&] { animation = prkos::layers::load(path_); }, "opened ");
    }
    ImGui::SameLine();
    if (ImGui::Button("Defaults")) {
        animation = {};
    }
    ImGui::SameLine();
    ImGui::Checkbox("save every change", &follows_);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("a game started with --practice in this folder, or with --animation and this file, "
                          "follows");
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##path", path_, sizeof path_);
    if (follows_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        prkos::layers::toJson(animation) != written_) {
        attempt(save, "wrote ");
    }
    hint(message_);
}
} // namespace puppetworks
