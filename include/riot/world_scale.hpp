#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace riot {
// Authoring units are meters, with +Y down. Coordinates stay binary64 throughout generation.
inline constexpr double minimumPointSpacingM = 0.025;
inline constexpr double editorGridM = 0.25;
struct WorldPoint {
    double x;
    double y;
};

struct ProfileSample {
    double x;
    std::optional<double> y;
};

bool isResolvableCoordinate(double meters);
bool isHeavyProfile(std::string_view profile);
int compareIds(std::u16string_view left, std::u16string_view right);
double clampValue(double value, double lower, double upper);
// Valid authoring profiles have strictly increasing X. Endpoints are inclusive.
std::optional<double> sampleSurface(std::span<const WorldPoint> profile, double x);
std::vector<WorldPoint> mergeCollinear(std::span<const WorldPoint> points);
std::vector<ProfileSample> bridgeBay(std::span<const WorldPoint> profile, double left, double right);

struct Mount {
    std::u16string id;
    WorldPoint position;
    std::string kind = "mount";
    std::u16string justification = {};
};

struct ModulePlacement {
    std::u16string id;
    WorldPoint position;
    double rotationRad;
    std::vector<Mount> sockets;
};
// Positive angles rotate clockwise in the +Y-down world. Inputs are borrowed and results owned.
WorldPoint transformPoint(WorldPoint local, WorldPoint origin, double rotationRad);
std::vector<Mount> placedAnchors(std::span<const Mount> authored, std::span<const ModulePlacement> modules);
} // namespace riot
