#include "view/playView.hpp"

#include "prkos/platform/sdl.hpp"

#include <algorithm>
#include <cmath>

namespace puppetworks {
namespace {
using prkos::math::Vec2;
using prkos::platform::checkSdl;
using toolkit::Rgba;

constexpr Rgba background = Rgba::hex(0x18242c); // the prototype's canvas
constexpr Rgba gridColour = Rgba::hex(0x22323c);
constexpr Rgba frameColour = Rgba::hex(0x4a5a64);
constexpr Rgba solidFill = Rgba::hex(0x6d6252);
constexpr Rgba solidEdge = Rgba::hex(0xa89878);
constexpr double metre = 25; // units
} // namespace

PlayView::PlayView(SDL_Renderer* renderer, prkos::paint::PainterlyRenderer* painter, Wardrobe& wardrobe,
                   Machines& machines)
    : renderer_(renderer), painter_(painter), wardrobe_(wardrobe), machines_(machines) {}

PlayView::~PlayView() {
    if (target_) {
        SDL_DestroyTexture(target_);
    }
}

Vec2 PlayView::localMouse() const {
    const ImVec2 m = ImGui::GetIO().MousePos;
    return {m.x - origin_.x, m.y - origin_.y};
}

ImVec2 PlayView::screen(Vec2 units, double depthUnits) const {
    const Vec2 p = placed_.toScreen({units.x + shearX_ * depthUnits, units.y - shearY_ * depthUnits});
    return {origin_.x + float(p.x), origin_.y + float(p.y)};
}

Vec2 PlayView::pixel(Vec2 units) const {
    const Vec2 p = placed_.toScreen(units);
    return {p.x * density_, p.y * density_};
}

void PlayView::ensureTarget() {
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
    checkSdl(target_ != nullptr, "Create the course view's picture");
}

void PlayView::triangle(Vec2 a, Vec2 b, Vec2 c, Rgba colour) {
    const SDL_FColor fc{colour.r, colour.g, colour.b, colour.a};
    for (const Vec2 p : {a, b, c}) {
        vertices_.push_back({{float(p.x), float(p.y)}, fc, {0, 0}});
    }
}

void PlayView::line(Vec2 a, Vec2 b, Rgba colour, float widthPx) {
    const Vec2 d = b - a;
    const double length = std::hypot(d.x, d.y);
    if (length <= 0) {
        return;
    }
    const double half = widthPx * density_ * 0.5;
    const Vec2 n{-d.y / length * half, d.x / length * half};
    triangle(a + n, b + n, b - n, colour);
    triangle(a + n, b - n, a - n, colour);
}

void PlayView::fillCourse(const PlayScene& scene) {
    if (filledRevision_ != scene.revision) {
        fill_.clear();
        for (const Polygon& polygon : *scene.polygons) {
            if (polygon.size() < 3) {
                continue;
            }
            for (const auto& t : triangulate(polygon)) {
                for (const int i : t) {
                    fill_.push_back(polygon[std::size_t(i)]);
                }
            }
        }
        filledRevision_ = scene.revision;
    }
    for (std::size_t i = 0; i + 2 < fill_.size(); i += 3) {
        triangle(pixel(fill_[i]), pixel(fill_[i + 1]), pixel(fill_[i + 2]), solidFill);
    }
}

void PlayView::paint(const PlayScene& scene, const PlayCamera& cam) {
    SDL_Texture* previous = SDL_GetRenderTarget(renderer_);
    checkSdl(SDL_SetRenderTarget(renderer_, target_), "Draw into the course view");
    SDL_SetRenderDrawColorFloat(renderer_, background.r, background.g, background.b, 1);
    SDL_RenderClear(renderer_);
    vertices_.clear();
    // The grid: one metre, over what the view shows.
    const Vec2 topLeft = cam.toWorld({0, 0}), bottomRight = cam.toWorld({size_.x, size_.y});
    const double x0 = std::floor(topLeft.x / metre) * metre, y0 = std::floor(topLeft.y / metre) * metre;
    for (double x = x0; x < bottomRight.x; x += metre) {
        line(pixel({x, y0}), pixel({x, bottomRight.y}), gridColour, 1);
    }
    for (double y = y0; y < bottomRight.y; y += metre) {
        line(pixel({x0, y}), pixel({bottomRight.x, y}), gridColour, 1);
    }
    const std::array<Vec2, 4> frame{
        {{0, 0}, {scene.width, 0}, {scene.width, scene.height}, {0, scene.height}}};
    for (std::size_t i = 0; i < 4; ++i) {
        line(pixel(frame[i]), pixel(frame[(i + 1) % 4]), frameColour, 1);
    }
    if (scene.polygons) {
        fillCourse(scene);
        for (const Polygon& polygon : *scene.polygons) {
            if (polygon.size() < 3) {
                continue;
            }
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                line(pixel(polygon[i]), pixel(polygon[(i + 1) % polygon.size()]), solidEdge, 1.2f);
            }
        }
    }
    if (!vertices_.empty()) {
        SDL_RenderGeometry(renderer_, nullptr, vertices_.data(), int(vertices_.size()), nullptr, 0);
    }

