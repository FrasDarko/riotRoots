// A contact layer (TileRequest::contact) in one tile of the painter (private): which faces have maps here,
// the channels at a pixel, where a face is gone, and the loose triangles seen there and over the rock.
#pragma once
#include "painterBuffers.hpp"
#include "painterScene.hpp"

#include "prkos/procgen/terrain/contactLayer.hpp"

#include <array>

namespace prkos::terrain::paint {
/// A layer over one tile. Cheap to make: a tile far from every contact finds nothing and is painted as if
/// there were no layer.
class ContactTile {
public:
    /// @param pixelsPerUnit The tile's scale; ox, oy its corner, w, h its size in pixels.
    ContactTile(const contact::Layer* layer, const PreparedScene::Data& data, PaintContext::Buffers& buffers,
                double pixelsPerUnit, double ox, double oy, int w, int h);
    /// Neighbourhood queries can reach beyond the current tile.
    bool hasLayer() const {
        return layer && !layer->blocks.empty();
    }
    /// Whether any face of the tile has a map, whether anything loose lies in it.
    bool faces() const {
        return anyFace;
    }
    bool loose() const {
        return anyLoose;
    }
    /// The channels at the pixel centred at (wx, wy) units, on a face at depth z.
    contact::Sample at(const FaceInfo& face, double wx, double wy, double z) const;
    /// Whether this face is gone at a pixel of the tile (only when loose()).
    bool goneAt(size_t pixel, const FaceInfo& face) const {
        const GonePixel& g = (*gone)[pixel];
        return g.prism == face.prism && g.slot == face.slot;
    }
    /// How deep a break is taken to be where no triangle of it was met (between two of them), units.
    double unseenDepth() const;
    /// How much of the fine relief shows at this scale.
    double detail() const {
        return fine;
    }

private:
    void drawLoose(const contact::Block& block, PaintContext::Buffers& buffers, double ox, double oy, int w,
                   int h);
    /// `take(pixel, weights of the three corners)` for every pixel whose centre a triangle covers.
    template <class Take>
    static void cover(const std::array<double, 3>& x, const std::array<double, 3>& y, int w, int h,
                      Take&& take);
    const contact::Layer* layer{};
    const std::vector<GonePixel>* gone{};
    double scale{}, fine{};
    int taps{1}; ///< Samples across a pixel, so that a zoomed-out tile averages what it covers.
    bool anyFace{}, anyLoose{};
};
} // namespace prkos::terrain::paint
