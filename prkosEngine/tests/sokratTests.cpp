// engine.sokrat.*: the decisions SOKRAT takes while a level plays, without a window or a GPU.
//
//     sokrat_tests <rule>
#include "prkos/sokrat/coverage.hpp"
#include "prkos/sokrat/samples.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::sokrat;
void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

/// The pieces and the rest of a cover are the wanted cells, each once, and each cell is taken by the first
/// source that reaches it.
void checkCover(const Cells& wanted, std::span<const Source> sources, const Cover& cover) {
    std::int64_t sum = 0;
    for (const Piece& piece : cover.pieces) {
        sum += piece.cells.area();
    }
    for (const Cells& rest : cover.rest) {
        sum += rest.area();
    }
    require(sum == wanted.area(), "The parts of a cover do not add up to what was wanted");
    for (int y = wanted.y0; y < wanted.y1; y++) {
        for (int x = wanted.x0; x < wanted.x1; x++) {
            const Cells cell{x, y, x + 1, y + 1};
            int times = 0, by = -1;
            for (const Piece& piece : cover.pieces) {
                if (!piece.cells.meet(cell).empty()) {
                    times++;
                    by = int(piece.id);
                }
            }
            for (const Cells& rest : cover.rest) {
                times += !rest.meet(cell).empty();
            }
            require(times == 1, "A cell is covered " + std::to_string(times) + " times");
            int first = -1;
            for (const Source& source : sources) {
                if (first < 0 && !source.cells.meet(cell).empty()) {
                    first = int(source.id);
                }
            }
            require(by == first, "A cell is not covered by the first source that reaches it");
        }
    }
}
void coverage() {
    Cover cover;
    coverFrom({0, 0, 8, 8}, {}, cover);
    require(cover.pieces.empty() && cover.rest == std::vector<Cells>{{0, 0, 8, 8}},
            "Without a source everything stays uncovered");
    const std::array<Source, 2> whole{{{{-8, -8, 16, 16}, 3}, {{0, 0, 8, 8}, 4}}};
    coverFrom({0, 0, 8, 8}, whole, cover);
    require(cover.rest.empty() && cover.pieces == std::vector<Piece>{{{0, 0, 8, 8}, 3}},
            "The first source that holds all of it covers it alone");
    coverFrom({4, 4, 4, 9}, whole, cover);
    require(cover.rest.empty() && cover.pieces.empty(), "Nothing wanted, nothing covered");
    // negative places, sources that overlap each other, touch the edge or miss it
    std::mt19937 random(7);
    const auto pick = [&](int from, int to) { return std::uniform_int_distribution(from, to)(random); };
    for (int round = 0; round < 400; round++) {
        const int x = pick(-20, 4), y = pick(-20, 4);
        const Cells wanted{x, y, x + pick(1, 12), y + pick(1, 12)};
        std::vector<Source> sources;
        for (int i = 0, n = pick(0, 7); i < n; i++) {
            const int sx = pick(-24, 14), sy = pick(-24, 14);
            sources.push_back({{sx, sy, sx + pick(0, 14), sy + pick(0, 14)}, std::uint32_t(i)});
        }
        coverFrom(wanted, sources, cover);
        checkCover(wanted, sources, cover);
    }
}

void samples() {
    Samples none;
    require(none.percentile(.99) == 0 && none.largest() == 0 && none.shareAbove(1) == 0,
            "No samples, no values");
    Samples s(100);
    for (int i = 130; i >= 1; i--) { // the last 30 come too late
        s.add(i);
    }
    require(s.count() == 100 && s.dropped() == 30, "A full store counts what it drops");
    require(s.percentile(0) == 31 && s.percentile(1) == 130 && s.largest() == 130, "The ends of the samples");
    require(s.percentile(.5) == 80 && s.percentile(.99) == 129, "The nearest rank of a percentile");
    require(std::abs(s.shareAbove(120) - .1) < 1e-12, "The share above a limit");
}
} // namespace

int main(int argc, char** argv) {
    const std::map<std::string, void (*)()> rules{{"coverage", coverage}, {"samples", samples}};
    try {
        const auto rule = rules.find(argc > 1 ? argv[1] : "");
        require(rule != rules.end(), "usage: sokrat_tests <rule>");
        rule->second();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
