/// @file
/// @brief A seed pod as the animation prototype draws it, generated as a small 3D model.
/// @details The prototype's `drawBalls` paints a pod as a husk longer than wide (its length the physics'
/// circle), lit from above, with a stem at one end. `seedModel` builds that husk as an ellipsoid whose
/// width is two thirds of its length, with the stem as two short curved rods, centred on the origin
/// with its long axis along +X. One joint (`root`), flat colours, no images: a game turns it with the
/// seed's spin by one matrix and draws as many instances as there are seeds.
///
/// Pure and deterministic. A few hundred triangles; make it once per kind of seed.
///
/// @code
///   using namespace prkos;
///   model::Model pod = figures::seedModel(12);                    // a 12 cm pod
///   paint::ModelHandle handle = painter.uploadModel(pod);         // once
/// @endcode
#pragma once
#include "prkos/model/model.hpp"

#include <cstdint>

namespace prkos::figures {

/// @brief The colours of a seed pod (sRGB, 0xRRGGBB).
struct SeedLook {
    std::uint32_t husk = 0x9c8a45;
    std::uint32_t stem = 0x5a4a1e;
    float roughness = 0.8f;
};

/// @brief A pod `lengthCm` long (its husk, without the stem): the origin at its centre, its long axis
/// along +X, its stem toward +X and up (+Y).
/// @pre `lengthCm` is positive.
model::Model seedModel(double lengthCm, const SeedLook& look = {});

} // namespace prkos::figures
