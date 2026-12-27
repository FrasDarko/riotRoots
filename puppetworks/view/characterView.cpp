#include "view/characterView.hpp"

#include "toolkit/paramPanel.hpp"

#include "prkos/motion/rig/skeleton.hpp"
#include "prkos/platform/sdl.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace puppetworks {
namespace stage = seedAndSprocket::stage;
namespace {
using prkos::math::Vec2;
using prkos::math::Vec3;
using prkos::platform::checkSdl;
using toolkit::Rgba;

constexpr Rgba pictureBackground = Rgba::hex(0x143033); // the prototype's 2D view
constexpr Rgba orbitBackground = Rgba::hex(0x22262a);   // and its 3D view
constexpr Rgba bandTop = Rgba::hex(0x7a5a3a);           // the walk band: the top face of a plate
constexpr Rgba bandFront = Rgba::hex(0x5a3f28);         // and its front
constexpr Rgba metreTick = Rgba::hex(0xffffff, 0.5f);
constexpr double bandHalfDepthM =
    0.15;                           // the band runs from 15 cm in front of the gameplay plane to 15 behind
constexpr double bandFrontM = 0.24; // the front face's height under the floor

ImU32 colourOf(Rgba c) {
    return ImGui::ColorConvertFloat4ToU32({c.r, c.g, c.b, c.a});
}

/// A slider over a member of ViewSettings (toolkit::paramGroup reads the table).
struct ViewSlider {
    std::string_view label;
    double minimum, maximum, step;
    std::string_view unit;
    double ViewSettings::* member;
    double unitsPerDisplayUnit = 1;
};

constexpr std::array<ViewSlider, 4> lightSliders{{
    {"Sun direction", 0, 180, 1, "°", &ViewSettings::sunAngleDeg},
    {"Sun toward viewer", -60, 80, 1, "°", &ViewSettings::sunTowardViewerDeg},
    {"Ambient", 0, 1, 0.05, "", &ViewSettings::ambient},
    {"Sun", 0, 1.5, 0.05, "", &ViewSettings::sun},
}};
constexpr std::array<ViewSlider, 5> viewSliders{{
    {"Zoom", 0.25, 8, 0.05, "×", &ViewSettings::zoom},
    {"Oblique px", -1, 1, 0.05, "", &ViewSettings::obliqueX},
    {"Oblique py", 0, 1, 0.05, "", &ViewSettings::obliqueY},
    {"Orbit yaw", -180, 180, 1, "°", &ViewSettings::orbitYawDeg},
    {"Orbit pitch", -89, 89, 1, "°", &ViewSettings::orbitPitchDeg},
}};

/// The ground's height at x on a polyline, metres.
double heightAt(std::span<const Vec2> outline, double x) {
    if (x <= outline.front().x) {
        return outline.front().y;
    }
    for (std::size_t i = 1; i < outline.size(); ++i) {
        if (x <= outline[i].x) {
            const Vec2 a = outline[i - 1], b = outline[i];
            return b.x > a.x ? a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x) : b.y;
        }
    }
    return outline.back().y;
}

} // namespace

bool lightControls(ViewSettings& view, const ViewSettings& defaults, bool defaultOpen) {
    return toolkit::paramGroup("Light", view, defaults, lightSliders, defaultOpen);
}

CharacterView::CharacterView(SDL_Renderer* renderer, prkos::paint::PainterlyRenderer* painter,
                             stage::Wardrobe& wardrobe)
    : renderer_(renderer), painter_(painter), wardrobe_(wardrobe) {
    if (!wardrobe_.ready()) {
        display.skeleton = true; // without her skin, her bones
    }
}

CharacterView::~CharacterView() {
    if (target_) {
        SDL_DestroyTexture(target_);
    }
}

ImVec2 CharacterView::toScreen(Vec2 m) const {
    const prkos::PixelPoint p = camera_.project({m.x, m.y}, viewport_);
    return {origin_.x + float(p.x) / density_, origin_.y + float(p.y) / density_};
}

