/// @file
/// @brief Private, world-scoped state used only by Runtime and its panel builders.
#pragma once
#include "atlas/gpuFeed.hpp"
#include "atlas/recorder.hpp"
#include "atlas/runtime.hpp"
#ifdef PRKOS_ATLAS_BRIDGE
#include "atlas/bridge.hpp"
#endif
#include "atlas/preview.hpp"
#include "prkos/platform/sdl.hpp"
#include "prkos/render/aetherGpu.hpp"
#include "toolkit/fileDialog.hpp"
#include "toolkit/uiContext.hpp"
#include <cstddef>
#include <future>
#include <imgui.h>
#include <map>

namespace atlas {
using F = Field;
struct Change {
    Id frame;
    prkos::sokrat::QualityDecision quality;
};
/// The game owns a single ImGui context. Restore its allocator after the backend and fonts are gone.
class AllocationMeter {
    ImGuiMemAllocFunc allocate{};
    ImGuiMemFreeFunc release{};
    void* previous{};
    struct alignas(std::max_align_t) Block {
        size_t bytes;
    };

public:
    size_t bytes{}, peak{};
    unsigned calls{};
    void start() {
        if (allocate || ImGui::GetCurrentContext()) {
            return;
        }
        ImGui::GetAllocatorFunctions(&allocate, &release, &previous);
        ImGui::SetAllocatorFunctions(
            [](size_t size, void* data) -> void* {
                auto& meter = *static_cast<AllocationMeter*>(data);
                auto* block = static_cast<Block*>(meter.allocate(size + sizeof(Block), meter.previous));
                if (!block) {
                    return nullptr;
                }
                block->bytes = size;
                meter.bytes += size;
                meter.peak = std::max(meter.bytes, meter.peak);
                ++meter.calls;
                return block + 1;
            },
            [](void* ptr, void* data) {
                if (!ptr) {
                    return;
                }
                auto& meter = *static_cast<AllocationMeter*>(data);
                auto* block = static_cast<Block*>(ptr) - 1;
                meter.bytes -= block->bytes;
                meter.release(block, meter.previous);
            },
            this);
    }
    ~AllocationMeter() {
        if (allocate) {
            ImGui::SetAllocatorFunctions(allocate, release, previous);
        }
    }
};
struct Runtime::State {
    SDL_Window* window;
    SDL_Renderer* renderer;
    std::filesystem::path assets;
    struct LevelDialog {
        std::string current, error;
        std::vector<std::string> examples;
        char path[4096]{};
        toolkit::PathPicker picker;
        std::filesystem::path request;
        bool open{}, shown{};
    } level;
    void levelDialog();
    double target;
    Controls controls;
    AllocationMeter memory;
    std::string ini;
    std::optional<std::string> recordingTitle;
    void updateTitle(bool recording);
    ~State();
    std::unique_ptr<toolkit::UiContext> context;
    float dpi{};
    bool left{}, right{}, bottom{}, hud{}, layout{}, frozen{}, step{}, shutdown{};
    GpuFeed* gpu{};
    Id gpuFrame{}, missing{};
    double gpuMs{};
    void pollGpu();
    Id deepEnd{}, beginNs{}, presentNs{}, aggregateNs{}, snapshotNs{};
    Frame frame;
    Recorder recorder;
    Ring<Frame, 3600> frozenFrames;
    bool heldChart{}, systems{};
#ifdef PRKOS_ATLAS_BRIDGE
    std::unique_ptr<Bridge> bridge;
#endif
    void adapters();

    Scene snapshot{};
    Ring<Change, 128> changes;
    std::optional<Frame> selected;
    std::array<float, 240> sorted{};
    double p50{}, p95{}, p99{}, dt{};
    bool worldClick{}, showBounds = true;
    prkos::WorldPoint click{};
    char console[128]{};
    const char* message = "Ready";
    enum class Placement { None, Emitter, Wall, Light };
    Placement placement{};
    int lightSlot{};
    bool scenario{};
    Id ageNs{};
    int definition{}, seed = 42, loopLimit = 8, scenarioStep{};
    float loopSeconds = 1.5f;
    char filter[64]{};
    std::unique_ptr<Preview> effects;
    std::map<std::string, prkos::platform::SdlOwner<SDL_Texture, SDL_DestroyTexture>, std::less<>> textures;
    prkos::Camera original{};
    bool reference{}, inspectWorld{}, mask{};
    paint::ViewInspection liveView{}, heldView{};
    std::optional<paint::ViewInspection::Model> picked;
    prkos::platform::SdlOwner<SDL_Texture, SDL_DestroyTexture> densityTexture;
    std::unique_ptr<prkos::render::AetherGpu> lightingGpu;
    std::future<std::unique_ptr<prkos::render::AetherGpu>> warming;
    bool prepareLighting(bool wait = false);
    fx::FrameProducts optical;
    std::string lightingError;
    bool local{}, reused{}, pixelShadows{}, transferRan{};
    std::uint64_t residentBytes{};
    void drawFog(const fx::FrameProducts& products);
    void qualityPanel();
    void inspector();
    void pickModel();

    prkos::WorldPoint referenceHalf{};
    void loadEffects();
    void compose(const Scene& scene, std::optional<prkos::collision::SolidQuery> solid);
    void debugDraw(const Scene& scene);
    void emitters();
    void environment();
    void setLight(int index, PointLight light);
    void trace();
    void spawn(prkos::WorldPoint at);
    void exercise(Id tick);
    void particleStats();
    struct Stress {
        std::unique_ptr<Preview> saved;
        StressPlan plan;
        int stage{}, peak{}, denied{}, groups{};
        double elapsed{}, worst{}, firstLimit = -1;
        Id started{};
        const char* result = "Ready";
        bool automatic{};
        prkos::WorldPoint origin{};
    } stress;
    std::vector<int> stressCopies;
    bool requestStress{};
    void stressPanel();
    Status startStress(bool automatic);
    void advanceStress();
    void stopStress(const char* why);

    int overrides() const {
        return controls.overrides() + (effects ? effects->overrides() : 0);
    }
    bool previewing() const {
        return effects && effects->any();
    }

    State(Runtime& runtime);
    bool visible() const {
        return left || right || bottom;
    }
    bool indicator() const {
        return overrides() || deepEnd || previewing() || stress.saved;
    }
    Status apply(const Command& cmd);
    void send(Field field, double value = 0, int index = 0, Handle handle = {});
    void toggle(const char* label, Field field);
    void open(bool yes);
    void ui(const Scene& scene);
    void sokrat();
    void aether();
    void profiler();
    void settings();
    void chart();
};
} // namespace atlas
