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

/// The ways enemies have flown, or hers, over the picture: a line each, a ring where it came back from the
/// level.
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

/// Jumps up between walls: goes for one, jumps off it as soon as it is in reach, and jumps again in the air
/// when she no longer rises.
class Climber {
public:
    explicit Climber(const Film::Climb& climb) : climb_(climb), side_(climb.first) {}

    void press(prkos::input::ActionScript& script, const play::PlayActions& keys,
               const prkos::platformer::Body& body, double now) {
        if (now < climb_.from || now >= climb_.to) {
            return;
        }
        constexpr double held = .26;
        const bool ready = now >= nextPress_;
        const bool atWall = body.wallInReach == side_ && (climb_.walls > 1 || body.velocity.y > 0);
        const bool inAir = !body.onGround && body.wallInReach == 0 && body.jumpsMade < 2 && climb_.walls > 1;
        if (ready && (body.onGround || atWall || (inAir && body.velocity.y > 0))) {
            script.hold(keys.jump, now, held);
            nextPress_ = now + held + .02;
            side_ = atWall && climb_.walls > 1 ? -side_ : side_;
        }
        script.hold(side_ < 0 ? keys.left : keys.right, now, 1. / 120);
    }

private:
    Film::Climb climb_;
    int side_;
    double nextPress_ = 0;
};

/// The characters turned for a view from above: what is away from the viewer is drawn further up.
/// @param planeY Where in the picture the plane of play is drawn, metres.
void lookDown(stage::Cast& cast, double planeY) {
    for (stage::Placement& placement : cast.placements()) {
        for (std::size_t i = 0; i < placement.count; ++i) {
            for (prkos::model::JointMatrix& m : placement.poses[i].palette) {
                for (std::size_t c = 0; c < 4; ++c) {
                    const float down = m[4 + c], away = m[8 + c];
                    m[4 + c] = -away;
                    m[8 + c] = down;
                }
            }
        }
    }
    for (prkos::paint::ModelInstance& drawn : cast.instances()) {
        const double height = drawn.origin.y;
        drawn.origin.y = planeY - drawn.depthM;
        drawn.depthM = float(height - planeY);
    }
}
} // namespace

bool Game::drawAlone(double alpha) {
    SDL_Renderer* renderer = graphics.renderer();
    const bool above = alone == Alone::Above;
    const SDL_Color g = above ? SDL_Color{46, 54, 60, 255} : silhouetteGround;
    checkSdl(SDL_SetRenderDrawColor(renderer, g.r, g.g, g.b, g.a), "Set the ground's colour");
    checkSdl(SDL_RenderClear(renderer), "Clear frame");
    shown = camera.interpolated(alpha);
    cast.dress(session, levelArena.originM(), {.seeds = !above});
    prkos::paint::PlainLight light{};
    if (above) {
        const auto from = shown.project(shown.center, window.viewport());
        SDL_SetRenderDrawColor(renderer, 230, 110, 90, 255);
        const SDL_FRect plane{0, float(from.y) - 1, float(window.viewport().pixelWidth), 2};
        SDL_RenderFillRect(renderer, &plane);
        lookDown(cast, shown.center.y);
        light.rise = 0;
    }
    painter.drawModels(cast.instances(), shown, window.viewport(), light);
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
    alone = film.above ? Alone::Above : film.silhouette ? Alone::Silhouettes : Alone::No;
    tuning.batter.layered = film.look == "layered";
    std::map<std::uint32_t, std::vector<FlownWay>> ways;
    std::map<std::uint32_t, std::vector<FlownWay>> path{{0, {FlownWay{}}}};
    Climber climber(film.climb);
    FilmSheet sheet(film);
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> picture;
    photograph = [&](SDL_Renderer* renderer) {
        if (film.ways) {
            drawWays(renderer, shown, window.viewport(), levelArena, ways);
        }
        if (film.path) {
            drawWays(renderer, shown, window.viewport(), levelArena, path);
        }
        picture.reset(SDL_RenderReadPixels(renderer, nullptr));
        checkSdl(picture != nullptr, "Read a film's picture");
    };
    camera.fly(); // (it is led from here, not by the character in play)
    std::size_t next = 0;
    for (int step = 0; step <= film.steps.back(); ++step) {
        climber.press(demoScript, session.actions(), session.batter(0).body, demoSeconds);
        const int wallJumps = session.batter(0).body.wallJumpCount;
        runSession(stepSeconds);
        const auto& body = session.batter(0).body;
        path[0].back().places.push_back(body.position);
        if (body.wallJumpCount != wallJumps) {
            path[0].back().bounces.push_back(body.position);
        }
        simulatedSeconds += stepSeconds;
        for (const enemies::EnemyEvent& event : foes.events()) {
            auto& flights = ways[event.enemy];
            if (event.kind == enemies::EnemyEvent::Kind::Launched) {
                flights.emplace_back();
            }
            if (!flights.empty()) {
                flights.back().places.push_back(event.position); // (the corners themselves)
                if (event.kind == enemies::EnemyEvent::Kind::Bounced) {
                    flights.back().bounces.push_back(event.position);
                }
            }
        }
        for (const enemies::Enemy& enemy : foes.all()) {
            if (enemy.state == enemies::Enemy::State::Launched) {
                ways[enemy.id].back().places.push_back(enemy.position);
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
            if (alone == Alone::Silhouettes) {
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
