#include "pages/arcEditor.hpp"

#include <imgui.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace puppetworks {
namespace {
using prkos::layers::contactKey;
using prkos::math::Vec2;
using prkos::math::Vec3;

constexpr ImU32 handWay = IM_COL32(120, 200, 255, 200), tipWay = IM_COL32(255, 190, 90, 230),
                quiet = IM_COL32(255, 255, 255, 60), bright = IM_COL32(255, 255, 255, 230),
                contactMark = IM_COL32(255, 90, 90, 255), plane = IM_COL32(255, 90, 90, 90);
constexpr std::array parts{ArcPart::UpperArm, ArcPart::Forearm, ArcPart::Bat};
constexpr std::array<const char*, 3> partLabels{"upper arm", "forearm", "bat"};

std::size_t nearestKey(const ArcHandles& arc, double seconds) {
    std::size_t nearest = 0;
    for (std::size_t k = 1; k < arc.arc.size(); ++k) {
        if (std::abs(arc.arc[k].ms - seconds * 1000) < std::abs(arc.arc[nearest].ms - seconds * 1000)) {
            nearest = k;
        }
    }
    return nearest;
}
double angleOf(const prkos::layers::ArcAngles& angles, ArcPart part) {
    return part == ArcPart::UpperArm  ? angles.upperArm
           : part == ArcPart::Forearm ? angles.forearm
                                      : angles.bat;
}
} // namespace

void ArcEditor::draw(const CharacterView& view, Vec3 pivotM, const ArcHandles& arc, double seconds,
                     prkos::layers::Animation& animation) {
    const bool overView = ImGui::IsItemHovered();
    const ImVec2 from = ImGui::GetItemRectMin(), to = ImGui::GetItemRectMax();
    const float u = ImGui::GetFontSize() / 16;
    const auto screen = [&](Vec3 m) { return view.toScreen(project(view.view, pivotM, m)); };
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->PushClipRect(from, to, true);

    const auto way = [&](const std::vector<Vec3>& points, ImU32 colour) {
        for (const Vec3 p : points) {
            list->PathLineTo(screen(p));
        }
        list->PathStroke(colour, ImDrawFlags_None, 2 * u);
    };
    way(arc.hand, handWay);
    way(arc.tip, tipWay);

    const std::size_t shown = held_ && hot_ ? hot_->key : nearestKey(arc, seconds);
    for (std::size_t k = 0; k < arc.keys.size(); ++k) {
        const ArcHandles::Arm& arm = arc.keys[k];
        for (std::size_t i = 1; i < arm.size(); ++i) {
            list->AddLine(screen(arm[i - 1]), screen(arm[i]), k == shown ? bright : quiet,
                          (k == shown ? 2 : 1) * u);
        }
        list->AddCircleFilled(screen(arm[3]), 3.5f * u, k == contactKey ? contactMark : tipWay);
    }
    // The contact: the bat lies in the plane of play there, wherever she is and however she is turned.
    const ImVec2 contact = screen(arc.keys[contactKey][3]);
    list->AddCircle(contact, 8 * u, contactMark, 0, 2 * u);
    list->AddText({contact.x + 11 * u, contact.y - 8 * u}, contactMark, "contact");
    if (view.view.orbit) {
        const Vec3 hub = arc.keys[contactKey][0];
        const double x = arc.side * 1.6;
        const std::array<Vec3, 4> corners{Vec3{hub.x - x / 2, hub.y - 1.1, 0},
                                          Vec3{hub.x + x, hub.y - 1.1, 0}, Vec3{hub.x + x, hub.y + 1.07, 0},
                                          Vec3{hub.x - x / 2, hub.y + 1.07, 0}};
        for (const Vec3 corner : corners) {
            list->PathLineTo(screen(corner));
        }
        list->PathStroke(plane, ImDrawFlags_Closed, 1.5f * u);
        hot_.reset();
        held_ = false;
        list->PopClipRect();
        return;
    }

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (held_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        held_ = false;
    }
    if (!held_) {
        // The nearest in reach, those of the key shown first: they lie on each other at the shoulder's end.
        hot_.reset();
        float reach = 9 * u;
        const auto consider = [&](ArcHandle handle) {
            const ImVec2 p = screen(placeOf(arc, handle));
            if (const float d = std::hypot(p.x - mouse.x, p.y - mouse.y); overView && d < reach) {
                reach = d;
                hot_ = handle;
            }
        };
        for (const ArcPart part : parts) {
            consider({shown, part});
        }
        for (std::size_t k = 0; k < arc.keys.size() && !hot_; ++k) {
            consider({k, ArcPart::Bat});
        }
        held_ = hot_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    } else if (const ImVec2 moved = ImGui::GetIO().MouseDelta; moved.x != 0 || moved.y != 0) {
        const Vec3 place = placeOf(arc, *hot_);
        const Vec2 depth = project(view.view, pivotM, {0, 0, place.z}), picture = view.toPicture(mouse);
        dragHandle(animation, arc, *hot_, {picture.x - depth.x, picture.y - depth.y});
    }
    for (const ArcPart part : parts) {
        const ImVec2 p = screen(placeOf(arc, {shown, part}));
        list->AddCircleFilled(p, 5 * u, IM_COL32(20, 24, 28, 255));
        list->AddCircle(p, 5 * u, bright, 0, 2 * u);
    }
    if (hot_) {
        const ImVec2 p = screen(placeOf(arc, *hot_));
        const prkos::layers::BatKey& key = arc.arc[hot_->key];
        list->AddCircle(p, 8 * u, tipWay, 0, 2 * u);
        ImGui::SetTooltip("%s at %+.0f ms: %.0f\u00b0", partLabels[std::size_t(hot_->part)], key.ms,
                          angleOf(key.angles, hot_->part));
    }
    list->PopClipRect();
}
} // namespace puppetworks
