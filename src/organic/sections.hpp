#pragma once
#include "riot/organic.hpp"
namespace riot::organic {
inline constexpr double gridStep = 0.065;
double profile(const Path& path, double x);
Part girder(const Path& path);
Part column(const Mount& anchor, double top);
Part shoulder(const Path& path, const Mount& anchor, double tip, double drop, bool arch, double entropy,
              double commonNeck);
bool blocked(const Ring& outline, std::span<const Bounds> boxes);
} // namespace riot::organic