    // The models: everyone in one call.
    modelsDrawn_ = false;
    if (painter_) {
        placements_.resize(scene.batters.size() + scene.crawlers.size());
        instances_.clear();
        std::size_t slot = 0;
        for (const BatterModel& b : scene.batters) {
            Placement& p = placements_[slot++];
            p.count = 0;
            if (b.body && b.solved && wardrobe_.ready()) {
                wardrobe_.dress(*b.body, *b.solved, true, p);
            }
        }
        for (const prkos::crawler::Pose* pose : scene.crawlers) {
            Placement& p = placements_[slot++];
            p.count = 0;
            if (pose) {
                machines_.dress(*pose, p);
            }
        }
        for (Placement& p : placements_) {
            for (std::size_t i = 0; i < p.count; ++i) {
                if (shearX_ != 0) {
                    shearPalette(p.poses[i].palette, shearX_);
                    p.drawn[i].origin.x += shearX_ * p.drawn[i].depthM;
                }
                instances_.push_back(p.drawn[i]);
            }
        }
        if (!instances_.empty()) {
            ViewSettings light = scene.light;
            const prkos::paint::PlainLight plain{.towardsSun = towardsSun(light),
                                                 .ambient = float(light.ambient),
                                                 .sun = float(light.sun),
                                                 .rise = shearY_};
            painter_->drawModels(instances_, camera_, viewport_, plain);
            modelsDrawn_ = true;
        }
    }
    checkSdl(SDL_SetRenderTarget(renderer_, previous), "Restore the window's target");
}

void PlayView::draw(const char* id, ImVec2 size, const PlayCamera& camera, const PlayScene& scene) {
    const ImGuiIO& io = ImGui::GetIO();
    size_ = {std::max(size.x, 8.f), std::max(size.y, 8.f)};
    density_ = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1;
    viewport_ = {int(std::lround(size_.x)), int(std::lround(size_.y)),
                 std::max(1, int(std::lround(size_.x * density_))),
                 std::max(1, int(std::lround(size_.y * density_)))};
    origin_ = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, size_,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    hovered_ = ImGui::IsItemHovered();
    placed_ = camera;
    zoom_ = camera.zoom;
    shearX_ = scene.shearX;
    shearY_ = scene.shearY;

    // The models' camera: the view's middle, in metres, at the same pixels per metre as the course.
    const Vec2 middle = camera.toWorld({size_.x / 2.0, size_.y / 2.0});
    const double unit = std::min(viewport_.pixelWidth / 16.0, viewport_.pixelHeight / 10.0);
    camera_ = {{middle.x / metre, middle.y / metre}, camera.zoom * metre * density_ / unit};

    ensureTarget();
    paint(scene, camera);
    ImDrawList* list = ImGui::GetWindowDrawList();
    list->AddImage(reinterpret_cast<ImTextureID>(target_), origin_,
                   {origin_.x + size_.x, origin_.y + size_.y});
}

} // namespace puppetworks
