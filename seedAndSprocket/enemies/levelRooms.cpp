#include "enemies/levelRooms.hpp"

#include <algorithm>
#include <cmath>

namespace seedAndSprocket::enemies {
namespace {
using play::unitsPerMetre;
using prkos::math::Vec2;
namespace buildings = prkos::buildings;

/// The tunnel's space round the line through its middle. Its reach goes a little into the walls: those are
/// solid themselves, and rough.
Room roomOf(const buildings::Tunnel& tunnel, prkos::WorldPoint originM) {
    constexpr double intoWallM = .3;
    const auto units = [&](double x, double y) {
        return Vec2{(x - originM.x) * unitsPerMetre, (y - originM.y) * unitsPerMetre};
    };
    Room room;
    room.most = tunnel.inhabitants;
    double widest = 0;
    for (std::size_t i = 0; i + 1 < tunnel.points.size(); ++i) {
        const prkos::WorldPoint a = tunnel.points[i].at, b = tunnel.points[i + 1].at;
        const double far = std::hypot(b.x - a.x, b.y - a.y);
        const bool floor = tunnel.line == buildings::TunnelLine::Floor && !buildings::isShaft(a, b);
        if (far <= 0) {
            continue;
        }
        Vec2 up{(b.y - a.y) / far, -(b.x - a.x) / far}; // (square to it, on its upper side)
        up = up.y > 0 ? up * -1 : up;
        for (const auto& [at, width] :
             {std::pair{a, tunnel.widthAt(i)}, std::pair{b, tunnel.widthAt(i + 1)}}) {
            const double high = floor ? width / 2 : 0;
            room.way.push_back(units(at.x + up.x * high, at.y + up.y * high));
            widest = std::max(widest, width);
        }
    }
    room.reach = (widest / 2 + intoWallM) * unitsPerMetre;
    room.min = room.max = room.way.front();
    for (const Vec2 at : room.way) {
        room.min = {std::min(room.min.x, at.x - room.reach), std::min(room.min.y, at.y - room.reach)};
        room.max = {std::max(room.max.x, at.x + room.reach), std::max(room.max.y, at.y + room.reach)};
    }
    return room;
}
} // namespace

std::vector<Room> levelRooms(std::span<const buildings::Room> rooms,
                             std::span<const buildings::Tunnel> tunnels, const buildings::Style& style,
                             prkos::WorldPoint originM) {
    std::vector<Room> out;
    const auto units = [&](double x, double y) {
        return Vec2{(x - originM.x) * unitsPerMetre, (y - originM.y) * unitsPerMetre};
    };
    const double wall = style.partitionM;
    for (const buildings::Room& room : rooms) {
        const prkos::Bounds& b = room.bounds; // (half a side wall lies in it, and all of the deck)
        out.push_back(
            {units(b.left + wall / 2, b.top + wall), units(b.right - wall / 2, b.bottom), room.inhabitants});
    }
    for (const buildings::Tunnel& tunnel : tunnels) {
        if (tunnel.inhabitants && tunnel.valid()) {
            out.push_back(roomOf(tunnel, originM));
        }
    }
    return out;
}
} // namespace seedAndSprocket::enemies