Vec2 CharacterView::toPicture(ImVec2 screen) const {
    const prkos::WorldPoint m = camera_.unproject(
        {double(screen.x - origin_.x) * density_, double(screen.y - origin_.y) * density_}, viewport_);
    return {m.x, m.y};
}

void CharacterView::ensureTarget() {
    if (target_) {
        float w = 0, h = 0;
        SDL_GetTextureSize(target_, &w, &h);
        if (int(w) == viewport_.pixelWidth && int(h) == viewport_.pixelHeight) {
            return;
        }
        SDL_DestroyTexture(target_);
    }
    target_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET,
                                viewport_.pixelWidth, viewport_.pixelHeight);
    checkSdl(target_ != nullptr, "Create the character view's picture");
}

void CharacterView::draw(const char* id, ImVec2 size, const ViewScene& scene) {
    const ImGuiIO& io = ImGui::GetIO();
    size = {std::max(size.x, 8.f), std::max(size.y, 8.f)};
    density_ = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1;
    viewport_ = {int(std::lround(size.x)), int(std::lround(size.y)),
                 std::max(1, int(std::lround(size.x * density_))),
                 std::max(1, int(std::lround(size.y * density_)))};
    origin_ = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    // The camera: 1 shows about 2.6 m of height, centred on what the page follows (the pivot in the orbit).
    const auto frame = [&] {
        const Vec2 centre = view.orbit ? Vec2{scene.pivotM.x, scene.pivotM.y} : scene.followM;
        const double perMetre = viewport_.pixelHeight / 2.6 * view.zoom;
        const double unit = std::min(viewport_.pixelWidth / 16.0, viewport_.pixelHeight / 10.0);
        camera_ = {{centre.x + view.panM.x, centre.y + view.panM.y}, perMetre / unit};
    };
    frame();
    if (active && !scene.holdStill && (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) {
        if (view.orbit && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            view.orbitYawDeg = std::remainder(view.orbitYawDeg + io.MouseDelta.x * 0.5, 360.0);
            view.orbitPitchDeg = std::clamp(view.orbitPitchDeg + io.MouseDelta.y * 0.5, -89.0, 89.0);
        } else {
            const double perUnit = camera_.pixelsPerMeter(viewport_) / density_;
            view.panM.x -= io.MouseDelta.x / perUnit;
            view.panM.y -= io.MouseDelta.y / perUnit;
        }
    }
    if (hovered && io.MouseWheel != 0) {
        view.zoom = std::clamp(view.zoom * std::pow(1.15, double(io.MouseWheel)), 0.25, 8.0);
    }
    frame();

    ensureTarget();
    paintPicture(scene);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddImage(reinterpret_cast<ImTextureID>(target_), origin_, {origin_.x + size.x, origin_.y + size.y});
    list->PushClipRect(origin_, {origin_.x + size.x, origin_.y + size.y}, true);
    if (!scene.alone) {
        drawOverlay(scene);
    }
    const float u = ImGui::GetFontSize() / 16;
    if (view.orbit) {
        list->AddText({origin_.x + 8 * u, origin_.y + 6 * u}, colourOf(Rgba::hex(0x9aa6ad)),
                      "orange = right side (bat), teal = left; x red, y green, z blue (away)");
    }
    if (!wardrobe_.ready() && !wardrobe_.problem().empty()) {
        list->AddText({origin_.x + 8 * u, origin_.y + size.y - ImGui::GetTextLineHeight() - 6 * u},
                      colourOf(Rgba::hex(0xff9a7a)), wardrobe_.problem().c_str());
    }
    list->PopClipRect();
}

void CharacterView::quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, Rgba colour) {
    const int first = int(vertices_.size());
    const SDL_FColor fc{colour.r, colour.g, colour.b, colour.a};
    for (const Vec2 p : {a, b, c, d}) {
        vertices_.push_back({{float(p.x), float(p.y)}, fc, {0, 0}});
    }
    for (const int i : {0, 1, 2, 0, 2, 3}) {
        indices_.push_back(first + i);
    }
}

