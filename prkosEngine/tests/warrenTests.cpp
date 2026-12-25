// engine.warren.*: levels of grown houses (prkos/procgen/warren), without a graphics card.
//   rules   <profile.json> <weak.json>: a profile that jumps too low is refused; over several seeds the same
//   seed gives the same warren; rooms share no space but across a corner;
//           sizes, joints and floors vary; every room is reached; the ways between a house's ends are long;
//           buried houses lie under the ones above, and rock lies over them
//   write   <profile.json> <level.json> [seed]: makes a level of one (how
//   assets/levels/demos/lantern-hall.json is made)
#include "prkos/level/warrenLevel.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace wr = prkos::warren;
namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}
wr::Warren some(const prkos::profile::MovementProfile& her, wr::Options& options) {
    // a seed that finds no arrangement says so; the next one is as good
    for (int tries = 0;; ++tries) {
        try {
            return wr::generate(her, options);
        } catch (const std::runtime_error& error) {
            std::printf("  seed %u: %s\n", options.seed, error.what());
            require(tries < 40, "forty seeds in a row gave nothing");
            ++options.seed;
        }
    }
}
void report(const wr::Warren& w, std::uint32_t seed) {
    std::map<wr::JointKind, int> kinds;
    for (const auto& joint : w.joints) {
        ++kinds[joint.kind];
    }
    std::printf("  seed %u: %zu houses, %zu rooms (doors %d, hatches %d, corners %d, ramps %d), %zu tunnels, "
                "%zu platforms, %zu hops, %zu lamps\n",
                seed, w.houses.size(), w.rooms.size(), kinds[wr::JointKind::Door],
                kinds[wr::JointKind::Hatch], kinds[wr::JointKind::Corner], kinds[wr::JointKind::Ramp],
                w.tunnels.size(), w.platforms.size(), w.hops.size(), w.lamps.size());
    for (const auto& house : w.houses) {
        std::printf("    %-12s %2zu rooms, x %.1f to %.1f, y %.1f to %.1f%s\n", house.name.c_str(),
                    house.count, house.bounds.left, house.bounds.right, house.bounds.top, house.bounds.bottom,
                    house.buried ? ", buried" : "");
    }
    for (const auto& note : w.notes) {
        std::printf("    note: %s\n", note.c_str());
    }
}
double rockAt(const prkos::Path& line, double x) {
    for (std::size_t k = 0; k + 1 < line.points.size(); ++k) {
        const auto a = line.points[k], b = line.points[k + 1];
        if (x >= a.x && x <= b.x) {
            return a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
        }
    }
    return 1e9;
}

