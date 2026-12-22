/// @file
/// @brief Assembly-only deformation. Call Motion::advance before requesting the palette for a blade.
#pragma once
#include "prkos/procgen/vegetation/assembly.hpp"

namespace nursery {
namespace veg = prkos::vegetation;
/// Bind the length coordinate to five controls. Models remain shared between moving organs.
void bindBlade(prkos::model::Model& model);
using BladePose = std::array<prkos::model::JointMatrix, 5>;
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
} // namespace nursery