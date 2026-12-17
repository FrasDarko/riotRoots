/// @file
/// @brief The one question moving things ask a level: is this point inside it?
/// @details A level is a 2D profile, x to the right and y downwards, in the caller's length unit
/// (characters use game units of 4 cm). `SolidQuery` refers to anything that answers the question: a
/// `SolidMap`, a terrain's collider, a lambda in a test. It owns nothing.
///
/// @code
///   prkos::collision::SolidMap map(1200, 400, 2);
///   map.fill(polygons);
///   double depth = *prkos::collision::rayDistance(map, {x, y}, {0, 1}, 60);   // SolidMap converts itself
///
///   auto floor = [](double, double y) { return y >= 100; };                    // or any callable
///   auto top = prkos::collision::surfaceOnLine(floor, {x, 90}, {0, -1}, 16, 24);
/// @endcode
#pragma once
#include <memory>
#include <type_traits>

namespace prkos::collision {

/// @brief A borrowed reference to a callable object `bool(double x, double y)` (a class with a call
/// operator, a lambda): true inside the level.
/// @warning The callable must outlive every use of the query. Passing a temporary lambda directly as a
/// function argument is safe: it lives until the call returns.
class SolidQuery {
public:
    template <typename F>
        requires(std::is_class_v<F> && !std::is_same_v<F, SolidQuery> &&
                 std::is_invocable_r_v<bool, const F&, double, double>)
    SolidQuery(
        const F& callable) // NOLINT(google-explicit-constructor): a query is meant to be passed as its source
        : object_(std::addressof(callable)), call_([](const void* object, double x, double y) -> bool {
              return (*static_cast<const F*>(object))(x, y);
          }) {}

    /// @return True when (x, y) is inside the level.
    bool operator()(double x, double y) const {
        return call_(object_, x, y);
    }

private:
    const void* object_;
    bool (*call_)(const void*, double, double);
};

} // namespace prkos::collision
