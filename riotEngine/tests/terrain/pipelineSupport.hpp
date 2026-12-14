// Shared by the tests that run the whole terrain generator (goldenTests.cpp, pipelineTests.cpp):
// reading inputs recorded from the JavaScript reference and writing the fingerprints of its
// tools/golden.html, so both tests compare the same text the reference hashed.
#pragma once
#include "riot/procgen/terrain/description.hpp"
#include "riot/procgen/terrain/jsFormat.hpp"
#include "riot/procgen/terrain/layout.hpp"
#include "riot/procgen/terrain/scene.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <string>
#include <vector>

namespace terrainTest {
using nlohmann::json;
using namespace riot::terrain;

/// Layout parameters `{ "seed": 37, "width": 1800, ... }` over the defaults; an unknown name is an error.
inline layout::Params readParams(const json& params) {
    layout::Params p;
    for (const auto& item : params.items()) {
        bool known = false;
        for (const layout::ParamField& field : layout::PARAM_FIELDS) {
            if (field.name == item.key()) {
                p.*field.field = item.value().get<double>();
                known = true;
            }
        }
        if (!known) {
            throw std::runtime_error("unknown layout parameter '" + item.key() + "'");
        }
    }
    return p;
}

/// Walk curves `[[[x, y], ...], ...]`.
inline std::vector<layout::Curve> readCurves(const json& curves) {
    std::vector<layout::Curve> list;
    for (const json& curve : curves) {
        layout::Curve points;
        for (const json& point : curve) {
            points.push_back({point.at(0).get<double>(), point.at(1).get<double>()});
        }
        list.push_back(std::move(points));
    }
    return list;
}

/// The collider sampled as the golden page does: one row of '0' / '1' per y = 4, 12, ... below
/// `height`, one cell per x = 4, 12, ... below `width`. The reference hashes the rows joined.
inline std::vector<std::string> collisionRows(const Collider& collider, double width, double height) {
    std::vector<std::string> rows;
    for (int y = 4; y < height; y += 8) {
        std::string row;
        for (int x = 4; x < width; x += 8) {
            row += collider.solid(x, y) ? '1' : '0';
        }
        rows.push_back(std::move(row));
    }
    return rows;
}
inline std::string joined(const std::vector<std::string>& rows) {
    std::string text;
    for (const std::string& row : rows) {
        text += row;
    }
    return text;
}

/// The scene summary of the golden page: the draw order, `[kind, z, sortZ, points]` per prism.
inline std::string sceneSummary(const scene::Scene& S) {
    JsonWriter out;
    out.beginObject();
    out.key("prisms").beginArray();
    for (const scene::Prism& p : S.prisms) {
        out.beginArray()
            .number(p.kind)
            .number(p.z)
            .number(p.sortZ)
            .number(static_cast<double>(p.front.size()))
            .endArray();
    }
    out.endArray();
    out.key("zMin").number(S.zMin);
    out.key("zMax").number(S.zMax);
    out.key("reliefMax").number(S.reliefMax);
    out.endObject();
    return out.text();
}
} // namespace terrainTest
