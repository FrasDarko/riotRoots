// A side face near a joint with its fields (private): made in block.cpp, carried on to heaps and stones in
// loose.cpp.
#pragma once
#include "distanceField.hpp"
#include "model.hpp"

namespace prkos::terrainContact {
/// What a seed of a strip's field stands for.
struct Source {
    Joint joint{};
    Geology rock;
    double open{1}; ///< Piece::open.
};
struct Strip {
    bool onRock{}, walk{};
    int owner{};
    struct Column {
        WorldPoint at, outward;
    };
    std::vector<Column> columns;
    int firstRow{};
    Chart chart; ///< u along the edge, v the depth behind the front; negative rows run over the front face.
    std::vector<Seed> seeds;
    std::vector<Source> sources; ///< By seed.
    /// What covers a cell that is no part of the surface: the depths it begins and ends at, and whether a
    /// joint runs along it.
    struct Cover {
        float from{}, to{};
        bool joint{};
    };
    std::vector<Cover> covers; ///< By cell.
    const Ledge* ledge{};      ///< The rock's own, when it leans.
    /// Where the rock over a column has broken back from the shell: things stand under it only as far as it
    /// has.
    struct Break {
        int face{}; ///< Index into Model::faces.
        double breakM{}, retreatM{};
    };
    std::vector<std::vector<Break>> breaks; ///< Per column of a shell; empty on the rock.

    std::vector<Nearest> near;
    std::vector<float> sediment, pocket;
    size_t index(int i, int j) const {
        return chart.index(i, j);
    }
    /// A point of it, `heightM` above the surface.
    Point3 point(int i, double v, double heightM = 0) const {
        const auto& c = columns[size_t(i)];
        const double lean = ledge ? ledge->lean(c.at.x, v) : 0;
        return v >= 0 || onRock
                   ? Point3{c.at.x + lean + c.outward.x * heightM, c.at.y + c.outward.y * heightM, v}
                   : Point3{c.at.x + c.outward.x * v, c.at.y + c.outward.y * v, -heightM};
    }
};
/// The heaps and the stones on a strip, those inside `core`.
void addLoose(const Model& model, const Bounds& core, const Strip& strip,
              std::span<const std::uint32_t> pieces, terrain::contact::Block& block, KeptBlock& kept);
} // namespace prkos::terrainContact
