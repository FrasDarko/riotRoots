// Private geometry pass shared by the high resolution depth buffer and the shadow lattice.
#pragma once
#include "painterInternal.hpp"
#include "surfaceFinish.hpp"

namespace prkos::terrain::paint {
class ContactTile;
struct BedCut {
    double depth{}, fresh{}, rim{}, lens{};
};
struct Hairline {
    double depth{}, value{};
};
Hairline bedJoint(const Finish& finish, double x, double y, double dip, double pixel);
double bedBreak(const Finish& finish, double x, int bed);
BedCut cutInBed(const Finish& finish, int bed, double x, double above);
/// Chip the exposed lower outline of an unambiguous plate in the renderer's copy only.
bool cutPlate(const PreparedScene::Data& d, size_t index, const scene::Prism& src, scene::Prism& result);
/// Triangulated relief is clipped by the actual owners of the raster, including openings.
void sculpt(const PreparedScene::Data& d, const Target& target, double scale, double ox, double oy,
            const ContactTile& contacts);
/// Rear rock exposed to the outside, excluding cave interiors and side walls.
bool exposedRib(const PreparedScene::Data& d, const FaceInfo& face, double x, double y);
} // namespace prkos::terrain::paint
