#include "toolkit/uiContext.hpp"

#include "prkos/platform/sdl.hpp"

#include <backends/imgui_impl_sdl3.h>
#include <backends/imgui_impl_sdlrenderer3.h>
#include <imgui.h>

#include <filesystem>
#include <stdexcept>
#include <string>

namespace toolkit {
using prkos::platform::checkSdl;

UiContext::UiContext(SDL_Window* window, SDL_Renderer* target, const UiOptions& options) : renderer(target) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    if (options.keyboardNavigation) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    }
    io.IniFilename = nullptr;
    if (!ImGui_ImplSDL3_InitForSDLRenderer(window, target)) {
        ImGui::DestroyContext();
        throw std::runtime_error("Initialize Dear ImGui SDL input");
    }
    if (!ImGui_ImplSDLRenderer3_Init(target)) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
        throw std::runtime_error("Initialize Dear ImGui SDL composition");
    }
}

UiContext::~UiContext() {
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}

void UiContext::begin(float density, float displayScale) {
    const auto factor = displayScale / density;
    if (fontDensity != density || logicalScale != factor) {
        fontDensity = density;
        logicalScale = factor;
        auto& io = ImGui::GetIO();
        ImGui_ImplSDLRenderer3_DestroyFontsTexture();
        io.Fonts->Clear();
        // Rasterize in drawable pixels while widget measurements remain logical window units.
        static constexpr ImWchar ranges[] = {0x20, 0x017f, 0x2000, 0x206f, 0};
        const auto font =
            (std::filesystem::path(SDL_GetBasePath()) / "assets/fonts/Roboto-Medium.ttf").string();
        if (!std::filesystem::is_regular_file(font)) {
            throw std::runtime_error("Missing interface font: " + font);
        }
        auto* body = io.Fonts->AddFontFromFileTTF(font.c_str(), 16 * displayScale, nullptr, ranges);
        titleFont = io.Fonts->AddFontFromFileTTF(font.c_str(), 21 * displayScale, nullptr, ranges);
        if (!body || !titleFont) {
            throw std::runtime_error("Load the interface font " + font);
        }
        io.FontDefault = body;
        io.FontGlobalScale = 1 / density;
        auto& style = ImGui::GetStyle();
        style = ImGuiStyle{};
        style.WindowPadding = {12, 10};
        style.FramePadding = {9, 5};
        style.ItemSpacing = {7, 6};
        style.WindowRounding = 0;
        style.ChildRounding = 0;
        style.FrameRounding = 4;
        style.PopupRounding = 5;
        style.WindowBorderSize = 0;
        style.ChildBorderSize = 0;
        style.ScrollbarSize = 10;
        style.Colors[ImGuiCol_WindowBg] = {.085f, .105f, .115f, 1};
        style.Colors[ImGuiCol_ChildBg] = {.103f, .125f, .136f, 1};
        style.Colors[ImGuiCol_PopupBg] = {.13f, .15f, .16f, 1};
        style.Colors[ImGuiCol_FrameBg] = {.16f, .19f, .20f, 1};
        style.Colors[ImGuiCol_FrameBgHovered] = style.Colors[ImGuiCol_ButtonHovered] = {.24f, .30f, .30f, 1};
        style.Colors[ImGuiCol_Button] = {.16f, .20f, .21f, 1};
        style.Colors[ImGuiCol_ButtonActive] = style.Colors[ImGuiCol_HeaderActive] = {.24f, .38f, .36f, 1};
        style.Colors[ImGuiCol_Header] = style.Colors[ImGuiCol_HeaderHovered] = {.22f, .32f, .31f, 1};
        style.Colors[ImGuiCol_Tab] = {.16f, .20f, .21f, 1};
        style.Colors[ImGuiCol_TabSelected] = {.23f, .32f, .31f, 1};
        style.Colors[ImGuiCol_TabHovered] = {.27f, .37f, .35f, 1};
        style.Colors[ImGuiCol_TabSelectedOverline] = {.91f, .70f, .36f, 1};
        style.Colors[ImGuiCol_Text] = {.91f, .93f, .90f, 1};
        style.Colors[ImGuiCol_TextDisabled] = {.62f, .70f, .69f, 1};
        style.Colors[ImGuiCol_CheckMark] = style.Colors[ImGuiCol_NavCursor] = {.91f, .70f, .36f, 1};
        style.ScaleAllSizes(factor);
    }
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

void UiContext::finish() {
    ImGui::Render();
    // The SDL backend submits positions in logical window units. SDL applies drawable
    // density to geometry and scissors together. Scene targets use physical pixels.
    const auto density = ImGui::GetDrawData()->FramebufferScale;
    checkSdl(SDL_SetRenderScale(renderer, density.x, density.y), "Set interface pixel density");
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Restore drawable pixel coordinates");
}

void UiContext::process(const SDL_Event& event) {
    ImGui_ImplSDL3_ProcessEvent(&event);
    if (event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        ImGui::SetNavCursorVisible(false);
    }
}

} // namespace toolkit
