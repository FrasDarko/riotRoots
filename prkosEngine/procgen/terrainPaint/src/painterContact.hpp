// A contact layer (TileRequest::contact) in one tile of the painter (private): which faces have maps here,
// the channels and the broken face at a pixel, and the heaps and stones drawn over the rock.
#pragma once
#include "painterBuffers.hpp"
#include "painterScene.hpp"

#include "prkos/procgen/terrain/contactLayer.hpp"

#include <array>

namespace prkos::terrain::paint {
/// What a contact layer makes of one pixel of a face.
struct ContactPixel {
    contact::Sample sample;
    double back{};             ///< How far behind its face the rock now stands, units.
    double slopeX{}, slopeY{}; ///< Of the broken face: depth gained per unit to the right and down.
};

/// A layer over one tile. Cheap to make: a tile far from every contact finds nothing and is painted as if
/// there were no layer.
class ContactTile {
public:
    /// @param pixelsPerUnit The tile's scale; ox, oy its corner, w, h its size in pixels.
    ContactTile(const contact::Layer* layer, const PreparedScene::Data& data, PaintContext::Buffers& buffers,
                double pixelsPerUnit, double ox, double oy, int w, int h);
    /// Whether any face of the tile has a map, whether anything loose lies in it.
    bool faces() const {
        return anyFace;
    }
    bool loose() const {
        return anyLoose;
    }
    /// The layer at the pixel centred at (wx, wy) units, on a face at depth z.
    ContactPixel at(const FaceInfo& face, double wx, double wy, double z) const;
    /// How much of the fine relief shows at this scale.
    double detail() const {
        return fine;
    }

private:
    void drawLoose(const contact::Block& block, PaintContext::Buffers& buffers, double ox, double oy, int w,
                   int h);
    const contact::Layer* layer{};
    double scale{}, fine{};
    int taps{1}; ///< Samples across a pixel, so that a zoomed-out tile averages what it covers.
    bool anyFace{}, anyLoose{};
};
} // namespace prkos::terrain::paint
