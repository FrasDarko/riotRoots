// build() (terrainContact.hpp): the joints of the whole level, then every block near one, those whose
// surroundings are as they were taken over from the result before.
#include "prkos/procgen/terrainContact/terrainContact.hpp"

#include "model.hpp"

#include "prkos/procgen/terrain/parallel.hpp"

#include <algorithm>
#include <chrono>
#include <set>

namespace prkos::terrainContact {
namespace {
size_t bytesOf(const terrain::contact::Block& block) {
    size_t bytes = 0;
    for (const auto& map : block.faces) {
        bytes += map.masks.size() * sizeof map.masks[0] + map.slopes.size() * sizeof map.slopes[0];
    }
    for (const auto& map : block.ledges) {
        bytes += map.masks.size() * (sizeof map.masks[0] + sizeof map.slopes[0]);
    }
    return bytes;
}
} // namespace

std::shared_ptr<const TerrainContact> build(const Input& input, const Settings& settings) {
    const auto start = std::chrono::steady_clock::now();
    auto result = std::make_shared<TerrainContact>();
    if (settings.version == 0 || !input.scene || input.buildings.empty()) {
        return result;
    }
    Model model = modelOf(input, settings.threads);
    // The blocks something of a joint may reach: its traces, a heap or a stone that begins there, and where
    // the rock breaks the pieces, which belong to the block a large cell of their pattern lies in.
    std::set<std::pair<int, int>> near; // y, x
    const auto reach = [&](WorldPoint p, double far) {
        using terrain::contact::blockOf;
        for (int y = blockOf(p.y - far); y <= blockOf(p.y + far); ++y) {
            for (int x = blockOf(p.x - far); x <= blockOf(p.x + far); ++x) {
                near.emplace(y, x);
            }
        }
    };
    for (const auto& piece : model.pieces) {
        reach(piece.a, std::max(reachM, piece.zoneM > 0 ? piece.zoneM + 1 : 0));
    }
    for (const auto& column : model.columns) {
        if (column.solid && !column.covers.empty()) {
            reach(column.middle, reachM);
        }
    }
    const std::vector<std::pair<int, int>> places(near.begin(), near.end());
    result->kept.resize(places.size());
    std::vector<std::uint8_t> made(places.size(), 0);
    terrain::parallelRanges(
        int(places.size()), 1,
        [&](int begin, int end) {
            for (int k = begin; k < end; ++k) {
                const auto [y, x] = places[size_t(k)];
                const std::uint64_t key = keyOf(model, x, y);
                if (input.previous) {
                    const auto& old = input.previous->kept;
                    const auto found = std::ranges::lower_bound(
                        old, std::pair{y, x}, {}, [](const KeptBlock& b) { return std::pair{b.y, b.x}; });
                    if (found != old.end() && found->x == x && found->y == y && found->key == key) {
                        result->kept[size_t(k)] = *found;
                        continue;
                    }
                }
                result->kept[size_t(k)] = blockOf(model, x, y, key);
                made[size_t(k)] = 1;
            }
        },
        settings.threads);

    auto layer = std::make_shared<terrain::contact::Layer>();
    layer->originXM = model.originXM;
    layer->originYM = model.originYM;
    layer->unitsPerMetre = terrain::visual::unitsPerMetre;
    layer->frontZ = input.frontZ;
    layer->rise = model.rise;
    layer->walkFrontM = model.walkFrontM;
    auto& stats = model.stats;
    for (size_t k = 0; k < places.size(); ++k) {
        const auto& block = result->kept[k];
        stats.made += made[k];
        stats.fragments += block.fragments;
        stats.hollows += block.hollows;
        stats.heaps += block.heaps;
        stats.stones += block.stones;
        for (size_t r = 0; r < rejections; ++r) {
            stats.rejected[r] += block.rejected[r];
        }
        if (block.rock) {
            layer->blocks.push_back(block.rock);
            stats.triangles += block.rock->loose.size();
            stats.mapBytes += bytesOf(*block.rock);
        }
        if (block.shell) {
            result->shell.push_back(block.shell);
            for (const auto& map : block.shell->strips) {
                stats.mapBytes += map.masks.size() * (sizeof map.masks[0] + sizeof map.slopes[0]);
            }
        }
        stats.blocks += block.rock || block.shell;
    }
    if (!layer->blocks.empty()) {
        result->layer = std::move(layer);
    }
    result->pieces = std::move(model.pieces);
    result->skipped = std::move(model.skipped);
    result->guarded = model.guard.outlines();
    stats.milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    result->stats = stats;
    return result;
}
} // namespace prkos::terrainContact
