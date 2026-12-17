#include "roomPlanning.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::architecture::enclosure {
namespace {
constexpr double probeM = .03;        ///< How far above an edge something must be to rest on it.
constexpr double stationM = .25;      ///< Longest stretch of an edge judged as a whole.
constexpr double facingUp = -.30;     ///< An edge faces up when its outward normal points higher than this.
constexpr double doorwayFloorM = .15; ///< How near a doorway's tread an edge must be to be its floor.
constexpr double frameShare = .8;     ///< The share of a room's depth its frame stands back.
constexpr double rowInsetM = .2;      ///< How far a prop's rear row stands in from the back of its roof.
constexpr double rowGapM = .6;        ///< Least open depth between a prop's two rows.

Bounds extent(const Ring& ring) {
    Bounds box{INFINITY, -INFINITY, INFINITY, -INFINITY};
    for (const auto p : ring) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return box;
}
bool within(const Bounds& box, WorldPoint p) {
    return p.x >= box.left && p.x <= box.right && p.y >= box.top && p.y <= box.bottom;
}
bool solidAt(const RoomPiece& piece, WorldPoint p) {
    return insidePolygon(p, piece.outline) &&
           std::ranges::none_of(piece.holes, [&](const auto& hole) { return insidePolygon(p, hole); });
}
bool rockAt(const Site& site, WorldPoint p) {
    return std::ranges::any_of(site.ground, [&](const auto& entry) {
        return within(entry.second->bounds, p) && entry.second->contains(p);
    });
}
// Ground over the point, or the clearance a dug room was cut with, outside its interior, when rock
// stands above that cut.
bool buried(const Site& site, const std::vector<Room>& rooms, WorldPoint p) {
    if (rockAt(site, p)) {
        return true;
    }
    return std::ranges::any_of(rooms, [&](const Room& room) {
        const auto dug = site.excavations.find(room.mark->id);
        if (dug == site.excavations.end()) {
            return false;
        }
        const auto& b = dug->second.box;
        const auto& inside = room.mark->bounds;
        const bool interior =
            p.x > inside.left && p.x < inside.right && p.y > inside.top && p.y < inside.bottom;
        return !interior && p.x > b.left && p.x < b.right && p.y > b.top && p.y < b.bottom &&
               rockAt(site, {p.x, b.top - .05});
    });
}
// A prop under a corner of the room (roomProps.cpp).
bool prop(const RoomPiece& piece) {
    return piece.boundary.ends_with("-bearing");
}
double depthOf(const Room& room, const RoomPiece& piece, const std::vector<Room>& rooms) {
    const double own = room.building.wallDepth;
    const auto peer = std::ranges::find_if(rooms, [&](const auto& r) { return r.mark->id == piece.peer; });
    const bool shared = !piece.peer.empty() && peer != rooms.end() && peer->grounded;
    if (piece.boundary.ends_with("-stair") || piece.boundary.ends_with("-landing")) {
        // A landing or a ramp carries the way through a doorway and is as wide as the doorway.
        return std::min({doorwayDepthM, own, shared ? peer->building.wallDepth : own});
    }
    if (prop(piece)) {
        return std::min(propDepthM, own);
    }
    if (piece.role == RoomRole::Frame) {
        return frameShare * own; // the frame stands a little in front of the rear wall
    }
    if (piece.boundary == "joint") {
        // A joint between two rooms stands no deeper than the shallower of them.
        return shared ? std::min(own, peer->building.wallDepth) : own;
    }
    return shared ? std::max(own, peer->building.wallDepth) : own;
}

// Whether a room stands on another: the other is among its bearings.
bool standsOn(const Room& room, const Room& other) {
    return std::ranges::any_of(room.building.roots, [&](const Mount& m) { return m.id == other.mark->id; });
}
} // namespace

