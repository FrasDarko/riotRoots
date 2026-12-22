#include "view/parts.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <type_traits>

namespace nursery {
namespace {
void require(bool ok) {
    if (!ok) {
        throw std::runtime_error(SDL_GetError());
    }
}
constexpr auto mint = IM_COL32(178, 229, 144, 255);
constexpr auto white = IM_COL32(226, 237, 230, 255);
constexpr auto ink = IM_COL32(17, 34, 32, 235);
} // namespace
bool sameMesh(const build::Recipe& a, const build::Recipe& b) {
    return a.geometry == b.geometry && a.material == b.material && a.length == b.length &&
           a.radius == b.radius && a.bend == b.bend && a.twist == b.twist && a.crease == b.crease &&
           a.widths == b.widths && a.order == b.order && a.ruffle == b.ruffle && a.lobes == b.lobes &&
           a.anatomy.type == b.anatomy.type && a.anatomy.fold == b.anatomy.fold &&
           a.stack.empty() == b.stack.empty() && a.layers.opacity == b.layers.opacity && a.depth == b.depth &&
           a.spline == b.spline;
}
bool splineControls(build::Recipe& recipe) {
    if (recipe.geometry != "splineSurface" || !ImGui::CollapsingHeader("Spline surface")) {
        return false;
    }
    bool changed = false;
    auto slider = [&](const char* name, double& x, double lo, double hi) {
        ImGui::SetNextItemWidth(-87);
        changed |= ImGui::SliderScalar(name, ImGuiDataType_Double, &x, &lo, &hi, "%.3f",
                                       ImGuiSliderFlags_AlwaysClamp);
    };
    auto vec = [&](build::Vec3& v) {
        slider("X", v.x, -2, 2);
        slider("Y", v.y, -2, 2);
        slider("Z", v.z, -2, 2);
    };
    auto& axis = recipe.spline.axis;
    if (axis.empty() && ImGui::Button("Edit straight axis")) {
        axis = {{{}}, {{0, 1, 0}}};
        changed = true;
    }
    for (size_t i = 0; i < axis.size(); ++i) {
        ImGui::PushID(int(i));
        if (ImGui::TreeNode("axis", "Axis %zu", i + 1)) {
            auto& a = axis[i];
            vec(a.point);
            bool manual = bool(a.tangent);
            if (ImGui::Checkbox("Manual tangent", &manual)) {
                if (manual) {
                    a.tangent = build::hermite(axis)[i == 0 ? 0 : i - 1].derivative(i == 0 ? 0 : 1);
                } else {
                    a.tangent.reset();
                }
                changed = true;
            }
            if (a.tangent) {
                ImGui::PushID("tangent");
                vec(*a.tangent);
                ImGui::PopID();
            }
            if (i + 1 < axis.size() && axis.size() < 16 && ImGui::SmallButton("Insert after")) {
                build::AxisPoint mid{build::hermite(axis)[i].point(.5)};
                axis.insert(axis.begin() + i + 1, mid);
                changed = true;
            } else if (axis.size() > 2 && ImGui::SmallButton("Remove point")) {
                axis.erase(axis.begin() + i);
                changed = true;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    auto& keys = recipe.spline.sections;
    if (keys.size() < 24 && ImGui::Button("Add section")) {
        double at = 0, best = -1;
        for (size_t i = 0; i <= keys.size(); ++i) {
            double a = i == 0 ? 0 : keys[i - 1].at, b = i == keys.size() ? 1 : keys[i].at;
            if (b - a > best) {
                best = b - a;
                at = i == 0 ? 0 : i == keys.size() ? 1 : (a + b) * .5;
            }
        }
        keys.insert(std::ranges::lower_bound(keys, at, {}, &build::Section::at), build::Section{at});
        changed = true;
    }
    for (size_t i = 0; i < keys.size(); ++i) {
        ImGui::PushID(int(i) + 100);
        auto& k = keys[i];
        if (ImGui::TreeNode("section", "Section %zu   %.3f", i + 1, k.at)) {
            int p = int(k.profile);
            ImGui::SetNextItemWidth(-87);
            if (ImGui::Combo("Shape", &p, "Flat\0V-fold\0Concave\0Convex\0")) {
                k.profile = build::Profile(p);
                changed = true;
            }
            double lo = i ? keys[i - 1].at + .0011 : 0, hi = i + 1 < keys.size() ? keys[i + 1].at - .0011 : 1;
            if (lo < hi) {
                slider("Position", k.at, lo, hi);
            }
            slider("Left", k.left, .01, 3);
            slider("Right", k.right, .01, 3);
            slider("Curve", k.curve, -2, 2);
            slider("Fold", k.fold, -2, 2);
            slider("Twist", k.twist, -180, 180);
            slider("Lift", k.lift, -2, 2);
            slider("Edge curl", k.curl, -2, 2);
            slider("Thickness", k.thickness, 0, 1);
            if (ImGui::SmallButton("Remove section")) {
                keys.erase(keys.begin() + i);
                changed = true;
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    return changed;
}
bool lobeControls(build::Lobes& d) {
    ImGui::SetNextItemWidth(-81);
    bool changed = ImGui::SliderInt("Cuts", &d.count, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(-81);
    changed |= ImGui::SliderFloat("Cut depth", &d.depth, 0, .9f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SetNextItemWidth(-81);
    changed |= ImGui::SliderFloat("Stagger", &d.offset, -.5f, .5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    return changed;
}
bool ruffleControls(build::Ruffle& d) {
    bool changed = false;
    auto amount = [&](const char* label, float& value, float minimum, float maximum) {
        ImGui::SetNextItemWidth(-96);
        changed |= ImGui::SliderFloat(label, &value, minimum, maximum, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    };
    amount("Folds", d.folds, 0, 1);
    amount("Edge", d.edge, 0, 1);
    amount("Asymmetry", d.asymmetry, -1, 1);
    amount("Phase", d.phase, 0, 360);
    return changed;
}
bool pigmentControls(build::Recipe& recipe) {
    bool changed = false;
    auto combo = [&](const char* name, auto& field, const char* choices) {
        int index = int(field);
        ImGui::SetNextItemWidth(-89);
        if (ImGui::Combo(name, &index, choices)) {
            field = static_cast<std::remove_reference_t<decltype(field)>>(index);
            changed = true;
        }
    };
    auto slider = [&](const char* name, float& f, float min = 0, float max = 1) {
        ImGui::SetNextItemWidth(-89);
        changed |= ImGui::SliderFloat(name, &f, min, max, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    };
    if (ImGui::CollapsingHeader("Leaf anatomy")) {
        auto& a = recipe.anatomy;
        combo("Venation", a.type, "None\0Pinnate\0Parallel\0");
        if (a.type != build::Venation::None) {
            bool pinnate = a.type == build::Venation::Pinnate;
            if (pinnate && std::ranges::find(recipe.order, build::Modifier::Lobes) != recipe.order.end()) {
                ImGui::Text("Branch spacing follows %d cuts", recipe.lobes.count);
            } else {
                ImGui::SetNextItemWidth(-89);
                changed |=
                    ImGui::SliderInt("Branches", &a.branches, 1, 24, "%d", ImGuiSliderFlags_AlwaysClamp);
            }
            if (pinnate) {
                slider("Sweep", a.sweep);
            }
            slider("Curvature", a.curvature, -1);
            slider("Fold", a.fold, -.5f, .5f);
            if (ImGui::SmallButton("Add vein colour and relief") && recipe.stack.size() <= 30) {
                recipe.stack.push_back(
                    {build::Channel::Pigment, build::Mask::Veins, build::Blend::Screen, .36f, .84f});
                recipe.stack.push_back(
                    {build::Channel::Height, build::Mask::Veins, build::Blend::Replace, .48f, .9f});
                changed = true;
            }
        }
    }
    if (ImGui::CollapsingHeader("Material stack")) {
        for (size_t i = 0; i < recipe.stack.size(); ++i) {
            ImGui::PushID(int(i));
            auto& layer = recipe.stack[i];
            const char* names[] = {"Colour", "Height", "Roughness", "Thickness", "Occlusion"};
            const char* masks[] = {"Everywhere", "Edge",  "Base",  "Tip",   "Center",
                                   "Veins",      "Noise", "Folds", "Fibres"};
            bool open = ImGui::TreeNodeEx("edit", ImGuiTreeNodeFlags_None, "%zu  %s / %s", i + 1,
                                          names[int(layer.channel)], masks[int(layer.mask)]);
            if (open) {
                combo("Channel", layer.channel, "Colour\0Height\0Roughness\0Thickness\0Occlusion\0");
                combo("Mask", layer.mask,
                      "Everywhere\0Edge\0Base\0Tip\0Center\0Veins\0Noise\0Folds\0Fibres\0");
                combo("Blend", layer.blend, "Replace\0Multiply\0Screen\0Overlay\0");
                slider("Strength", layer.strength);
                if (layer.mask != build::Mask::All) {
                    slider("Reach", layer.reach, .01f);
                }
                if (layer.channel == build::Channel::Pigment) {
                    changed |= ImGui::ColorEdit3("Colour", layer.value.data(), ImGuiColorEditFlags_NoInputs);
                } else {
                    slider("Value", layer.value[0]);
                }
                ImGui::BeginDisabled(!i);
                bool up = ImGui::SmallButton("Up");
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(i + 1 == recipe.stack.size());
                bool down = ImGui::SmallButton("Down");
                ImGui::EndDisabled();
                ImGui::SameLine();
                bool remove = ImGui::SmallButton("Remove");
                ImGui::TreePop();
                if (up || down || remove) {
                    if (remove) {
                        recipe.stack.erase(recipe.stack.begin() + i);
                    } else {
                        std::swap(layer, recipe.stack[up ? i - 1 : i + 1]);
                    }
                    changed = true;
                    ImGui::PopID();
                    break;
                }
            }
            ImGui::PopID();
        }
        if (recipe.stack.size() < 32 && ImGui::Button("Add layer", {-1, 0})) {
            recipe.stack.emplace_back();
            changed = true;
        }
    }
    auto& layers = recipe.layers;
    if (!ImGui::CollapsingHeader("Pigment layers")) {
        return changed;
    }
    auto amount = [&](const char* label, float& value, float minimum = 0.f) {
        ImGui::SetNextItemWidth(-81);
        changed |= ImGui::SliderFloat(label, &value, minimum, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    };
    amount("Spot", layers.spot);
    amount("Reach", layers.reach, .05f);
    changed |= ImGui::ColorEdit3("Spot colour", layers.colour.data(), ImGuiColorEditFlags_NoInputs);
    if (recipe.anatomy.type == build::Venation::None) {
        amount("Veins", layers.veins);
    }
    amount("Opacity", layers.opacity, .05f);
    if (ImGui::SmallButton("Reset layers")) {
        layers = {};
        changed = true;
    }
    return changed;
}
Parts::Parts(SDL_GPUDevice* gpu, SDL_Renderer* screen, const std::filesystem::path& folder)
    : device(gpu), renderer(screen), assets(folder),
      maps(
          materials, tone, [this](const auto& data) { return painter->uploadMaps(data).id; },
          [this](std::uint32_t id) { painter->releaseModel({id}); }) {}
void Parts::bindMaps(prkos::paint::ModelInstance& instance, const build::Recipe& key, double pixels,
                     double sharedPixels) {
    auto binding = maps.request(key, pixels, wait, sharedPixels);
    instance.maps = {binding.maps};
    instance.mapDetail = binding.mapDetail;
    instance.transmission = binding.transmission;
    for (int i = 0; i < 3; ++i) {
        instance.tint[i] *= binding.tint[i];
    }
}
void Parts::ensureAssets() {
    if (!materials.empty()) {
        return;
    }
    auto loaded = build::loadMaterials(assets / "materials/surfaces.json");
    using Image = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
    Image src(SDL_LoadPNG((assets / "materials/ceramic/tone.png").string().c_str()), SDL_DestroySurface);
    require(bool(src));
    Image rgba(SDL_ConvertSurface(src.get(), SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    require(bool(rgba));
    tone.width = unsigned(rgba->w);
    tone.height = unsigned(rgba->h);
    tone.pixels.resize(size_t(tone.width) * tone.height);
    for (unsigned y = 0; y < tone.height; ++y) {
        auto* row = static_cast<const Uint8*>(rgba->pixels) + size_t(y) * rgba->pitch;
        for (unsigned x = 0; x < tone.width; ++x) {
            tone.pixels[size_t(y) * tone.width + x] = row[4 * x];
        }
    }
    if (device) {
        painter = std::make_unique<prkos::paint::PainterlyRenderer>(device, renderer, assets);
    }
    materials = std::move(loaded);
}
void Parts::open(const std::filesystem::path& source) {
    ensureAssets();
    recipe = build::loadRecipe(source, library, materials);
    path = source;
    camera = {};
}
void Parts::prepare(int tier) {
    if (worker.valid()) {
        if (!wait && worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            return;
        }
        auto next = worker.get();
        if (requested == recipe || !current || ImGui::IsMouseDown(0)) {
            if (painter) {
                auto a = painter->uploadModel(next.full);
                prkos::paint::ModelHandle b{};
                try {
                    b = painter->uploadModel(next.reduced);
                } catch (...) {
                    painter->releaseModel(a);
                    throw;
                }
                painter->releaseModel(full);
                painter->releaseModel(coarse);
                full = a;
                coarse = b;
            }
            cache = std::move(next);
            currentTier = requestedTier;
            current = requested;
            currentKey = build::mapRecipe(*current);
        }
    }
    if (current && currentTier == tier && painter && sameMesh(*current, recipe) && *current != recipe) {
        current = recipe;
        currentKey = build::mapRecipe(recipe);
    }
    if (current != recipe || currentTier != tier) {
        requestedTier = tier;
        requested = recipe;
        worker = std::async(std::launch::async, [this, r = requested, tier] {
            return library.prepare(r, materials, tone, tier, false);
        });
        if (wait) {
            prepare(tier);
        }
    }
}
SDL_Texture* Parts::render(int w, int h, double scale, int lod) {
    auto& texture = lod == 1 ? front : secondary;
    if (!texture || texture->w != w || texture->h != h) {
        texture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w, h));
        require(bool(texture));
    }
    auto* previous = SDL_GetRenderTarget(renderer);
    require(SDL_SetRenderTarget(renderer, texture.get()));
    try {
        SDL_SetRenderDrawColor(renderer, 27, 46, 47, 255);
        SDL_RenderClear(renderer);
        prkos::Viewport viewport{w, h, w, h};
        prkos::Camera cam{camera.centre, 1};
        cam.zoom = scale / cam.pixelsPerMeter(viewport);
        const prkos::model::JointMatrix matrix{1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0};
        prkos::paint::ModelInstance model{.model = lod == 1 ? full : coarse, .palette = {&matrix, 1}};
        bindMaps(model, currentKey, lod == 2 ? 128. : scale * current->length);
        painter->drawModels({&model, 1}, cam, viewport,
                            {.towardsSun = {-.42f, -.5f, .76f}, .ambient = .46f, .sun = sun, .rise = 0});
    } catch (...) {
        SDL_SetRenderTarget(renderer, previous);
        throw;
    }
    require(SDL_SetRenderTarget(renderer, previous));
    return texture.get();
}
void Parts::draw(float w, float h) {
    const auto start = ImGui::GetCursorScreenPos();
    auto& io = ImGui::GetIO();
    ImGui::InvisibleButton("Surface", {w, h});
    const bool compare = detail == 4 && painter;
    const bool handles = guides && !compare;
    constexpr float gap = 6;
    if (compare) {
        w = (w - 2 * gap) / 3;
    }
    const int mousePane = compare ? int(std::clamp((io.MousePos.x - start.x) / (w + gap), 0.f, 2.f)) : 0;
    ImVec2 a{start.x + mousePane * (w + gap), start.y};
    ImVec2 mid{a.x + w * .5f, a.y + h * .5f};
    const bool active = ImGui::IsItemActive(), hover = ImGui::IsItemHovered();
    const float fit = compare ? std::min(w * 1.22f, h * .78f) : std::min(w, h) * .78f;
    if (!camera.placed) {
        camera.centre = {recipe.bend * .5, -recipe.length * .5};
        camera.placed = true;
    }
    auto at = [&](build::Vec2 p) {
        return ImVec2{mid.x + float(p.x - camera.centre.x) * fit * camera.zoom,
                      mid.y - float(p.y + camera.centre.y) * fit * camera.zoom};
    };
    auto controls = [&](int i) {
        return i == 3 ? at({recipe.bend, recipe.length}) : at(build::handle(recipe, i));
    };
    if (!active) {
        dragging = -1;
    }
    if (hover && handles && ImGui::IsMouseClicked(0)) {
        for (int i = 0; i < 4; ++i) {
            if (i < 3 && recipe.geometry == "ellipsoid") {
                continue;
            }
            auto p = controls(i);
            if (std::hypot(p.x - io.MousePos.x, p.y - io.MousePos.y) < 13) {
                dragging = i;
            }
        }
    }
    if (active && dragging >= 0 && ImGui::IsMouseDragging(0)) {
        double x = camera.centre.x + (io.MousePos.x - mid.x) / (fit * camera.zoom);
        if (dragging == 3) {
            recipe.bend = std::clamp(x, -.7, .7);
            recipe.length =
                std::clamp(-camera.centre.y - (io.MousePos.y - mid.y) / (fit * camera.zoom), .1, 2.);
        } else {
            double t = dragging * .5;
            recipe.widths[dragging] = std::clamp((x - recipe.bend * t * t) / recipe.radius, .05, 1.8);
        }
    } else if (dragging < 0) {
        auto delta = active && ImGui::IsMouseDragging(0) ? io.MouseDelta : ImVec2{};
        camera.move(int(w), int(h), fit, {io.MousePos.x - a.x, io.MousePos.y - a.y},
                    hover ? io.MouseWheel : 0, {delta.x, delta.y}, .02, 12);
    }
    beginMaps();
    const double scale = camera.zoom * fit;
    const auto pixels = steps.follow(scale) * recipe.length;
    prepare(recipe.geometry == "splineSurface" ? build::splineDetail(pixels) : 80);
    shown = !painter ? 3 : detail ? detail : pixels >= 200 ? 1 : pixels >= 64 ? 2 : 3;
    auto* draw = ImGui::GetWindowDrawList();
    for (int pane = 0; pane < (compare ? 3 : 1); ++pane) {
        const int lod = compare ? pane + 1 : shown;
        a = {start.x + pane * (w + gap), start.y};
        mid = {a.x + w * .5f, a.y + h * .5f};
        const ImVec2 b{a.x + w, a.y + h};
        draw->PushClipRect(a, b, true);
        draw->AddRectFilled(a, b, IM_COL32(27, 46, 47, 255));
        if (current && lod < 3) {
            auto* output = render(int(w), int(h), scale, lod);
            draw->AddImage(ImTextureID(output), a, b);
        } else if (current) {
            for (size_t j = 0; j < cache.projected.size(); j += 3) {
                draw->PrimReserve(3, 3);
                for (size_t k = j; k < j + 3; ++k) {
                    auto& v = cache.projected[k];
                    auto c = v.colour;
                    draw->PrimVtx(at(v.point), ImGui::GetFontTexUvWhitePixel(), ImColor(c[0], c[1], c[2]));
                }
            }
        }
        if (handles) {
            if (recipe.geometry != "ellipsoid") {
                for (int i = 0; i < 2; ++i) {
                    draw->AddLine(controls(i), controls(i + 1), IM_COL32(200, 241, 191, 145), 1.5f);
                }
            }
            for (int i = 0; i < 4; ++i) {
                if (i < 3 && recipe.geometry == "ellipsoid") {
                    continue;
                }
                auto p = controls(i);
                const auto hot = hover && std::hypot(p.x - io.MousePos.x, p.y - io.MousePos.y) < 13;
                draw->AddCircleFilled(p, hot ? 10 : 8, ink);
                draw->AddCircleFilled(p, hot ? 7 : 5, i == 3 ? IM_COL32(255, 195, 100, 255) : mint);
            }
        }
        const auto count = lod == 1   ? cache.full.triangleCount()
                           : lod == 2 ? cache.reduced.triangleCount()
                                      : cache.projected.size() / 3;
        const auto* label = lod == 1 ? "Full 3D" : lod == 2 ? "Reduced 3D" : "Projected 2D";
        char line[160];
        if (compare) {
            std::snprintf(line, sizeof(line), "%s    /    %zu tri", label, count);
        } else {
            std::snprintf(line, sizeof(line), "%s    /    %s    /    %zu triangles    /    %.1f px/m%s",
                          recipe.geometry.c_str(), label, count, scale,
                          current != recipe ? "    /    Preparing" : "");
        }
        draw->AddRectFilled({a.x + 12, a.y + 12}, {a.x + 36 + ImGui::CalcTextSize(line).x, a.y + 44}, ink, 5);
        draw->AddText({a.x + 24, a.y + 20}, white, line);
        if (handles) {
            draw->AddText({a.x + 24, b.y - 32}, mint,
                          recipe.geometry == "ellipsoid"
                              ? "Gold handle adjusts bend and length"
                              : "Green handles adjust width    /    Gold handle adjusts bend and length");
        }
        if (compare) {
            std::snprintf(line, sizeof(line), "%.1f px/m    /    %s", scale,
                          lod == 3 ? "Baked colour" : "Live lighting");
            draw->AddText({a.x + 20, b.y - 32}, mint, line);
        }
        draw->PopClipRect();
    }
}
} // namespace nursery