void CharacterView::line(Vec2 a, Vec2 b, Rgba colour, float widthPx) {
    const Vec2 d = b - a;
    const double length = std::hypot(d.x, d.y);
    if (length <= 0) {
        return;
    }
    const double half = widthPx * density_ * 0.5;
    const Vec2 n{-d.y / length * half, d.x / length * half};
    quad(a + n, b + n, b - n, a - n, colour);
}

void CharacterView::paintGround(const ViewScene& scene) {
    const auto pixel = [&](Vec2 m) {
        const prkos::PixelPoint p = camera_.project({m.x, m.y}, viewport_);
        return Vec2{p.x, p.y};
    };
    const auto at = [&](double x, double y, double z) {
        return pixel(project(view, scene.pivotM, {x, y, z}));
    };
    if (view.orbit) {
        // The grid and the axes under her, below the model.
        DisplaySettings ground{};
        ground.model = ground.skeleton = ground.joints = ground.centreOfMass = ground.bat = ground.limits =
            false;
        ground.ground = true;
        describeOverlay(*scene.body, *scene.solved, view, ground, scene.pivotM, scene.groundY, overlay_);
        for (const OverlayLine& l : overlay_.lines) {
            line(pixel(l.a), pixel(l.b), l.colour, l.widthPx);
        }
        return;
    }
    const double groundM = scene.groundY / (scene.solved->unitsPerCm * 100);
    const std::array<Vec2, 2> flat{{{scene.followM.x - 60, groundM}, {scene.followM.x + 60, groundM}}};
    const std::span<const Vec2> outline = scene.groundM.empty() ? std::span<const Vec2>(flat) : scene.groundM;
    double floor = outline.front().y;
    for (const Vec2 p : outline) {
        floor = std::max(floor, p.y);
    }
    const double front = -bandHalfDepthM, back = bandHalfDepthM;
    const double bottom = floor + bandFrontM;
    for (std::size_t i = 1; i < outline.size(); ++i) {
        const Vec2 a = outline[i - 1], b = outline[i];
        const Vec2 fa = at(a.x, a.y, front), fb = at(b.x, b.y, front);
        const Vec2 low = at(0, bottom, front);
        quad(fa, fb, {fb.x, low.y}, {fa.x, low.y}, bandFront);
    }
    for (std::size_t i = 1; i < outline.size(); ++i) {
        const Vec2 a = outline[i - 1], b = outline[i];
        quad(at(a.x, a.y, front), at(b.x, b.y, front), at(b.x, b.y, back), at(a.x, a.y, back), bandTop);
    }
    // A tick every metre across the band and down its front.
    const prkos::WorldPoint left = camera_.unproject({0, 0}, viewport_);
    const prkos::WorldPoint right = camera_.unproject({double(viewport_.pixelWidth), 0}, viewport_);
    const double reach = std::abs(view.obliqueX) * bandHalfDepthM + 1;
    for (double x = std::floor(std::max(left.x - reach, outline.front().x));
         x <= std::min(right.x + reach, outline.back().x); x += 1) {
        const double y = heightAt(outline, x);
        const Vec2 edge = at(x, y, front);
        line(at(x, y, back), edge, metreTick, 1);
        line(edge, {edge.x, at(0, bottom, front).y}, metreTick, 1);
    }
}

