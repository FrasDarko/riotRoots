#include "game/aimDrawing.hpp"

#include "play/course.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

namespace seedAndSprocket {
namespace {
using prkos::math::Vec2;
using prkos::platform::checkSdl;
constexpr SDL_FColor bright{1.f, .86f, .35f, 1.f}, pale{.62f, .82f, 1.f, 1.f}, zone{.95f, .95f, .95f, 1.f},
    green{.35f, 1.f, .45f, 1.f}, yellow{1.f, .9f, .3f, 1.f}, grey{.7f, .7f, .7f, 1.f};
constexpr float letters = 2; ///< Times SDL's own.

struct Pen {
    SDL_Renderer* renderer;
    const std::function<SDL_FPoint(Vec2)>& onScreen;

    void colour(SDL_FColor c, float alpha = 1) const {
        checkSdl(SDL_SetRenderDrawColorFloat(renderer, c.r, c.g, c.b, alpha), "Colour the aim");
    }
    void line(const std::vector<Vec2>& along) const {
        std::vector<SDL_FPoint> points;
        for (const Vec2 p : along) {
            points.push_back(onScreen(p));
        }
        // (two pixels wide)
        for (const float aside : {0.f, 1.f}) {
            for (SDL_FPoint& p : points) {
                p.x += aside;
                p.y += aside;
            }
            checkSdl(SDL_RenderLines(renderer, points.data(), int(points.size())), "Draw the aim");
        }
    }
    void ring(Vec2 about, double radius) const {
        constexpr int parts = 20;
        std::vector<Vec2> round;
        for (int i = 0; i <= parts; ++i) {
            const double a = 2 * std::numbers::pi * i / parts;
            round.push_back(about + Vec2{std::cos(a), std::sin(a)} * radius);
        }
        line(round);
    }
    /// Beside a place, on a ground of its own.
    void write(SDL_FPoint at, const char* text, SDL_FColor c) const {
        const float glyph = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
        float wide = 0;
        for (const char* p = text; *p; ++p) {
            wide += (*p & 0xC0) != 0x80 ? glyph : 0;
        }
        at = {at.x / letters, at.y / letters};
        checkSdl(SDL_SetRenderScale(renderer, letters, letters), "Scale the aim's text");
        const SDL_FRect back{at.x - 2, at.y - 2, wide + 4, glyph + 4};
        checkSdl(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150), "Colour the ground of the aim's text");
        checkSdl(SDL_RenderFillRect(renderer, &back), "Draw the ground of the aim's text");
        colour(c);
        checkSdl(SDL_RenderDebugText(renderer, at.x, at.y, text), "Write the aim");
        checkSdl(SDL_SetRenderScale(renderer, 1, 1), "Scale back");
    }
};

/// One of the ways: the fan in which another thing is gone for, as far as one is.
void drawWay(const Pen& pen, const play::AimPicture& aim, int way) {
    const bool now = way == aim.aim;
    const auto [deg, seekDeg] = aim.way(way);
    const SDL_FColor c = now ? bright : pale;
    constexpr int parts = 12;
    std::vector<Vec2> outline{aim.from};
    std::vector<SDL_Vertex> fan;
    std::vector<int> order;
    const SDL_FColor fill{c.r, c.g, c.b, now ? .20f : .09f};
    fan.push_back({pen.onScreen(aim.from), fill, {}});
    for (int i = 0; i <= parts; ++i) {
        const Vec2 edge = aim.from + aim.direction(deg + seekDeg * (2. * i / parts - 1)) * aim.reach;
        outline.push_back(edge);
        fan.push_back({pen.onScreen(edge), fill, {}});
        if (i > 0) {
            order.insert(order.end(), {0, i, i + 1});
        }
    }
    outline.push_back(aim.from);
    checkSdl(SDL_RenderGeometry(pen.renderer, nullptr, fan.data(), int(fan.size()), order.data(),
                                int(order.size())),
             "Fill a way");
    pen.colour(c, now ? 1 : .6f);
    pen.line(outline);
    pen.line({aim.from, aim.from + aim.direction(deg) * aim.reach});
    char text[64];
    std::snprintf(text, sizeof text, "%.0f\u00b0 \u00b1%g\u00b0  %.1f m", deg, seekDeg,
                  aim.reach / play::unitsPerMetre);
    // (where it is in the picture however close the camera is)
    constexpr double writtenAt = 3 * play::unitsPerMetre;
    const SDL_FPoint at = pen.onScreen(aim.from + aim.direction(deg) * std::min(.6 * aim.reach, writtenAt));
    pen.write({at.x + 6, at.y + 8}, text, c);
}
} // namespace

void drawAim(SDL_Renderer* renderer, const play::AimPicture& aim,
             const std::function<SDL_FPoint(Vec2)>& onScreen) {
    const Pen pen{renderer, onScreen};
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND), "Blend the aim");
    for (const int way : {-1, 0, 1}) {
        if (way != aim.aim) {
            drawWay(pen, aim, way);
        }
    }
    drawWay(pen, aim, aim.aim);

    pen.colour(zone, aim.thing ? 1 : .6f);
    const Vec2 a = aim.zoneLeast, b = aim.zoneMost;
    pen.line({a, {b.x, a.y}, b, {a.x, b.y}, a});
    char text[64];
    std::snprintf(text, sizeof text, "hits here %.2f x %.2f m", (b.x - a.x) / play::unitsPerMetre,
                  (b.y - a.y) / play::unitsPerMetre);
    const SDL_FPoint under = onScreen({a.x, b.y});
    pen.write({under.x, under.y + 8}, text, zone);

    constexpr double aboutOrb = 6; // units
    if (aim.thing) {
        pen.colour(green);
        pen.ring(aim.from, aboutOrb);
    }
    constexpr std::size_t named = 12; // (beside every way only the nearest get their numbers)
    std::size_t aside = 0;
    for (const auto& other : aim.others) {
        const SDL_FColor c = other.sentAt ? green : other.way ? yellow : grey;
        pen.colour(c, other.way ? 1 : .7f);
        pen.ring(other.at, aboutOrb);
        if (!other.way && ++aside > named) {
            continue;
        }
        std::snprintf(text, sizeof text, "%.0f\u00b0 %.1f m", other.deg, other.far / play::unitsPerMetre);
        const SDL_FPoint at = onScreen(other.at + Vec2{aboutOrb, -aboutOrb});
        pen.write({at.x + 4, at.y - 12}, text, c);
    }
    checkSdl(SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE), "Blend no more");
}
} // namespace seedAndSprocket
