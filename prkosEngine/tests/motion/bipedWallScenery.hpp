/// @file
/// @brief The scenery the wall, slide, roll and aerial reference tests share with their traces
/// (.local/player-port/traces/biped{Wall,Slide,Roll,Cartwheel}.js): a ground of sloped segments, a wall of
/// segments, and the generators' common inputs read from a fixture.
/// @details Both sides evaluate the same arithmetic, so the prototype and the port see the same level.
///
/// @code
///   const bipedScenery::Segments ground(seq["ground"]);
///   input.ground = biped::GroundQuery(ground);
///   const bipedScenery::Wall face(seq["walls"]);
/// @endcode
#pragma once

#include "bipedReference.hpp"
#include "prkos/motion/biped/props.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace bipedScenery {

using bipedReference::Json;
using bipedReference::number;
namespace biped = prkos::biped;

/// @brief A ground of segments `[x0, y0, x1, y1]` (y down, x0 < x1): over x, the highest segment there
/// that is no more than 4 units above yNear, or none.
struct Segments {
    std::vector<std::array<double, 4>> segments;
    explicit Segments(const Json& j) {
        for (const Json& s : j) {
            segments.push_back({number(s[0]), number(s[1]), number(s[2]), number(s[3])});
        }
    }
    std::optional<double> operator()(double x, double yNear) const {
        std::optional<double> best;
        for (const auto& [xa, ya, xb, yb] : segments) {
            if (x >= xa && x < xb) {
                const double y = ya + (yb - ya) * (x - xa) / (xb - xa);
                if (y >= yNear - 4 && (!best || y < *best)) {
                    best = y;
                }
            }
        }
        return best;
    }
};

/// @brief A wall of segments `[y0, x0, y1, x1]` (y0 < y1): its surface x at y from the first segment that
/// spans y, or none.
struct Wall {
    std::vector<std::array<double, 4>> segments;
    explicit Wall(const Json& j) {
        for (const Json& s : j) {
            segments.push_back({number(s[0]), number(s[1]), number(s[2]), number(s[3])});
        }
    }
    std::optional<double> operator()(double y) const {
        for (const auto& [ya, xa, yb, xb] : segments) {
            if (y >= ya && y < yb) {
                return xa + (xb - xa) * (y - ya) / (yb - ya);
            }
        }
        return std::nullopt;
    }
};

inline std::optional<double> optionalNumber(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional(number(j));
}

inline std::optional<biped::Cheat> cheatOf(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional(biped::Cheat{number(j[0]), number(j[1]), number(j[2])});
}

/// @brief A standing pose by bone (null: zero), or none.
inline std::optional<std::array<prkos::rig::JointParams, prkos::rig::maxBones>> baseOf(const Json& j) {
    if (j.is_null()) {
        return std::nullopt;
    }
    std::array<prkos::rig::JointParams, prkos::rig::maxBones> base{};
    for (std::size_t i = 0; i < j.size(); ++i) {
        if (!j[i].is_null()) {
            base[i] = reference::vec3(j[i]);
        }
    }
    return base;
}

/// @brief The wrist's changes kept per attachment against a recorded object by the attachment's name
/// (the prototype's `st.prop`); an attachment it does not list has none.
template <typename Kept>
void compareKept(reference::Check& check, const biped::Body& body, const Kept& kept, const Json& j,
                 const std::string& at) {
    const auto& attachments = body.skeleton().attachments();
    for (std::size_t i = 0; i < attachments.size(); ++i) {
        const std::string& name = attachments[i].spec.name;
        const bool recorded = j.contains(name) && !j[name].is_null();
        const biped::WristAngles& a = kept[i];
        if (recorded) {
            check.near(a.f, j[name][0], at + " prop " + name + " f");
            check.near(a.d, j[name][1], at + " prop " + name + " d");
            check.near(a.w, j[name][2], at + " prop " + name + " w");
        } else {
            check.require(a.f == 0 && a.d == 0 && a.w == 0, at + " prop " + name + " none");
        }
    }
}

} // namespace bipedScenery
