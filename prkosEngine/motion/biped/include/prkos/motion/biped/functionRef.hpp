/// @file
/// @brief Borrowed callables for the motion generators' callbacks: a ground probe, a depth test.
/// @details A generator asks its caller questions about the level while it poses the body - where the
/// ground is below a point, how deep a sphere is in a wall. `FunctionRef<R(Args...)>` refers to anything
/// that answers (a lambda, a class with a call operator) without owning or copying it, so a callback costs
/// no allocation per frame.
///
/// @code
///   using namespace prkos::biped;
///   auto floor = [](double /*x*/, double /*yNear*/) -> std::optional<double> { return 300.0; };
///   GroundQuery ground = floor;                     // borrows `floor`: it must outlive `ground`
///   std::optional<double> y = ground(120, 290);
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace prkos::biped {

template <typename Signature> class FunctionRef;

/// @brief A borrowed reference to a callable object with the signature `R(Args...)`.
/// @warning The callable must outlive every use of the reference. Passing a lambda directly as a function
/// argument is safe: it lives until the call returns. A callable with state may change it when called.
template <typename R, typename... Args> class FunctionRef<R(Args...)> {
public:
    template <typename F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, FunctionRef> &&
                 std::is_invocable_r_v<R, F&, Args...>)
    FunctionRef(
        F&& callable) // NOLINT(google-explicit-constructor): a callback is meant to be passed as itself
        : object_(const_cast<void*>(static_cast<const void*>(std::addressof(callable)))),
          call_([](void* object, Args... args) -> R {
              return (*static_cast<std::remove_reference_t<F>*>(object))(std::forward<Args>(args)...);
          }) {}

    R operator()(Args... args) const {
        return call_(object_, std::forward<Args>(args)...);
    }

private:
    void* object_;
    R (*call_)(void*, Args...);
};

/// @brief The ground below x near height `yNear` (world units, y down): its height, or none where there
/// is no ground. It may answer infinity for "none" as well; generators treat both alike.
using GroundQuery = FunctionRef<std::optional<double>(double x, double yNear)>;

/// @brief How deep a sphere (centre in the world, radius in cm) is in an obstacle, in world units:
/// > 0 inside, < 0 clear of it.
using PenetrationQuery = FunctionRef<double(math::Vec3 centre, double radiusCm)>;

/// @brief How deep a sphere (centre in the world, radius in cm) is in a surface, in cm: > 0 inside.
using DepthQuery = FunctionRef<double(math::Vec3 centre, double radiusCm)>;

} // namespace prkos::biped
