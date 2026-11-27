#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace riot {
// Authoring units are meters, with +Y down. Coordinates stay binary64 throughout generation.
inline constexpr double minimum_point_spacing_m = 0.025;
inline constexpr double editor_grid_m = 0.25;
struct WorldPoint {
    double x;
    double y;
};

struct ProfileSample {
    double x;
    std::optional<double> y;
};

bool is_resolvable_coordinate(double meters);
bool is_heavy_profile(std::string_view profile);
int compare_ids(std::u16string_view left, std::u16string_view right);
double clamp_value(double value, double lower, double upper);
// Valid authoring profiles have strictly increasing X. Endpoints are inclusive.
std::optional<double> sample_surface(std::span<const WorldPoint> profile, double x);
std::vector<WorldPoint> merge_collinear(std::span<const WorldPoint> points);
std::vector<ProfileSample> bridge_bay(std::span<const WorldPoint> profile, double left, double right);

struct Mount {
    std::u16string id;
    WorldPoint position;
    std::string kind = "mount";
    std::u16string justification = {};
};

struct ModulePlacement {
    std::u16string id;
    WorldPoint position;
    double rotation_rad;
    std::vector<Mount> sockets;
};
// Positive angles rotate clockwise in the +Y-down world. Inputs are borrowed and results owned.
WorldPoint transform_point(WorldPoint local, WorldPoint origin, double rotation_rad);
std::vector<Mount> placed_anchors(std::span<const Mount> authored, std::span<const ModulePlacement> modules);
} // namespace riot
