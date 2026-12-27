/// @file
/// @brief A case the director can be in: something that says, step by step, what the camera shows.
/// @details Play is one (`ActiveGameplay`), a measured trip another (`Route`). A directed scene is one
/// more: it derives from `Shot` and is given to `Director::stage`.
///
/// @code
///   struct StandStill : Shot {
///       Framing frame(const Moment& now) override { return {now.subject.feet, 12}; }
///   };
///   director.stage(std::make_shared<StandStill>());      // until director.stage(nullptr)
/// @endcode
#pragma once
#include "director/framing.hpp"

namespace seedAndSprocket::director {
class Shot {
public:
    virtual ~Shot() = default;
    /// @brief Asked once for every simulation step, in their order. What it returns is shown as it is, so a
    /// shot is as smooth as it makes itself.
    virtual Framing frame(const Moment& now) = 0;
};
} // namespace seedAndSprocket::director
