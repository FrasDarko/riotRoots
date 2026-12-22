// Fixed 100 m support. Separate CPU recording from wall time through GPU completion.
#include "prkos/platform/graphicsDevice.hpp"
#include "prkos/platform/window.hpp"
#include "prkos/render/field.hpp"
#include "prkos/sokrat/samples.hpp"
#include <iostream>

namespace {
namespace veg = prkos::vegetation;
using namespace prkos::platform;
void measure(GraphicsDevice& device, prkos::paint::FieldRenderer& pass, const veg::Field& field, double scale,
             veg::Grass mode, const char* name, bool growing) {
    veg::View view;
    view.width = 1920;
    view.height = 1080;
    view.scale = scale;
    view.soil = false;
    view.grass = mode;
    view.grassEnabled = mode != veg::Grass::Automatic;
    prkos::sokrat::Samples cpu(600), total(600);
    size_t maxUniforms = 0, maxTriangles = 0, maxDraws = 0;
    for (int i = 0; i < 720; ++i) {
        double progress = std::max(0, i - 120) / 599.;
        view.frame.seconds = i / 60.;
        view.frame.growth = growing ? progress : 1.;
        view.frame.wind = .8;
        view.contacts[0] = {{100 * progress, 0}, 1.6, .65};
        if (scale > 20) {
            view.centre.x = 10 + 80 * progress;
        }
        auto start = SDL_GetTicksNS();
        pass.draw(field, view);
        auto submitted = SDL_GetTicksNS();
        checkSdl(SDL_WaitForGPUIdle(device.gpu()), "Wait for grass draw");
        auto done = SDL_GetTicksNS();
        if (i >= 120) {
            cpu.add((submitted - start) * 1e-6);
            total.add((done - start) * 1e-6);
            maxUniforms = std::max(maxUniforms, pass.stats().uniformBytes);
            maxTriangles = std::max(maxTriangles, pass.stats().triangles);
            maxDraws = std::max(maxDraws, pass.stats().draws);
        }
    }
    std::cout << name << " " << (growing ? "growth" : "adult") << " " << scale << " px/m, calls " << maxDraws
              << ", triangles " << maxTriangles << ", uniform bytes " << maxUniforms
              << ", CPU submission p50 " << cpu.percentile(.5) << ", through GPU idle p50 "
              << total.percentile(.5) << ", p95 " << total.percentile(.95) << ", p99 "
              << total.percentile(.99) << ", max " << total.largest() << " ms\n";
}
} // namespace
int main() {
    try {
        VideoSession video;
        Window window({.title = "Nursery grass probe", .width = 1920, .height = 1080, .hidden = true});
        GraphicsDevice device(window.handle());
        if (!device.gpu()) {
            throw std::runtime_error("Hardware GPU required for grass measurements");
        }
        prkos::paint::FieldRenderer pass(device.gpu(), device.renderer(), assetRoot());
        veg::Library library;
        auto field = veg::plantField(library, veg::meadow(true));
        pass.upload(library, field);
        std::cout << "100 m, " << field.sourceCount << " blades, 1920x1080, no soil or shadows, static bytes "
                  << pass.stats().staticBytes << ", 120 warm-up + 600 measured frames per run\n";
        for (double scale : {19.2, 140., 320.}) {
            for (bool growing : {false, true}) {
                if (growing && scale > 20) {
                    continue;
                }
                measure(device, pass, field, scale, veg::Grass::Automatic, "clear", growing);
                measure(device, pass, field, scale, veg::Grass::Blades, "blades", growing);
                measure(device, pass, field, scale, veg::Grass::Tufts, "tufts", growing);
                measure(device, pass, field, scale, veg::Grass::Strip, "strip", growing);
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