void check(const wr::Warren& w, const wr::Options& options) {
    std::set<std::pair<std::size_t, std::size_t>> across;
    std::vector<std::vector<std::size_t>> next(w.rooms.size());
    std::set<wr::JointKind> kinds;
    for (const auto& joint : w.joints) {
        kinds.insert(joint.kind);
        next[joint.a].push_back(joint.b);
        next[joint.b].push_back(joint.a);
        if (joint.kind == wr::JointKind::Corner) {
            across.insert(std::minmax(joint.a, joint.b));
        }
    }
    require(kinds.size() == 4, "all four ways of joining rooms are used");
    for (std::size_t i = 0; i < w.rooms.size(); ++i) {
        for (std::size_t j = i + 1; j < w.rooms.size(); ++j) {
            const auto &a = w.rooms[i].bounds, &b = w.rooms[j].bounds;
            const double x = std::min(a.right, b.right) - std::max(a.left, b.left),
                         y = std::min(a.bottom, b.bottom) - std::max(a.top, b.top);
            require((x > 1e-3 && y > 1e-3) == across.contains({i, j}),
                    prkos::idText(w.rooms[i].id) + " and " + prkos::idText(w.rooms[j].id) +
                        " share space just when they join across a corner");
        }
    }
    int level = 0, doors = 0;
    for (const auto& joint : w.joints) {
        if (joint.kind == wr::JointKind::Door) {
            ++doors;
            level += std::abs(w.rooms[joint.a].bounds.bottom - w.rooms[joint.b].bounds.bottom) < 1e-6;
        }
    }
    require(2 * level < doors, "most doors lead to a floor of another height");
    std::size_t buried = 0;
    for (std::size_t h = 0; h < w.houses.size(); ++h) {
        const auto& house = w.houses[h];
        std::map<std::size_t, int> far{{house.entrance, 1}};
        std::vector<std::size_t> queue{house.entrance};
        for (std::size_t i = 0; i < queue.size(); ++i) {
            for (const std::size_t to : next[queue[i]]) {
                if (far.emplace(to, far[queue[i]] + 1).second) {
                    queue.push_back(to);
                }
            }
        }
        require(queue.size() == house.count, "every room of " + house.name + " is reached");
        require(int(house.count) >= options.fewestRooms && int(house.count) <= options.mostRooms,
                "as many rooms as asked for in " + house.name);
        std::set<std::pair<int, int>> sizes;
        double widest = 0;
        for (std::size_t k = house.first; k < house.first + house.count; ++k) {
            const auto& b = w.rooms[k].bounds;
            widest = std::max(widest, b.right - b.left);
            sizes.insert(
                {int(std::lround(5 * (b.right - b.left))), int(std::lround(5 * (b.bottom - b.top)))});
        }
        require(widest > 20, "a hall wider than 20 m in " + house.name);
        require(sizes.size() * 10 >= house.count * 7, "few rooms of one size in " + house.name);
        if (!house.buried) {
            require(far[house.exit] >= options.routeRooms, "a long way through " + house.name);
            continue;
        }
        ++buried;
        const auto over = std::ranges::any_of(w.houses, [&](const wr::House& upper) {
            return !upper.buried && upper.bounds.left < house.bounds.right &&
                   upper.bounds.right > house.bounds.left && upper.bounds.bottom < house.bounds.bottom;
        });
        require(over, house.name + " lies under a house");
        for (std::size_t k = house.first; k < house.first + house.count; ++k) {
            const auto& b = w.rooms[k].bounds;
            for (double x = b.left; x <= b.right; x += .5) {
                require(rockAt(w.ground, x) < b.top - 1, "rock lies over " + prkos::idText(w.rooms[k].id));
            }
        }
    }
    require(buried + 1 >= std::size_t(options.houses), "a house is dug under nearly each one above");
}
} // namespace

int main(int argc, char** argv) try {
    const std::string which = argc > 2 ? argv[1] : "";
    if (argc < 4 || (which != "rules" && which != "write")) {
        std::fprintf(stderr, "usage: warren_tests rules <profile.json> <weak.json>\n"
                             "       warren_tests write <profile.json> <level.json> [seed]\n");
        return 2;
    }
    const auto her = prkos::profile::load(argv[2]);
    if (which == "write") {
        wr::Options options;
        options.seed = argc > 4 ? std::uint32_t(std::stoul(argv[4])) : 1;
        const auto made = some(her, options);
        report(made, options.seed);
        prkos::warrenLevel(made, options).save(argv[3]);
        return 0;
    }
    bool refused = false;
    try {
        wr::generate(prkos::profile::load(argv[3]), {});
    } catch (const std::invalid_argument&) {
        refused = true;
    }
    require(refused, "a character that cannot jump onto a platform she walks under is refused");
    std::uint32_t seed = 1;
    for (int k = 0; k < 4; ++k, ++seed) {
        wr::Options options;
        options.seed = seed;
        const auto begin = std::chrono::steady_clock::now();
        const auto made = some(her, options);
        std::printf(
            "  %.0f ms\n",
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
        seed = options.seed;
        report(made, seed);
        check(made, options);
        require(prkos::warrenLevel(made, options).serialize() ==
                    prkos::warrenLevel(wr::generate(her, options), options).serialize(),
                "the same seed gives the same level");
    }
    std::puts("engine.warren.rules: passed");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.warren FAILED: %s\n", error.what());
    return 1;
}
