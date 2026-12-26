#include "pages/layersPanel.hpp"

#include "pages/pageWidgets.hpp"
#include "prkos/motion/layers/animation.hpp"

#include <imgui.h>

#include <cfloat>
#include <cstdio>
#include <filesystem>

namespace puppetworks {
LayersPanel::LayersPanel(SharedTuning& shared) : shared_(shared) {
    const std::string path = (std::filesystem::current_path() / "play-animation.json").string();
    std::snprintf(path_, sizeof path_, "%s", path.c_str());
}

void LayersPanel::draw() {
    if (!ImGui::CollapsingHeader("Layered animation", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::PushID("layers");
    ImGui::Checkbox("the batter is drawn by the layers", &shared_.session.batter.layered);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip(
            "off: the earlier animation. She moves and strikes the same either way. In the game: L");
    }
    file();
    ImGui::PopID();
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
