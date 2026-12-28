#include "atlas/rhizome/cover.hpp"
#include <utility>

namespace atlas::rhizome {
namespace math = prkos::math;

double lengthOf(const rz::Plant& plant) {
    double sum = 0;
    for (rz::BranchId id = 0; id < plant.size(); ++id) {
        sum += plant.branch(id).lengthM;
    }
    return sum;
}

Cover coverOf(const rz::Plant& plant, const rz::Surfaces& surfaces) {
    Cover out;
    const auto& appeal = plant.habitat().appeal;
    rz::Occupancy cells;
    cells.reserve(plant.rules().heightM);
    for (rz::BranchId id = 0; id < plant.size(); ++id) {
        const auto line = plant.line(id);
        for (const auto& page : line.pages) {
            if (!surfaces.valid(page.owner)) {
                continue;
            }
            const auto& patches = surfaces.shape(page.owner).patches;
            const auto& where = surfaces.placement(page.owner);
            const auto points = line.points.subspan(page.first, page.count);
            for (std::size_t k = 1; k < points.size(); ++k) {
                const auto &a = points[k - 1], &b = points[k];
                const double more = double(b.alongM) - a.alongM;
                const auto normal = a.normal.wide() + b.normal.wide();
                if (!(more > 0) || !(math::length(normal) > 1e-6)) {
                    continue;
                }
                const auto& patch = patches[a.patch];
                const auto what = appeal.at(patch.role, where.toLevel((a.at.wide() + b.at.wide()) * .5),
                                            where.turned(math::normalized(normal)));
                out.lengthM += more;
                out.onM[std::size_t(what.what)] += more;
                cells.add(page.owner, patch.region, a.at.wide(), b.at.wide(), normal, more);
            }
        }
    }
    out.repeatedM = cells.repeatedM();
    out.cells = cells.used();
    out.overflowed = cells.overflowed();
    return out;
}

std::vector<std::vector<bool>> reachable(const rz::Surfaces& surfaces, const rz::SurfaceRef& from) {
    std::vector<std::vector<bool>> out;
    for (const auto instance : surfaces.instances()) {
        out.resize(std::max(out.size(), std::size_t(instance.index) + 1));
        out[instance.index].resize(surfaces.shape(instance).patches.size());
    }
    if (!surfaces.valid(from.instance)) {
        return out;
    }
    std::vector<std::pair<rz::Instance, std::uint32_t>> open{{from.instance, from.patch}};
    const auto visit = [&](rz::Instance instance, std::uint32_t patch) {
        if (!out[instance.index][patch]) {
            out[instance.index][patch] = true;
            open.emplace_back(instance, patch);
        }
    };
    out[from.instance.index][from.patch] = true;
    while (!open.empty()) {
        const auto [instance, patch] = open.back();
        open.pop_back();
        const auto& shape = surfaces.shape(instance);
        const auto& here = shape.patches[patch];
        for (std::uint32_t b = here.border; b < here.border + here.borders; ++b) {
            const auto& border = shape.borders[b];
            if (border.twin != rz::none && surfaces.isOpen(instance, border.portal)) {
                visit(instance, shape.borders[border.twin].patch);
            }
        }
        for (const auto& contact : surfaces.contacts()) {
            const auto beside = [&](rz::Instance a, std::uint32_t borderA, rz::Instance b,
                                    std::uint32_t borderB) {
                if (contact.touching && a == instance && shape.borders[borderA].patch == patch) {
                    visit(b, surfaces.shape(b).borders[borderB].patch);
                }
            };
            beside(contact.a, contact.borderA, contact.b, contact.borderB);
            beside(contact.b, contact.borderB, contact.a, contact.borderA);
        }
    }
    return out;
}
} // namespace atlas::rhizome
