#include "riot/geometry/worldScale.hpp"
#include "riot/core/localSeed.hpp"
#include "riot/geometry/walkContact.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace riot {
bool isResolvableCoordinate(double meters) {
    return std::isfinite(meters) &&
           std::abs(meters) * std::numeric_limits<double>::epsilon() < minimumPointSpacingM / 2;
}

bool isHeavyProfile(std::string_view profile) {
    return profile == "viaduct";
}

int compareIds(std::u16string_view left, std::u16string_view right) {
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

double clampValue(double value, double lower, double upper) {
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

bool insidePolygon(WorldPoint p, std::span<const WorldPoint> ring) {
    bool hit = false;
    for (size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        auto a = ring[j], b = ring[i];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            hit = !hit;
        }
    }
    return hit;
}

std::optional<double> sampleSurface(std::span<const WorldPoint> profile, double x) {
    for (std::size_t i = 1; i < profile.size(); ++i) {
        const auto& start = profile[i - 1];
        const auto& end = profile[i];
        if (start.x <= x && x <= end.x) {
            return start.y + (end.y - start.y) * (x - start.x) / (end.x - start.x);
        }
    }
    return std::nullopt;
}
double profileHeight(std::span<const WorldPoint> profile, double x) {
    if (x <= profile.front().x) {
        return profile.front().y;
    }
    if (x >= profile.back().x) {
        return profile.back().y;
    }
    const auto right = std::lower_bound(profile.begin() + 1, profile.end(), x,
                                        [](auto p, double station) { return p.x < station; });
    // Interpolating even an endpoint can lose a low-order bit after subtracting a steep elevation.
    if (right->x == x) {
        return right->y;
    }
    return *sampleSurface(std::span(right - 1, 2), x);
}

std::optional<WalkContact> walkContact(std::span<const WorldPoint> profile, double x) {
    for (size_t i = 1; i < profile.size(); ++i) {
        auto a = profile[i - 1], b = profile[i];
        if (b.x < a.x) {
            std::swap(a, b);
        }
        if (a.x == b.x || x < a.x || x > b.x) {
            continue;
        }
        const std::array segment{a, b};
        const auto length = std::hypot(b.x - a.x, b.y - a.y);
        const double height = x == a.x ? a.y : x == b.x ? b.y : *sampleSurface(segment, x);
        return WalkContact{{x, height}, {(b.y - a.y) / length, (a.x - b.x) / length}, i - 1};
    }
    return {};
}
std::vector<WorldPoint> mergeCollinear(std::span<const WorldPoint> points) {
    // The legacy cutoff is twice the triangle area in square meters, independent of screen scale.
    constexpr double areaTolerance = 1e-8;
    std::vector<WorldPoint> line;
    for (auto point : points) {
        while (line.size() >= 2) {
            const auto& a = line[line.size() - 2];
            const auto& b = line.back();
            const auto area = (b.y - a.y) * (point.x - b.x) - (point.y - b.y) * (b.x - a.x);
            if (std::abs(area) > areaTolerance) {
                break;
            }
            line.pop_back();
        }
        line.push_back(point);
    }
    return line;
}

std::vector<ProfileSample> bridgeBay(std::span<const WorldPoint> profile, double left, double right) {
    std::vector<ProfileSample> result{{left, sampleSurface(profile, left)}};
    for (auto point : profile) {
        if (left < point.x && point.x < right) {
            result.push_back({point.x, point.y});
        }
    }
    result.push_back({right, sampleSurface(profile, right)});
    return result;
}

WorldPoint transformPoint(WorldPoint local, WorldPoint origin, double rotationRad) {
    const double cosine = std::cos(rotationRad);
    const double sine = std::sin(rotationRad);
    return {origin.x + cosine * local.x - sine * local.y, origin.y + sine * local.x + cosine * local.y};
}

std::vector<Mount> placedAnchors(std::span<const Mount> authored, std::span<const ModulePlacement> modules) {
    // Authored bearings keep their metadata. Socket instances inherit position and stable pair identity.
    std::vector<Mount> result(authored.begin(), authored.end());
    for (const auto& module : modules) {
        for (const auto& socket : module.sockets) {
            result.push_back({mountId(module.id, socket.id),
                              transformPoint(socket.position, module.position, module.rotationRad)});
        }
    }
    return result;
}
} // namespace riot
