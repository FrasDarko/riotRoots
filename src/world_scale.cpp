#include "riot/world_scale.hpp"
#include "riot/local_seed.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace riot {
bool is_resolvable_coordinate(double meters) {
    return std::isfinite(meters) &&
           std::abs(meters) * std::numeric_limits<double>::epsilon() < minimum_point_spacing_m / 2;
}

bool is_heavy_profile(std::string_view profile) {
    return profile == "viaduct";
}

int compare_ids(std::u16string_view left, std::u16string_view right) {
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

double clamp_value(double value, double lower, double upper) {
    if (std::isnan(value) || std::isnan(lower) || std::isnan(upper)) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    // JavaScript max prefers +0 and min prefers -0 on a signed-zero tie.
    double bounded = std::max(lower, value);
    if (lower == 0 && value == 0 && !std::signbit(value)) {
        bounded = 0.0;
    }
    if (bounded == 0 && upper == 0 && std::signbit(bounded)) {
        return -0.0;
    }
    return std::min(upper, bounded);
}

std::optional<double> sample_surface(std::span<const WorldPoint> profile, double x) {
    for (std::size_t i = 1; i < profile.size(); ++i) {
        const auto& start = profile[i - 1];
        const auto& end = profile[i];
        if (start.x <= x && x <= end.x) {
            return start.y + (end.y - start.y) * (x - start.x) / (end.x - start.x);
        }
    }
    return std::nullopt;
}

std::vector<WorldPoint> merge_collinear(std::span<const WorldPoint> points) {
    // The legacy cutoff is twice the triangle area in square meters, independent of screen scale.
    constexpr double area_tolerance = 1e-8;
    std::vector<WorldPoint> line;
    for (auto point : points) {
        while (line.size() >= 2) {
            const auto& a = line[line.size() - 2];
            const auto& b = line.back();
            const auto area = (b.y - a.y) * (point.x - b.x) - (point.y - b.y) * (b.x - a.x);
            if (std::abs(area) > area_tolerance) {
                break;
            }
            line.pop_back();
        }
        line.push_back(point);
    }
    return line;
}

std::vector<ProfileSample> bridge_bay(std::span<const WorldPoint> profile, double left, double right) {
    std::vector<ProfileSample> result{{left, sample_surface(profile, left)}};
    for (auto point : profile) {
        if (left < point.x && point.x < right) {
            result.push_back({point.x, point.y});
        }
    }
    result.push_back({right, sample_surface(profile, right)});
    return result;
}

WorldPoint transform_point(WorldPoint local, WorldPoint origin, double rotation_rad) {
    const double cosine = std::cos(rotation_rad);
    const double sine = std::sin(rotation_rad);
    return {origin.x + cosine * local.x - sine * local.y, origin.y + sine * local.x + cosine * local.y};
}

std::vector<Mount> placed_anchors(std::span<const Mount> authored, std::span<const ModulePlacement> modules) {
    std::vector<Mount> result(authored.begin(), authored.end());
    for (const auto& module : modules) {
        for (const auto& socket : module.sockets) {
            result.push_back({mount_id(module.id, socket.id),
                              transform_point(socket.position, module.position, module.rotation_rad)});
        }
    }
    return result;
}
} // namespace riot
