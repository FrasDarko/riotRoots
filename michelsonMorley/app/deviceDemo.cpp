// Scripted checks of the graphics device events (13.1): SDL sends them when the driver resets or loses the
// device, which cannot be caused on purpose, so these demos push the same events themselves. They check the
// window's handling of an event, not a driver's behaviour.
#include "app/demo.hpp"

#include "app/workbench.hpp"
#include "studio/effectModel.hpp"

#include <SDL3/SDL_events.h>

namespace michelsonMorley {
namespace {
/// `device-reset`: furnace-burst paused at the flash; a device reset; the same picture again, made from the
/// kept picture without a replay. `device-lost`: the same flash with `power` changed (a modified document);
/// the device is lost; the window stops drawing and writes the document as a recovery draft.
class DeviceDemo final : public Demo {
public:
    enum class Mode { Reset, Lost };
    DeviceDemo(const Options& options, Mode shown) : target(options.step.value_or(9)), mode(shown) {}

    void frame(Workbench& bench) override {
        ++frames;
        Preview& preview = bench.preview();
        Document* doc = bench.store().find(document);
        switch (stage) {
        case Stage::Open:
            document = bench.open("effects/furnace-burst.json");
            bench.showWorkspace("Effect");
            stage = Stage::Loaded;
            break;
        case Stage::Loaded:
            if (doc && doc->active()) {
                preview.solo(doc->stableId());
                preview.clock().pause();
                preview.clock().seekStep(target);
                stage = Stage::AtFlash;
            }
            break;
        case Stage::AtFlash:
            if (preview.settled() && preview.result() && preview.result()->frame &&
                preview.result()->frame->step == target) {
                if (mode == Mode::Lost) {
                    if (const JsonText* json = doc->json()) {
                        for (const ArtistParameter& p : artistParameters(json->value())) {
                            if (p.name == "power") {
                                doc->setValue(p.pointer + "/default", 2.5, "Set power");
                            }
                        }
                    }
                }
                push(mode == Mode::Reset ? SDL_EVENT_RENDER_DEVICE_RESET : SDL_EVENT_RENDER_DEVICE_LOST);
                waitFrom = frames;
                stage = Stage::Pushed;
            }
            break;
        case Stage::Pushed:
            if (frames > waitFrom + 3 && preview.settled()) {
                stage = Stage::Done;
            }
            break;
        case Stage::Done:
            break;
        }
    }
    bool done() const override {
        return stage == Stage::Done;
    }

private:
    enum class Stage { Open, Loaded, AtFlash, Pushed, Done };

    static void push(SDL_EventType type) {
        SDL_Event event{};
        event.type = type;
        event.render.timestamp = SDL_GetTicksNS();
        SDL_PushEvent(&event);
    }

    std::int64_t target;
    Mode mode;
    Stage stage = Stage::Open;
    DocumentId document = 0;
    std::uint64_t frames = 0, waitFrom = 0;
};
} // namespace

std::unique_ptr<Demo> makeDeviceDemo(std::string_view name, const Options& options) {
    if (name == "device-reset") {
        return std::make_unique<DeviceDemo>(options, DeviceDemo::Mode::Reset);
    }
    if (name == "device-lost") {
        return std::make_unique<DeviceDemo>(options, DeviceDemo::Mode::Lost);
    }
    return nullptr;
}

std::vector<std::string> deviceDemoNames() {
    return {"device-reset", "device-lost"};
}
} // namespace michelsonMorley
