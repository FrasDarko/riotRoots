#include "studio/studio.hpp"
#include <algorithm>
#include <stdexcept>

namespace nursery {
void Studio::open(const std::filesystem::path& path) {
    species = veg::load(path);
    rebuild();
}
void Studio::rebuild() {
    veg::validate(species);
    for (int i = 0; i < 4; ++i) {
        auto& p = plants[i];
        p.species = species;
        if (mode == Mode::Seeds) {
            p.species.seed += i;
        }
        if (mode == Mode::Forms) {
            if (std::find(species.variants.begin(), species.variants.end(), veg::Shape(i)) ==
                species.variants.end()) {
                p.selection = {};
                p.mesh.clear();
                p.reduced.clear();
                p.habitat = {};
                continue;
            }
            p.species.variants = {veg::Shape(i)};
        }
        auto& h = p.habitat;
        h = {};
        h.light = light;
        h.lightGradient = gradient;
        h.moisture = moisture;
        h.supportHalfWidth = support ? .5 : 0;
        h.substrate = allowed;
        if (mode == Mode::Habitats) {
            if (i == 1) {
                h.obstacles.push_back({-2, -wall, 0, 1.7, depth});
            }
            if (i == 2) {
                h.obstacles.push_back({-1, platform, .60, .80, depth});
            }
            if (i == 3) {
                h.obstacles = {{-2, -width, 0, ceiling, depth},
                               {width, 2, 0, ceiling, depth},
                               {-2, 2, ceiling, ceiling + .18, depth}};
            }
        }
        if (reserved) {
            h.obstacles.push_back({-.09, .09, .12, .58, 0, .1, veg::Status::ReservedPath});
        }
        p.selection = veg::resolve(p.species, h);
        auto* f = p.selection.best();
        p.mesh = f ? veg::bake(p.species, *f) : veg::Mesh{};
        p.reduced = f ? veg::bakeReduced(p.species, *f) : veg::Mesh{};
    }
    ++revision;
}
void Studio::recolour() {
    for (auto& p : plants) {
        p.species.leaf = species.leaf;
        p.species.petal = species.petal;
        if (auto* f = p.selection.best()) {
            p.mesh = veg::bake(p.species, *f);
            p.reduced = veg::bakeReduced(p.species, *f);
        }
    }
    ++revision;
}
void Studio::advance(double seconds) {
    if (!paused) {
        frame.seconds += seconds;
        frame.growth = std::min(1., frame.growth + seconds / duration);
    }
}
void Studio::exportSelected(const std::filesystem::path& path) const {
    const auto& p = plants[selected];
    const auto* form = p.selection.best();
    if (!form) {
        throw std::runtime_error(veg::name(p.selection.status));
    }
    veg::exportForm(p.species, *form, p.mesh, path);
}
} // namespace nursery