void CharacterView::paintPicture(const ViewScene& scene) {
    SDL_Texture* previous = SDL_GetRenderTarget(renderer_);
    checkSdl(SDL_SetRenderTarget(renderer_, target_), "Draw into the character view");
    const Rgba bg = scene.alone ? Rgba{0, 0, 0, 0} : view.orbit ? orbitBackground : pictureBackground;
    SDL_SetRenderDrawColorFloat(renderer_, bg.r, bg.g, bg.b, bg.a);
    SDL_RenderClear(renderer_);
    vertices_.clear();
    indices_.clear();
    if (display.ground && !scene.alone && scene.body && scene.solved) {
        paintGround(scene);
    }
    if (!vertices_.empty()) {
        SDL_RenderGeometry(renderer_, nullptr, vertices_.data(), int(vertices_.size()), indices_.data(),
                           int(indices_.size()));
    }
    if (painter_ && display.model && wardrobe_.ready() && scene.body && scene.solved) {
        wardrobe_.dress(*scene.body, *scene.solved, scene.bat, placement_);
        const Rotation turn = orbitRotation(view.orbitYawDeg, view.orbitPitchDeg);
        for (std::size_t i = 0; i < placement_.count; ++i) {
            prkos::character::SkinPose& pose = placement_.poses[i];
            prkos::paint::ModelInstance& drawn = placement_.drawn[i];
            if (view.orbit) {
                Vec3 origin = pose.originM;
                orbitPalette(pose.palette, origin, scene.pivotM, turn);
                drawn.origin = {origin.x, origin.y};
                drawn.depthM = origin.z;
            } else {
                shearPalette(pose.palette, view.obliqueX);
                drawn.origin.x += view.obliqueX * drawn.depthM;
            }
        }
        const prkos::paint::PlainLight light{.towardsSun = towardsSun(view),
                                             .ambient = float(view.ambient),
                                             .sun = float(view.sun),
                                             .rise = view.orbit ? 0 : view.obliqueY};
        painter_->drawModels(placement_.instances(), camera_, viewport_, light);
    }
    checkSdl(SDL_SetRenderTarget(renderer_, previous), "Restore the window's target");
}

prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> CharacterView::photograph() const {
    SDL_Texture* previous = SDL_GetRenderTarget(renderer_);
    checkSdl(SDL_SetRenderTarget(renderer_, target_), "Read the character view");
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> picture(
        SDL_RenderReadPixels(renderer_, nullptr));
    checkSdl(picture != nullptr, "Read the character view's picture");
    checkSdl(SDL_SetRenderTarget(renderer_, previous), "Restore the window's target");
    return picture;
}

void CharacterView::drawOverlay(const ViewScene& scene) {
    if (!scene.body || !scene.solved) {
        return;
    }
    DisplaySettings shown = display;
    shown.ground = false; // painted into the picture, under her
    describeOverlay(*scene.body, *scene.solved, view, shown, scene.pivotM, scene.groundY, overlay_);
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float u = ImGui::GetFontSize() / 16;
    for (const OverlayLine& l : overlay_.lines) {
        list->AddLine(toScreen(l.a), toScreen(l.b), colourOf(l.colour), l.widthPx * u);
    }
    for (const OverlayDot& d : overlay_.dots) {
        if (d.ring) {
            list->AddCircle(toScreen(d.at), d.radiusPx * u, colourOf(d.colour), 16, 2 * u);
        } else {
            list->AddCircleFilled(toScreen(d.at), d.radiusPx * u, colourOf(d.colour), 12);
        }
    }
}