void exposeTops(std::vector<Room>& rooms, const Site& site) {
    for (auto& room : rooms) {
        for (auto& piece : room.building.shell) {
            piece.depthM = depthOf(room, piece, rooms);
            if (!prop(piece)) {
                continue;
            }
            // A prop under a deep room, on the roof of a deep one, stands again at the back of both.
            const auto receiver = std::ranges::find_if(
                rooms, [&](const Room& r) { return r.grounded && r.mark->id == piece.peer; });
            const double row = receiver == rooms.end()
                                   ? 0.
                                   : std::min(room.building.wallDepth, receiver->building.wallDepth) -
                                         piece.depthM - rowInsetM;
            piece.rearRowM = row >= piece.depthM + rowGapM ? row : 0.;
        }
    }
    // Every physical piece with its extent and room, so that most are passed over without a polygon test.
    struct Solid {
        const RoomPiece* piece;
        Bounds box;
        const Room* room;
    };
    std::vector<Solid> solids;
    for (const auto& room : rooms) {
        if (!room.grounded) {
            continue;
        }
        for (const auto& piece : room.building.shell) {
            if (piece.properties.physical) {
                solids.push_back({&piece, extent(piece.outline), &room});
            }
        }
    }
    // What stands on an edge hides the face running back from it. A shallower piece of the same room,
    // or of a room standing on this one, is drawn after the face and over its front (facadeMesh.cpp,
    // appendArchitecture), so the face stays whole and shows behind it.
    auto covered = [&](const Room& owner, const RoomPiece& self, double depth, WorldPoint p) {
        auto after = [&](const Room& other) {
            return &other == &owner || (standsOn(other, owner) && !standsOn(owner, other));
        };
        return std::ranges::any_of(solids,
                                   [&](const Solid& s) {
                                       return s.piece != &self && within(s.box, p) && solidAt(*s.piece, p) &&
                                              !(s.piece->depthM < depth - 1e-9 && after(*s.room));
                                   }) ||
               buried(site, rooms, p);
    };
    std::vector<const Doorway*> doorways;
    for (const auto& room : rooms) {
        for (const auto& doorway : room.building.doorways) {
            doorways.push_back(&doorway);
        }
    }
    struct Interior {
        Ring outline;
        Bounds box;
        double depth;
    };
    std::vector<Interior> interiors;
    for (const auto& room : rooms) {
        if (room.grounded) {
            auto outline = room.outline();
            const auto box = extent(outline);
            interiors.push_back({std::move(outline), box, room.building.wallDepth});
        }
    }
    // An edge inside a room is part of its floor, which ends at the room's rear wall. A doorway's
    // floor, whatever piece carries it, runs back only as far as the doorway is wide: past it the wall
    // stands to full height.
    auto shape = [&](const RoomPiece& piece, WorldPoint p) {
        RoomTop top{{}, piece.depthM, false};
        const WorldPoint above{p.x, p.y - probeM};
        for (const auto& interior : interiors) {
            if (within(interior.box, above) && insidePolygon(above, interior.outline)) {
                top.depthM = std::min(top.depthM, interior.depth);
                top.inside = true;
            }
        }
        for (const auto* doorway : doorways) {
            const auto& a = doorway->aperture;
            if (p.x > a.left && p.x < a.right && std::abs(p.y - a.bottom) < doorwayFloorM) {
                top.depthM = std::min(top.depthM, doorway->depthM);
            }
        }
        return top;
    };
    for (auto& room : rooms) {
        if (!room.grounded) {
            continue;
        }
        for (auto& piece : room.building.shell) {
            // A prop shows no tops, as a deck column shows none.
            if (!piece.properties.physical || !piece.properties.visible || prop(piece)) {
                continue;
            }
            std::vector<const Ring*> rings{&piece.outline};
            for (const auto& hole : piece.holes) {
                rings.push_back(&hole);
            }
            for (const auto* ring : rings) {
                RoomTop top;
                size_t edge = 0; // the edge the open line's last stretch lies on
                auto flush = [&] {
                    if (top.line.size() > 1) {
                        piece.tops.push_back(std::move(top));
                    }
                    top = {};
                };
                for (size_t i = 0; i < ring->size(); ++i) {
                    const auto a = (*ring)[i], b = (*ring)[(i + 1) % ring->size()];
                    const double length = std::hypot(b.x - a.x, b.y - a.y);
                    if (length < 1e-6) {
                        continue;
                    }
                    // The outward normal points away from the solid, whichever way the ring winds.
                    WorldPoint n{(b.y - a.y) / length, (a.x - b.x) / length};
                    const WorldPoint middle{(a.x + b.x) * .5, (a.y + b.y) * .5};
                    if (solidAt(piece, {middle.x + n.x * probeM, middle.y + n.y * probeM})) {
                        n = {-n.x, -n.y};
                    }
                    if (n.y > facingUp) {
                        flush();
                        continue;
                    }
                    // Judge the edge in short stretches, split where a doorway begins or ends.
                    std::vector<double> cuts{0., 1.};
                    const int stations = std::max(1, int(std::ceil(length / stationM)));
                    for (int s = 1; s < stations; ++s) {
                        cuts.push_back(double(s) / stations);
                    }
                    for (const auto* doorway : doorways) {
                        for (const double x : {doorway->aperture.left, doorway->aperture.right}) {
                            if (std::abs(b.x - a.x) > 1e-9) {
                                const double t = (x - a.x) / (b.x - a.x);
                                if (t > 1e-6 && t < 1 - 1e-6) {
                                    cuts.push_back(t);
                                }
                            }
                        }
                    }
                    std::ranges::sort(cuts);
                    for (size_t s = 1; s < cuts.size(); ++s) {
                        if (cuts[s] - cuts[s - 1] < 1e-9) {
                            continue;
                        }
                        const WorldPoint from{a.x + (b.x - a.x) * cuts[s - 1],
                                              a.y + (b.y - a.y) * cuts[s - 1]};
                        const WorldPoint to{a.x + (b.x - a.x) * cuts[s], a.y + (b.y - a.y) * cuts[s]};
                        const WorldPoint mid{(from.x + to.x) * .5, (from.y + to.y) * .5};
                        auto next = shape(piece, mid);
                        if (covered(room, piece, next.depthM, {mid.x, mid.y - probeM})) {
                            flush();
                            continue;
                        }
                        if (top.line.empty() || top.line.back() != from || top.depthM != next.depthM ||
                            top.inside != next.inside) {
                            flush();
                            next.line = {from};
                            top = std::move(next);
                        } else if (top.line.size() > 1 && edge == i) {
                            top.line.pop_back(); // the same straight edge goes on
                        }
                        top.line.push_back(to);
                        edge = i;
                    }
                }
                flush();
            }
        }
    }
}
} // namespace prkos::architecture::enclosure
