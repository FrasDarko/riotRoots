#include "game/loadingScreen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <system_error>

namespace seedAndSprocket {
namespace {
using prkos::platform::checkSdl;

/// The file of a level's durations: named by the level and a digest of its whole path.
std::filesystem::path memoryOf(const std::filesystem::path& level) {
    const std::unique_ptr<char, decltype(&SDL_free)> folder(SDL_GetPrefPath("Prkos", "Seed & Sprocket"),
                                                            SDL_free);
    if (!folder) {
        return {};
    }
    std::error_code failed;
    const auto whole = std::filesystem::absolute(level, failed).lexically_normal().generic_string();
    std::uint64_t digest = 0xcbf29ce484222325u;
    for (const char c : whole) {
        digest = (digest ^ std::uint8_t(c)) * 0x100000001b3u;
    }
    char name[32];
    std::snprintf(name, sizeof name, "-%016llx.txt", static_cast<unsigned long long>(digest));
    return std::filesystem::path(folder.get()) / "loading" / (level.stem().string() + name);
}

std::optional<LoadProgress::Durations> recall(const std::filesystem::path& file) {
    if (file.empty()) {
        return {};
    }
    std::ifstream in(file);
    LoadProgress::Durations durations{};
    for (double& seconds : durations) {
        if (!(in >> seconds) || !(seconds >= 0 && seconds < 600)) {
            return {}; // missing, or of another version
        }
    }
    return durations;
}

void write(SDL_Renderer* renderer, float x, float y, float scale, const char* text) {
    checkSdl(SDL_SetRenderScale(renderer, scale, scale), "Scale the loading text");
    checkSdl(SDL_RenderDebugText(renderer, x / scale, y / scale, text), "Write the loading text");
    checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Scale back");
}
} // namespace

LoadingScreen::LoadingScreen(prkos::platform::Window& display, prkos::platform::GraphicsDevice& device,
                             const std::filesystem::path& levelFile, bool remembers)
    : window(display), graphics(device), level(levelFile.stem().string()),
      memory(remembers ? memoryOf(levelFile) : std::filesystem::path{}), progress(recall(memory)) {
    progress.begin(LoadStage::Terrain, now());
    draw();
}

double LoadingScreen::now() {
    return static_cast<double>(SDL_GetTicksNS()) * 1e-9;
}

bool LoadingScreen::update() {
    if (const int stage = announced; stage != taken) {
        taken = stage;
        progress.begin(LoadStage(stage), now());
    }
    if (const int count = rooms; count >= 0) {
        progress.rooms(std::size_t(count));
    }
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
            (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
            return false;
        }
    }
    draw();
    return true;
}

void LoadingScreen::begin(LoadStage stage) {
    progress.begin(stage, now());
    SDL_PumpEvents(); // the window answers between two stages; the events stay for the game
    draw();
}

void LoadingScreen::report(double share) {
    progress.report(share);
    draw();
}

void LoadingScreen::finish() {
    progress.finish(now());
    std::string text;
    double all = 0;
    for (std::size_t i = 0; i < loadStages; ++i) {
        char part[64];
        std::snprintf(part, sizeof part, "%s%s %.2f", i ? ", " : "", LoadProgress::name(LoadStage(i)),
                      progress.durations()[i]);
        text += part;
        all += progress.durations()[i];
    }
    SDL_Log("Loaded in %.2f s: %s", all, text.c_str());
    if (!memory.empty()) {
        // Only the next loading's estimate depends on it, so a folder that cannot be written is no error.
        std::error_code failed;
        std::filesystem::create_directories(memory.parent_path(), failed);
        std::ofstream out(memory);
        for (const double seconds : progress.durations()) {
            out << seconds << '\n';
        }
    }
}

void LoadingScreen::draw() {
    if (window.minimized()) {
        return;
    }
    const prkos::Viewport view = window.viewport();
    if (!prkos::platform::drawable(view)) {
        return;
    }
    SDL_Renderer* renderer = graphics.renderer();
    const float width = float(view.pixelWidth), height = float(view.pixelHeight);
    // Whole multiples of the 8-pixel font, larger in a larger window.
    const float scale = std::max(1.f, std::floor(height / 360));
    constexpr float glyph = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
    const float barWidth = std::floor(width * .6f), barHeight = 10 * scale;
    const float left = std::floor((width - barWidth) / 2), top = std::floor(height * .55f);

    const double at = now(), share = progress.share(at);
    checkSdl(SDL_SetRenderDrawColor(renderer, 18, 27, 33, 255), "Set background colour");
    checkSdl(SDL_RenderClear(renderer), "Clear frame");
    const SDL_FRect frame{left - scale, top - scale, barWidth + 2 * scale, barHeight + 2 * scale};
    const SDL_FRect empty{left, top, barWidth, barHeight};
    const SDL_FRect done{left, top, std::floor(barWidth * float(share)), barHeight};
    checkSdl(SDL_SetRenderDrawColor(renderer, 92, 110, 118, 255), "Colour the bar's frame");
    checkSdl(SDL_RenderFillRect(renderer, &frame), "Draw the bar's frame");
    checkSdl(SDL_SetRenderDrawColor(renderer, 30, 42, 50, 255), "Colour the empty bar");
    checkSdl(SDL_RenderFillRect(renderer, &empty), "Draw the empty bar");
    checkSdl(SDL_SetRenderDrawColor(renderer, 240, 186, 84, 255), "Colour the bar");
    checkSdl(SDL_RenderFillRect(renderer, &done), "Draw the bar");

    checkSdl(SDL_SetRenderDrawColor(renderer, 235, 240, 235, 255), "Colour the loading text");
    write(renderer, left, top - (glyph + 6) * scale * 2, scale * 2, level.c_str());
    char text[96];
    std::snprintf(text, sizeof text, "%zu/%zu  %s", std::size_t(progress.stage()) + 1, loadStages,
                  LoadProgress::name(progress.stage()));
    const float below = top + barHeight + 6 * scale;
    write(renderer, left, below, scale, text);
    if (const auto seconds = progress.secondsLeft(at)) {
        std::snprintf(text, sizeof text, "%.0f %%   about %.0f s left", std::floor(share * 100),
                      std::max(1., std::ceil(*seconds)));
    } else {
        std::snprintf(text, sizeof text, "%.0f %%", std::floor(share * 100));
    }
    write(renderer, left + barWidth - float(std::char_traits<char>::length(text)) * glyph * scale, below,
          scale, text);
    checkSdl(SDL_RenderPresent(renderer), "Present frame");
}
} // namespace seedAndSprocket
