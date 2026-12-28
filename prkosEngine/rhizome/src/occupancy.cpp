#include "prkos/rhizome/occupancy.hpp"
#include <array>
#include <cmath>

namespace prkos::rhizome {
namespace {
/// Walls and floors lie at round numbers more often than not: the borders of the cells do not.
constexpr double offset = .5137;
/// A slope of 45 degrees faces one way and not now this, now that.
constexpr double upFirst = 1.05, sideFirst = 1.02;
/// So many slots are looked at for a cell before it counts as not to be found.
constexpr std::size_t mostProbes = 32;
/// So many cells one piece may cross; what is longer counts in its last. A piece is hardly ever longer than
/// one.
constexpr int mostCells = 256;

/// Which of six ways a surface faces.
std::uint64_t facing(Vec3 n) {
    const double x = std::abs(n.x) * sideFirst, y = std::abs(n.y) * upFirst, z = std::abs(n.z);
    const std::size_t axis = y >= x && y >= z ? 1 : x >= z ? 0 : 2;
    return 2 * axis + (n[axis] < 0 ? 1 : 0);
}
std::size_t hashed(Instance instance, std::uint64_t cell) {
    auto z = cell ^ ((std::uint64_t(instance.generation) << 32 | instance.index) * 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return std::size_t(z ^ (z >> 31));
}
} // namespace

void Occupancy::reserve(double heightM) {
    cellM_ = cellH * heightM;
    if (slots_.empty()) {
        slots_.resize(slots);
        owners_.reserve(64);
    }
    clear();
}
void Occupancy::clear() {
    std::ranges::fill(slots_, Slot{});
    owners_.clear();
    used_ = 0;
    overflowed_ = false;
}

std::uint64_t Occupancy::cellOf(std::uint32_t region, Vec3 at, Vec3 normal) const {
    std::uint64_t cell = std::uint64_t(region & 0xffffu) << 48 | facing(normal) << 45;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        const auto k = std::int64_t(std::floor(at[axis] / cellM_ + offset));
        cell |= (std::uint64_t(k) & 0x7fffu) << (15 * axis);
    }
    return cell;
}
/// @return The slot of a cell, or a free one where it would go; `slots` when neither is near.
std::size_t Occupancy::find(Instance instance, std::uint64_t cell) const {
    const auto first = hashed(instance, cell);
    for (std::size_t k = 0; k < mostProbes; ++k) {
        const auto at = (first + k) % slots;
        const auto& slot = slots_[at];
        if (slot.instance.index == none || (slot.cell == cell && slot.instance == instance)) {
            return at;
        }
    }
    return slots;
}
void Occupancy::put(Instance instance, std::uint64_t cell, double lengthM) {
    const auto at = find(instance, cell);
    if (at == slots || (slots_[at].instance.index == none && used_ == most)) {
        overflowed_ = true;
        return;
    }
    auto& slot = slots_[at];
    if (slot.instance.index == none) {
        slot.cell = cell;
        slot.instance = instance;
        ++used_;
        if (std::ranges::find(owners_, instance) == owners_.end()) {
            owners_.push_back(instance);
        }
    }
    slot.lengthM += float(lengthM);
}

void Occupancy::add(Instance instance, std::uint32_t region, Vec3 from, Vec3 to, Vec3 normal,
                    double lengthM) {
    if (slots_.empty() || !(lengthM > 0)) {
        return;
    }
    const auto way = to - from;
    double t = 0;
    for (int k = 0; t < 1; ++k) {
        double next = 1; // the share of the piece at which it leaves this cell
        for (std::size_t axis = 0; axis < 3 && k + 1 < mostCells; ++axis) {
            const double d = way[axis] / cellM_;
            if (std::abs(d) < 1e-9) {
                continue;
            }
            const double at = from[axis] / cellM_ + offset, now = at + d * t;
            const double border = d > 0 ? std::floor(now + 1e-9) + 1 : std::ceil(now - 1e-9) - 1;
            next = std::min(next, std::max((border - at) / d, t + 1e-9));
        }
        put(instance, cellOf(region, from + way * ((t + next) / 2), normal), lengthM * (next - t));
        t = next;
    }
}
double Occupancy::lengthAt(Instance instance, std::uint32_t region, Vec3 at, Vec3 normal) const {
    if (slots_.empty()) {
        return 0;
    }
    const auto found = find(instance, cellOf(region, at, normal));
    return found == slots ? 0 : double(slots_[found].lengthM); // of a free one: 0
}
double Occupancy::lengthM() const {
    double sum = 0;
    for (const auto& slot : slots_) {
        sum += slot.lengthM;
    }
    return sum;
}
double Occupancy::repeatedM() const {
    double sum = 0;
    for (const auto& slot : slots_) {
        sum += std::max(0., slot.lengthM - cellM_);
    }
    return sum;
}
bool Occupancy::orphaned(const Surfaces& surfaces) const {
    return std::ranges::any_of(owners_, [&](Instance owner) { return !surfaces.valid(owner); });
}
} // namespace prkos::rhizome