void CharacterView::controls(const prkos::biped::Body& body) {
    // The skin.
    const auto skins = wardrobe_.skins();
    if (!skins.empty()) {
        const int chosen = wardrobe_.chosen();
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
        if (ImGui::BeginCombo("Skin", chosen >= 0 ? skins[std::size_t(chosen)].label.c_str() : "none")) {
            for (int i = 0; i < int(skins.size()); ++i) {
                if (ImGui::Selectable(skins[std::size_t(i)].label.c_str(), i == chosen)) {
                    wardrobe_.choose(i);
                }
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort) && chosen >= 0) {
            const auto& info = skins[std::size_t(chosen)];
            const auto bat = info.items.find("bat");
            ImGui::SetTooltip("%s: %s; the bat: %s", info.id.c_str(),
                              info.generator.empty() ? info.model.c_str()
                                                     : ("generated: " + info.generator).c_str(),
                              bat == info.items.end() ? "none" : bat->second.c_str());
        }
    }
    if (auto* shape = wardrobe_.shape();
        shape && ImGui::CollapsingHeader("Body shape", ImGuiTreeNodeFlags_DefaultOpen)) {
        // Keep a draft while dragging. One upload when released, even for a long drag.
        const auto& base = wardrobe_.defaults();
        bool apply = false;
        bool expanded = true;
        for (const auto& d : prkos::bipedShell::dimensions) {
            if (d.value == &prkos::bipedShell::Measurements::chestWidth) {
                expanded = ImGui::TreeNode("More measurements");
            }
            if (!expanded) {
                break;
            }
            const float centre = base.*d.value;
            const float range = centre * prkos::bipedShell::editLimit;
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * .54f);
            ImGui::SliderFloat(d.label, &(shape->*d.value), centre - range, centre + range, "%.2f cm",
                               ImGuiSliderFlags_AlwaysClamp);
            apply |= ImGui::IsItemDeactivatedAfterEdit();
        }
        if (expanded) {
            ImGui::TreePop();
        }
        if (ImGui::Button("Reset shape")) {
            *shape = base;
            apply = true;
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Preview only");
        if (apply) {
            wardrobe_.applyShape();
        }
    }
    if (!wardrobe_.problem().empty()) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored({1, .6f, .48f, 1}, "%s", wardrobe_.problem().c_str());
        ImGui::PopTextWrapPos();
    }

    if (ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::BeginDisabled(!wardrobe_.ready());
        ImGui::Checkbox("skin", &display.model);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::Checkbox("skeleton", &display.skeleton);
        ImGui::SameLine();
        ImGui::Checkbox("joints", &display.joints);
        ImGui::Checkbox("centre of mass", &display.centreOfMass);
        ImGui::SameLine();
        ImGui::Checkbox("ground", &display.ground);
        ImGui::SameLine();
        ImGui::Checkbox("bat attachment", &display.bat);
        ImGui::Checkbox("joint limits of", &display.limits);
        ImGui::SameLine();
        const prkos::rig::Skeleton& skeleton = body.skeleton();
        const int selected = std::clamp(display.selectedBone, 0, skeleton.boneCount() - 1);
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
        if (ImGui::BeginCombo("##joint", skeleton.bone(selected).id.c_str())) {
            for (const prkos::rig::Bone& b : skeleton.bones()) {
                if (b.dof && !b.free && ImGui::Selectable(b.id.c_str(), b.index == selected)) {
                    display.selectedBone = b.index;
                    display.limits = true;
                }
            }
            ImGui::EndCombo();
        }
    }
    lightControls(view, defaults, false);

    // The view: the picture or the orbit, its sliders, and where it is panned to.
    int changed = (view.orbit != defaults.orbit) + (view.panM.x != 0 || view.panM.y != 0);
    for (const ViewSlider& s : viewSliders) {
        changed += toolkit::differs(toolkit::specOf(s), toolkit::shownValue(s, view),
                                    toolkit::shownValue(s, defaults));
    }
    if (toolkit::beginParamGroup("View", changed, false)) {
        if (toolkit::paramGroupDefaults(changed)) {
            const ViewSettings light = view;
            view = defaults;
            view.sunAngleDeg = light.sunAngleDeg;
            view.sunTowardViewerDeg = light.sunTowardViewerDeg;
            view.ambient = light.ambient;
            view.sun = light.sun;
        }
        if (ImGui::RadioButton("Picture", !view.orbit)) {
            view.orbit = false;
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("Orbit", view.orbit)) {
            view.orbit = true;
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(view.panM.x == 0 && view.panM.y == 0);
        if (ImGui::SmallButton("Centre")) {
            view.panM = {};
        }
        ImGui::EndDisabled();
        for (const ViewSlider& s : viewSliders) {
            double shown = toolkit::shownValue(s, view);
            if (toolkit::paramSlider(toolkit::specOf(s), shown, toolkit::shownValue(s, defaults))) {
                toolkit::setShownValue(s, view, shown);
            }
        }
        ImGui::TextDisabled("Drag: pan (in the orbit: turn; right drag pans). Wheel: zoom.");
        toolkit::endParamGroup();
    }
}

} // namespace puppetworks
