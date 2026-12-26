// Game's film mode: play by a film's keys at a fixed 120 steps a second, photograph the steps it names.
#include "enemies/pollenOrb.hpp"
#include "game/game.hpp"

#include <array>
#include <cmath>
#include <map>

namespace seedAndSprocket {
using prkos::platform::checkSdl;
namespace {
constexpr SDL_Color silhouetteGround{255, 0, 255, 255};

struct FlownWay {
    std::vector<prkos::math::Vec2> places;
    std::vector<prkos::math::Vec2> bounces;
};

/// The ways enemies have flown, over the picture: a line each, a ring where it came back from the level.
void drawWays(SDL_Renderer* renderer, const prkos::Camera& view, const prkos::Viewport& viewport,
              const arena::LevelArena& level, const std::map<std::uint32_t, std::vector<FlownWay>>& ways) {
    constexpr std::array<SDL_Color, 5> colours{{{255, 122, 31, 255},
                                                {90, 220, 255, 255},
                                                {255, 230, 90, 255},
                                                {190, 255, 140, 255},
                                                {255, 140, 220, 255}}};
    const auto at = [&](prkos::math::Vec2 p) {
        const auto pixel = view.project(level.toMetres(p), viewport);
        return SDL_FPoint{float(pixel.x), float(pixel.y)};
    };
    for (const auto& [enemy, flights] : ways) {
        const SDL_Color c = colours[enemy % colours.size()];
        SDL_SetRenderDrawColor(renderer, c.r, c.g, c.b, c.a);
        for (const FlownWay& way : flights) {
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    std::vector<SDL_FPoint> line;
                    for (const auto p : way.places) {
                        const SDL_FPoint q = at(p);
                        line.push_back({q.x + float(dx) * .7f, q.y + float(dy) * .7f});
                    }
                    if (line.size() > 1) {
                        SDL_RenderLines(renderer, line.data(), int(line.size()));
                    }
                }
            }
            for (const auto p : way.bounces) {
                const SDL_FPoint q = at(p);
                for (float r = 9; r < 13; r += .5f) {
                    std::array<SDL_FPoint, 33> ring{};
                    for (std::size_t i = 0; i < ring.size(); ++i) {
                        const float a = float(i) * 6.2831853f / 32;
                        ring[i] = {q.x + r * std::cos(a), q.y + r * std::sin(a)};
                    }
                    SDL_RenderLines(renderer, ring.data(), int(ring.size()));
                }
            }
        }
    }
}
} // namespace

bool Game::drawSilhouettes(double alpha) {
    SDL_Renderer* renderer = graphics.renderer();
    const auto& g = silhouetteGround;
    checkSdl(SDL_SetRenderDrawColor(renderer, g.r, g.g, g.b, g.a), "Set the ground's colour");
    checkSdl(SDL_RenderClear(renderer), "Clear frame");
    shown = camera.interpolated(alpha);
    cast.dress(session, levelArena.originM());
    painter.drawModels(cast.instances(), shown, window.viewport(), {});
    if (photograph) {
        photograph(renderer);
    }
    checkSdl(SDL_RenderPresent(renderer), "Present frame");
    return true;
}

int Game::shoot(const Film& film) {
    demoScript = {};
    options.demo = true;
    demoSeconds = 0;
    for (const Film::Press& press : film.keys) {
        const auto action = session.actions().set.find(press.key);
        if (!action) {
            throw std::runtime_error("the film presses \"" + press.key + "\", which is no action of play");
        }
        demoScript.hold(*action, press.at, press.seconds);
    }
    for (const prkos::WorldPoint home : film.enemies) {
        foes.spawn(enemies::EnemyKind::PollenOrb, levelArena.toUnits(home));
    }
    if (film.drivesCrawler) {
        session.controls().drive(0, {play::CharacterKind::Crawler, 0});
    }
    silhouettes = film.silhouette;
    std::map<std::uint32_t, std::vector<FlownWay>> ways;
    FilmSheet sheet(film);
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> picture;
    photograph = [&](SDL_Renderer* renderer) {
        if (film.ways) {
            drawWays(renderer, shown, window.viewport(), levelArena, ways);
        }
        picture.reset(SDL_RenderReadPixels(renderer, nullptr));
        checkSdl(picture != nullptr, "Read a film's picture");
    };
    camera.fly(); // (it is led from here, not by the character in play)
    std::size_t next = 0;
    for (int step = 0; step <= film.steps.back(); ++step) {
        runSession(stepSeconds);
        simulatedSeconds += stepSeconds;
        for (const enemies::Enemy& enemy : foes.all()) {
            auto& flights = ways[enemy.id];
            if (enemy.state == enemies::Enemy::State::Launched) {
                if (flights.empty() || enemy.stateSeconds < 1.5 * stepSeconds) {
                    flights.emplace_back();
                }
                flights.back().places.push_back(enemy.position);
            }
        }
        for (const enemies::EnemyEvent& event : foes.events()) {
            auto& flights = ways[event.enemy];
            if (event.kind == enemies::EnemyEvent::Kind::Bounced && !flights.empty()) {
                flights.back().bounces.push_back(event.position);
            }
        }
        if (const auto who = session.controls().driven(0)) {
            camera.place(film.focus.value_or(lookPoint(*who)), film.widthM);
        }
        for (; next < film.steps.size() && film.steps[next] == step; ++next) {
            // Until all of the rock in view is painted; a picture short of detail is better than none.
            for (int tries = 0; tries < 2000 && !draw(1); ++tries) {
                if (!handleEvents()) {
                    return 0;
                }
                SDL_Delay(2);
            }
            if (film.silhouette) {
                sheet.add(FilmSheet::blackened(picture.get(), silhouetteGround).get());
            } else {
                sheet.add(picture.get());
            }
        }
    }
    photograph = nullptr;
    sheet.save(options.filmTo);
    SDL_Log("Film: %zu pictures in %s", film.steps.size(), options.filmTo.string().c_str());
    return 0;
}
} // namespace seedAndSprocket
