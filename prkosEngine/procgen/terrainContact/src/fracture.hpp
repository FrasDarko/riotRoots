// Rock broken to pieces round a joint (private): the pattern the pieces follow, which of them are loose and
// which are gone, and how far behind the face the rock now begins.
#pragma once
#include "model.hpp"

#include <map>
#include <memory>

namespace prkos::terrainContact {
/// A piece of the pattern: a convex part of the face.
struct Shard {
    /// Whole: still the face itself. Buried: inside a building, where nothing is seen.
    enum class State : std::uint8_t { Whole, Buried, Loosened, Gone };
    std::vector<WorldPoint> outline;
    WorldPoint middle;
    double innerM{}; ///< From the middle to the nearest edge.
    std::uint32_t id{};
    State state{};
    /// The plane of its front: how far behind the face at the middle, and what is gained per metre.
    double behindM{}, slopeX{}, slopeY{};
    double deepestM{}; ///< No rock is taken from further behind the face.
    bool broken() const {
        return state == State::Loosened || state == State::Gone;
    }
    double behindAt(WorldPoint p) const {
        return behindM + slopeX * (p.x - middle.x) + slopeY * (p.y - middle.y);
    }
};

/// The pattern on one flat face.
/// @details Large cells lie on a lattice fixed in the level, longer along the rock's plates; near a joint
/// each is split across its length again and again, the nearer the smaller. What a point of the face belongs
/// to depends on the level and on the joints within reachBreakM alone, so every block finds the same.
class Fracture {
public:
    /// @param pieces The joints on this face that may reach what will be asked for.
    Fracture(const Model& model, int face, std::span<const std::uint32_t> pieces);
    /// @return How far behind the face the rock begins at a point, 0 where the face is whole.
    double behind(WorldPoint p);
    /// The pieces and the inside of the break in `core`, as loose triangles, and where the face is gone.
    void emit(const Bounds& core, terrain::contact::Block& block, KeptBlock& kept);

private:
    struct Near {
        const Piece* piece{};
        double distanceM{1e9};
    };
    struct Split { ///< What lies on the side `normal` points to is the second half.
        WorldPoint at, normal;
        int first{-1}, second{-1}; ///< The halves; -1: not split, `shard` is what is left.
        int shard{-1};
    };
    struct Cell {
        std::vector<Split> splits;
        std::vector<Shard> shards;
    };
    Near nearest(WorldPoint p) const;
    WorldPoint seedOf(int i, int j) const; ///< On the lattice.
    std::pair<int, int> cellAt(WorldPoint p) const;
    const Cell& cell(int i, int j);
    const Shard& at(WorldPoint p);
    int split(Cell& into, std::vector<WorldPoint> outline, std::uint32_t id, int depth) const;
    Shard shardOf(std::vector<WorldPoint> outline, std::uint32_t id) const;
    void emit(const Shard& shard, terrain::contact::Block& block);
    double U(std::uint32_t id, std::uint32_t channel) const {
        return m.traces.cell(std::int32_t(id), 0, channel);
    }

    const Model& m;
    const FlatFace& face;
    WorldPoint along;                 ///< The direction of the plates.
    std::vector<const Piece*> joints; ///< One about every ten centimetres.
    std::map<std::pair<int, int>, Cell> cells;
};

/// The broken faces round one block.
class Fractures {
public:
    explicit Fractures(const Model& model) : m(model) {}
    /// A joint on a face that may reach the block; all of them before anything is asked.
    void add(int face, std::uint32_t piece) {
        pieces[face].push_back(piece);
    }
    /// @return Fracture::behind() on a face of the model.
    double behind(int face, WorldPoint p) {
        Fracture* f = on(face);
        return f ? f->behind(p) : 0;
    }
    void emit(const Bounds& core, terrain::contact::Block& block, KeptBlock& kept) {
        for (const auto& [face, _] : pieces) {
            on(face)->emit(core, block, kept);
        }
    }

private:
    Fracture* on(int face) {
        const auto found = pieces.find(face);
        if (found == pieces.end()) {
            return nullptr;
        }
        auto& made = fractures[face];
        if (!made) {
            made = std::make_unique<Fracture>(m, face, found->second);
        }
        return made.get();
    }
    const Model& m;
    std::map<int, std::vector<std::uint32_t>> pieces;
    std::map<int, std::unique_ptr<Fracture>> fractures;
};
} // namespace prkos::terrainContact
