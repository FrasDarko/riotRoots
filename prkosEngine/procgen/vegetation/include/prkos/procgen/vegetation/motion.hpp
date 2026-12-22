/// @file
/// @brief Assembly deformation for visible 3D surfaces.
/// @code
///   motion.advance(plant, frame, scale);
///   auto palette = motion.palette(organ, transform, length, pixels);
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/assembly.hpp"

namespace prkos::vegetation {
namespace veg = prkos::vegetation;
/// Bind the length coordinate to five controls. Models remain shared between moving organs.
void bindBlade(prkos::model::Model& model);
using BladePose = std::array<prkos::model::JointMatrix, 5>;
/// Growth of a single organ. The caller passes the existing pose for a common clock.
struct Development {
    veg::Vec2 reach;
    double open = 1;
    bool petal = false;
};
Development develop(const veg::Organ& n, const veg::Pose& pose);
/// Contract the distal controls and fold the blade towards its bud shape.
void unfurl(BladePose& palette, const Development& development, double length);
struct Motion {
    struct Spring {
        double value = 0, speed = 0;
        void advance(double target, double frequency, double dt);
    };
    struct Station {
        Spring bend, twist;
    };
    struct Blade {
        std::array<Station, 4> controls{};
    };
    void advance(const veg::Assembly& plant, veg::Frame frame, double scale);
    BladePose palette(size_t organ, const prkos::model::JointMatrix& base, double length,
                      double pixels) const;

private:
    std::array<Blade, 67> blades{};
    Spring head{};
    double time = -1, wind = 0, touch = 0, lastScale = 0;
};
} // namespace prkos::vegetation
