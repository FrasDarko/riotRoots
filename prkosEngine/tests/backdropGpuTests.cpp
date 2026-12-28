// A backdrop drawn on the GPU against the same pass on the CPU (prkos::aether::renderBackdrop), at three
// hours, with and without a moon, and a second backdrop taking the place of the first.
//
//     backdrop_gpu_tests <staged assets>          exit code 77 without a GPU device
#include "prkos/render/backdrop.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>

namespace {
using namespace prkos::aether;
constexpr int width = 320, height = 180;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message + ": " + SDL_GetError());
    }
}
double difference(SDL_Renderer* renderer, prkos::render::BackdropRenderer& sky,
                  const BackdropDefinition& backdrop, const std::vector<prkos::backdrops::Picture>& pictures,
                  const BackdropView& view) {
    require(sky.draw(view, height), "nothing was drawn");
    SDL_Surface* read = SDL_RenderReadPixels(renderer, nullptr);
    require(read, "read the picture");
    const Grid<Rgb> wanted =
        renderBackdrop(backdrop, placeBackdrop(backdrop, view, height), pictures, {width, height});
    double sum = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            float r{}, g{}, b{}, a{};
            SDL_ReadSurfacePixelFloat(read, x, y, &r, &g, &b, &a);
            const Rgb& c = wanted.at(x, y);
            sum += std::abs(r - c.r) + std::abs(g - c.g) + std::abs(b - c.b);
        }
    }
    SDL_DestroySurface(read);
    return sum / (3. * width * height);
}
void run(SDL_GPUDevice* device, const std::filesystem::path& assets) {
    std::ifstream in(assets / "backdrops" / "default.json", std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    BackdropFile file = parseBackdrop(text.str());
    require(file.backdrop.has_value(), file.problems.empty() ? "" : file.problems.front().text());
    // Pictures no finer than the view: the CPU reads them without mips.
    for (BackdropLayer& layer : file.backdrop->layers) {
        layer.picture.width = std::max(16, layer.picture.width * 160 / 1024);
        layer.picture.height = std::max(16, layer.picture.height * 160 / 1024);
        layer.height = std::max(layer.height, layer.sun ? 0. : double(layer.picture.height) / height);
    }
    const auto pictures = paintBackdrop(*file.backdrop);

    SDL_Renderer* renderer = SDL_CreateGPURenderer(device, nullptr);
    require(renderer, "create a renderer");
    SDL_Texture* target =
        SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, width, height);
    require(target && SDL_SetRenderTarget(renderer, target), "create a target");
    {
        prkos::render::BackdropRenderer sky(device, renderer, assets / "shaders");
        require(!sky.draw({}, height), "something was drawn before a backdrop was shown");
        sky.show(*file.backdrop);
        sky.finish();
        BackdropView view{.centre = {37, -4}, .heightM = 7, .aspect = double(width) / height, .seconds = 9};
        view.sunX = .3;
        view.sunY = .3;
        const std::array<std::array<double, 3>, 3> hours{{{1, 0, 1}, {.5, 1, 1}, {0, 0, 0}}};
        for (const auto& [day, twilight, sun] : hours) {
            view.day = day;
            view.twilight = twilight;
            view.sunShown = sun;
            const double off = difference(renderer, sky, *file.backdrop, pictures, view);
            std::cout << "day " << day << ": " << off * 255 << " of 255 apart on average\n";
            require(off * 255 < 1, "the GPU's backdrop is not the CPU's");
        }
        view.moon = true;
        view.sunShown = 1;
        view.sunColour = {.62F, .76F, 1};
        require(difference(renderer, sky, *file.backdrop, pictures, view) * 255 < 1,
                "the GPU's moonlit backdrop is not the CPU's");
        // Another file while playing: new colours at once, a new picture once it is painted.
        BackdropDefinition other = *file.backdrop;
        other.layers.front().picture.seed += 1;
        other.zenith.night = {.4F, 0, 0};
        sky.show(other);
        sky.finish();
        require(difference(renderer, sky, other, paintBackdrop(other), view) * 255 < 1,
                "the second backdrop is not shown");
    }
    SDL_DestroyTexture(target);
    SDL_DestroyRenderer(renderer);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2 || !SDL_Init(SDL_INIT_VIDEO)) {
        std::cerr << "backdrop_gpu_tests <staged assets>: " << SDL_GetError() << '\n';
        return 77;
    }
    int result = 0;
    if (SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr)) {
        try {
            run(device, argv[1]);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            result = 1;
        }
        SDL_DestroyGPUDevice(device);
    } else {
        std::cerr << "skipped, no GPU device: " << SDL_GetError() << '\n';
        result = 77;
    }
    SDL_Quit();
    return result;
}
