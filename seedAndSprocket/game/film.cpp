#include "game/film.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace seedAndSprocket {
using prkos::platform::checkSdl;

Film loadFilm(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) {
        throw std::runtime_error("cannot read the film " + path.string());
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(in);
        const auto point = [](const nlohmann::json& p) {
            return prkos::WorldPoint{p.at(0).get<double>(), p.at(1).get<double>()};
        };
        Film film;
        for (const auto& key : j.value("keys", nlohmann::json::array())) {
            film.keys.push_back({key.at("key"), key.at("at"), key.value("for", .05)});
        }
        if (j.contains("spawn")) {
            film.spawn = point(j["spawn"]);
        }
        if (j.contains("focus")) {
            film.focus = point(j["focus"]);
        }
        for (const auto& enemy : j.value("enemies", nlohmann::json::array())) {
            film.enemies.push_back(point(enemy));
        }
        if (j.contains("climb")) {
            const auto& climb = j["climb"];
            film.climb = {climb.at("from"), climb.at("to"), climb.value("walls", 2), climb.value("first", 1)};
        }
        film.widthM = j.value("widthM", film.widthM);
        film.columns = std::max(1, j.value("columns", film.columns));
        film.cellWidth = j.value("cellWidth", film.cellWidth);
        film.cellHeight = j.value("cellHeight", film.cellHeight);
        film.crawlers = j.value("crawlers", film.crawlers);
        film.ways = j.value("ways", film.ways);
        film.path = j.value("path", film.path);
        film.silhouette = j.value("silhouette", film.silhouette);
        film.above = j.value("above", film.above);
        film.drivesCrawler = j.value("drivesCrawler", film.drivesCrawler);
        film.look = j.value("look", film.look);
        if (film.look != "layered" && film.look != "earlier") {
            throw std::runtime_error("look is \"layered\" or \"earlier\"");
        }
        if (j.contains("steps")) {
            film.steps = j["steps"].get<std::vector<int>>();
        } else {
            const double from = j.value("from", 0.), to = j.value("to", from);
            const int pictures = j.value("pictures", 12);
            for (int i = 0; i < pictures; ++i) {
                const double at = pictures > 1 ? from + (to - from) * i / (pictures - 1) : to;
                film.steps.push_back(int(std::lround(at * 120)));
            }
        }
        std::ranges::sort(film.steps);
        if (film.steps.empty() || film.steps.front() < 0 || film.cellWidth < 16 || film.cellHeight < 16) {
            throw std::runtime_error("it has no pictures to take");
        }
        return film;
    } catch (const std::exception& error) {
        throw std::runtime_error("the film " + path.string() + ": " + error.what());
    }
}

FilmSheet::FilmSheet(const Film& film)
    : columns_(std::min(film.columns, int(film.steps.size()))), cellWidth_(film.cellWidth),
      cellHeight_(film.cellHeight) {
    const int rows = (int(film.steps.size()) + columns_ - 1) / columns_;
    sheet_.reset(SDL_CreateSurface(columns_ * cellWidth_, rows * cellHeight_, SDL_PIXELFORMAT_RGBA32));
    checkSdl(sheet_ != nullptr, "Create the film's sheet");
    checkSdl(SDL_FillSurfaceRect(sheet_.get(), nullptr, SDL_MapSurfaceRGBA(sheet_.get(), 8, 18, 38, 255)),
             "Clear the film's sheet");
}

void FilmSheet::add(SDL_Surface* picture) {
    const SDL_Rect cell{next_ % columns_ * cellWidth_ + 1, next_ / columns_ * cellHeight_ + 1, cellWidth_ - 2,
                        cellHeight_ - 2};
    checkSdl(SDL_SetSurfaceBlendMode(picture, SDL_BLENDMODE_NONE), "Lay out a picture");
    checkSdl(SDL_BlitSurfaceScaled(picture, nullptr, sheet_.get(), &cell, SDL_SCALEMODE_LINEAR),
             "Lay out a picture");
    ++next_;
}

prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> FilmSheet::blackened(SDL_Surface* picture,
                                                                                SDL_Color ground) {
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> out(
        SDL_ConvertSurface(picture, SDL_PIXELFORMAT_RGBA32));
    checkSdl(out != nullptr, "Convert a picture");
    for (int y = 0; y < out->h; ++y) {
        auto* row = static_cast<Uint8*>(out->pixels) + std::ptrdiff_t(y) * out->pitch;
        for (int x = 0; x < out->w; ++x, row += 4) {
            const int apart =
                std::abs(row[0] - ground.r) + std::abs(row[1] - ground.g) + std::abs(row[2] - ground.b);
            // The edge of the figure is a mixture of it and the ground: keep it as soft.
            const Uint8 light = Uint8(std::clamp(236 - apart * 236 / 160, 0, 236));
            row[0] = row[1] = row[2] = light;
            row[3] = 255;
        }
    }
    return out;
}

void FilmSheet::save(const std::filesystem::path& path) const {
    checkSdl(SDL_SavePNG(sheet_.get(), path.string().c_str()), "Save the film");
}
} // namespace seedAndSprocket
