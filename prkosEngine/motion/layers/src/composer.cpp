#include "prkos/motion/layers/composer.hpp"

namespace prkos::layers {
const biped::Solved& Composer::compose(const Input& in) {
    drawn_ = placed(*body_, neutralOf(*body_, in.generated, in.box),
                    {.box = in.box, .yawDeg = in.generated.yawDeg});
    return drawn_;
}
} // namespace prkos::layers
