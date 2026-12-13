#include "faceSockets.hpp"
#include "riot/procgen/structure/sections.hpp"
#include "riot/core/localSeed.hpp"
#include <algorithm>
#include <cmath>

namespace riot::architecture {
namespace {
using organic::FaceSocket;
bool solid(WorldPoint p, const Ring& exterior, const std::vector<Ring>& holes) {
    return insidePolygon(p, exterior) &&
           std::ranges::none_of(holes, [&](const auto& h) { return insidePolygon(p, h); });
}
bool seats(WorldPoint p, int direction, const Ring& exterior, const std::vector<Ring>& holes) {
    // Require 16 cm of material behind the socket across a continuous 14 cm contact.
    for (double dy : {-.07, 0., .07}) {
        for (double dx : {0., -.16}) {
            if (!solid({p.x + direction * dx, p.y + dy}, exterior, holes)) {
                return false;
            }
        }
    }
    return true;
}
void collect(const organic::Path& path, const Id& owner, const Id& boundary, const Ring& edge,
             const Ring& exterior, const std::vector<Ring>& holes, std::vector<FaceSocket>& out) {
    const double width = path.points.back().x - path.points.front().x;
    if (width > 16.5 || exterior.size() < 3) {
        return;
    }
    for (int direction : {1, -1}) {
        const auto end = direction > 0 ? path.points.front() : path.points.back();
        const double drop = width < 1.6 ? 0. : std::clamp(width * .32, .65, 1.95);
        const double offset = drop == 0 ? .24 : .285 + (.115 + drop) * .5;
        std::optional<WorldPoint> best;
        // Intersect each side segment with the longitudinal guide height. Sloping decks change
        // the guide ordinate with X, so solve the intersection for each overlapping tread segment.
        auto a = edge.back();
        for (auto b : edge) {
            if (std::abs(b.y - a.y) > 1e-8 && std::abs(b.x - a.x) < 1.5 * std::abs(b.y - a.y) &&
                std::min(a.x, b.x) < end.x + .85 && std::max(a.x, b.x) > end.x - .85) {
                auto distance = [&](double t) {
                    const double x = std::lerp(a.x, b.x, t) - direction * .105;
                    return std::lerp(a.y, b.y, t) - organic::profile(path, x) - offset;
                };
                double lo = 0., hi = 1.;
                if ((distance(lo) <= 0) != (distance(hi) <= 0)) {
                    const bool lower = distance(lo) <= 0;
                    for (int i = 0; i < 28; ++i) {
                        const double mid = (lo + hi) * .5;
                        if ((distance(mid) <= 0) == lower) {
                            lo = mid;
                        } else {
                            hi = mid;
                        }
                    }
                    double x = std::lerp(a.x, b.x, (lo + hi) * .5) - direction * .105;
                    WorldPoint p{x, organic::profile(path, x) + offset};
                    const bool onDeck = x >= path.points.front().x && x <= path.points.back().x;
                    if (std::abs(x - end.x) < .85 && (drop != 0. || onDeck) &&
                        (!best || std::abs(x - end.x) < std::abs(best->x - end.x)) &&
                        seats(p, direction, exterior, holes) &&
                        !solid({x + direction * .20, p.y}, exterior, holes)) {
                        best = p;
                    }
                }
            }
            a = b;
        }
        if (best) {
            auto id = compositeId({u"face", owner, boundary, path.id, std::int64_t(direction)});
            out.push_back({path.id, owner, {id, *best}, direction, drop});
        }
    }
}
bool bearing(const RoomPiece& p) {
    return p.role == RoomRole::Bearing && p.properties.physical && p.properties.structural;
}
} // namespace
void surveyFaces(ConstructionIslands::Assembly& entry, const std::map<Id, Assembly>& rooms,
                 const legacyTerrain::GeologicalPlan& geology) {
    std::set<Id> seen;
    for (const auto& p : entry.input.paths) {
        seen.insert(p.id);
    }
    for (const auto& m : entry.input.anchors) {
        seen.insert(m.id);
    }
    for (const auto& space : entry.input.reservations) {
        seen.insert(space.id);
    }
    for (const auto& path : entry.input.paths) {
        auto& sockets = entry.input.sockets;
        const auto first = sockets.size();
        for (const auto& [key, site] : rooms) {
            for (const auto& room : site.plan->buildings) {
                if (room.bounds.right + 1. < path.points.front().x ||
                    room.bounds.left - 1. > path.points.back().x) {
                    continue;
                }
                const size_t before = sockets.size();
                for (const auto& piece : room.shell) {
                    if (bearing(piece)) {
                        Id name(piece.boundary.begin(), piece.boundary.end());
                        collect(path, room.owner, name, piece.outline, piece.outline, piece.holes, sockets);
                    }
                }
                if (before == sockets.size()) {
                    entry.faceEvidence[path.id].push_back(idText(room.owner) +
                                                          ": no continuous physical bearing interval within "
                                                          "endpoint reach, thickness and height limits.");
                }
            }
        }
        for (const auto& [id, rock] : geology.surfaces()) {
            if (rock->bounds.right + .85 >= path.points.front().x &&
                rock->bounds.left - .85 <= path.points.back().x) {
                collect(path, id, u"stone", rock->exterior, rock->exterior, rock->holes, sockets);
                // The far side of an erosion opening is also a real boundary. Its opposite face
                // is checked against occupied rock, never against the empty aperture.
                for (const auto& hole : rock->holes) {
                    collect(path, id, u"stone", hole, rock->exterior, rock->holes, sockets);
                }
            }
        }
        const auto& clearances = entry.faceClearance;
        if (!clearances.empty() && sockets.size() > first) {
            const bool deckBlocked = organic::blocked(organic::girder(path).outline, clearances);
            sockets.erase(
                std::remove_if(
                    sockets.begin() + first, sockets.end(),
                    [&](const auto& s) {
                        const double left = path.points.front().x, right = path.points.back().x;
                        const double tip = std::clamp(
                            s.root.position.x + s.inward * std::min(4.2, (right - left) * .70), left, right);
                        const bool blocked =
                            deckBlocked ||
                            (s.dropM != 0. &&
                             organic::blocked(
                                 organic::shoulder(path, s.root, tip, s.dropM, false, 0., 0., true).outline,
                                 clearances));
                        if (blocked) {
                            entry.faceEvidence[path.id].push_back(idText(s.owner) +
                                                                  ": protected casting clearance.");
                        }
                        return blocked;
                    }),
                sockets.end());
        }
        std::sort(sockets.begin() + first, sockets.end(), [&](const auto& a, const auto& b) {
            auto gap = [&](const auto& s) {
                return std::abs(s.root.position.x -
                                (s.inward > 0 ? path.points.front() : path.points.back()).x);
            };
            return std::tuple{gap(a), a.root.id} < std::tuple{gap(b), b.root.id};
        });
        sockets.erase(std::remove_if(sockets.begin() + first, sockets.end(),
                                     [&](const auto& s) { return !seen.insert(s.root.id).second; }),
                      sockets.end());
    }
}
bool containsSocket(const FaceSocket& socket, const std::map<Id, Assembly>& rooms) {
    for (const auto& [key, site] : rooms) {
        for (const auto& room : site.plan->buildings) {
            if (room.owner != socket.owner) {
                continue;
            }
            for (const auto& piece : room.shell) {
                if (bearing(piece) &&
                    seats(socket.root.position, socket.inward, piece.outline, piece.holes)) {
                    return true;
                }
            }
        }
    }
    return false;
}
} // namespace riot::architecture
