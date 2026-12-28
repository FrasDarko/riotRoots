#include "atlas/rhizome/experiment.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace atlas::rhizome {
Recipe loadRecipe(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) {
        throw std::runtime_error("Cannot open " + file.string());
    }
    const auto document = nlohmann::json::parse(in, nullptr, false);
    if (!document.is_object() || document.value("schema", 0) != 1) {
        throw std::runtime_error(file.string() + " is not a recipe of schema 1");
    }
    const auto place = [&](const char* key) {
        const auto found = document.find(key);
        if (found == document.end() || !found->is_array() || found->size() != 3 ||
            !std::ranges::all_of(*found, [](const auto& v) { return v.is_number(); })) {
            throw std::runtime_error(file.string() + ": " + key + " is not a place of three numbers");
        }
        return Vec3{(*found)[0].template get<double>(), (*found)[1].template get<double>(),
                    (*found)[2].template get<double>()};
    };
    Recipe out;
    out.name = document.value("name", file.stem().string());
    out.level = document.value("level", "");
    out.building = document.value("building", "");
    out.preset = document.value("preset", "");
    out.seed = document.value("seed", std::uint64_t(1));
    out.from = place("from");
    out.towards = place("towards");
    if (document.contains("goal")) {
        out.goal = place("goal");
    }
    if (const auto found = document.find("branching"); found != document.end()) {
        if (!found->is_object()) {
            throw std::runtime_error(file.string() + ": branching is not a list of settings");
        }
        auto& b = out.branching;
        b.on = found->value("on", true);
        b.spacingH = found->value("spacingH", b.spacingH);
        b.probability = found->value("probability", b.probability);
        b.angleDeg = found->value("angleDeg", b.angleDeg);
        b.lengthH = found->value("lengthH", b.lengthH);
        b.speed = found->value("speed", b.speed);
        b.depth = found->value("depth", b.depth);
        b.mostTips = found->value("mostTips", b.mostTips);
        b = b.clamped();
    }
    if (const auto found = document.find("preferences"); found != document.end()) {
        if (!found->is_object()) {
            throw std::runtime_error(file.string() + ": preferences is not a list of settings");
        }
        out.preferences =
            rz::Preferences{found->value("wallAffinity", 0.), found->value("saturation", 0.)}.clamped();
    }
    return out;
}

TickTimes::Summary TickTimes::summary() const {
    auto sorted = us_;
    const auto n = count();
    if (n == 0) {
        return {};
    }
    std::sort(sorted.begin(), sorted.begin() + std::ptrdiff_t(n));
    const auto at = [&](double share) {
        return double(sorted[std::min(n - 1, std::size_t(share * double(n)))]);
    };
    return {at(.5), at(.95), at(.99), double(sorted[n - 1])};
}

Experiment::Experiment(std::shared_ptr<Scene> scene, std::size_t points)
    : scene_(std::move(scene)), plant_(points) {
    plant_.setView(rz::View::of({.rise = scene_->rise}));
}

bool Experiment::plant(const rz::SurfaceRef& at, Vec3 towards) {
    origin_ = Anchor{at, towards, {}};
    return reset();
}
void Experiment::aim(const std::optional<rz::SurfaceRef>& goal) {
    goal_ = goal;
    if (goal_) {
        growth().setGoal(scene_->surfaces, *goal_);
    } else {
        growth().clearGoal();
    }
}
bool Experiment::reset() {
    if (!origin_) {
        return false;
    }
    times.clear();
    lateS_ = 0;
    selected_ = rz::mainStem;
    plant_.clear();
    aim(goal_);
    return plant_.plant(scene_->surfaces, origin_->at, origin_->towards);
}
void Experiment::clear() {
    origin_.reset();
    goal_.reset();
    growth().clearGoal();
    plant_.clear();
    times.clear();
    lateS_ = 0;
}
std::string Experiment::follow(const Recipe& recipe, const rz::GrowthRules& rules) {
    const auto from = scene_->near(recipe.from, .1, recipe.building);
    if (!from) {
        return "nothing to plant on at its place";
    }
    std::optional<rz::SurfaceRef> to;
    if (recipe.goal) {
        to = scene_->near(*recipe.goal, .1, recipe.building);
        if (!to) {
            return "nothing at its goal";
        }
    }
    auto seeded = rules;
    seeded.seed = recipe.seed;
    setRules(seeded);
    setBranching(recipe.branching);
    setPreferences(recipe.preferences);
    goal_ = to;
    const auto& where = scene_->surfaces.placement(from->instance);
    return plant(*from, where.unturned(recipe.towards)) ? "" : "its place is not a surface";
}

template <class Work> void Experiment::timed(Work&& work) {
    const auto moves = [&] { return plant_.cost().moves; };
    const auto before = moves();
    const auto start = std::chrono::steady_clock::now();
    work();
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    if (moves() != before) {
        times.add(us);
    }
}
int Experiment::advance(double seconds) {
    if (plant_.size() == 0 || plant_.paused()) {
        return 0;
    }
    lateS_ += seconds * speed;
    const double tickS = plant_.rules().tickS;
    int ticks = 0;
    while (ticks < ticksAtOnce && lateS_ > 0) {
        const double part = std::min(lateS_, tickS);
        lateS_ -= part;
        timed([&] { ticks += plant_.update(scene_->surfaces, part); });
        if (pauseAtM > 0 && lengthOf(plant_) >= pauseAtM) {
            pauseAtM = lateS_ = 0;
            pause();
        }
    }
    if (lateS_ < 1e-9) {
        lateS_ = 0;
    }
    return ticks;
}
void Experiment::step() {
    timed([&] { plant_.step(scene_->surfaces); });
}
void Experiment::toDecision() {
    timed([&] { plant_.stepToDecision(scene_->surfaces, selected()); });
}
std::optional<rz::BranchId> Experiment::branchNear(prkos::math::Vec2 drawn, double reachM) const {
    std::optional<rz::BranchId> found;
    double nearest = reachM;
    for (rz::BranchId id = 0; id < plant_.size(); ++id) {
        const auto line = plant_.line(id);
        for (const auto& page : line.pages) {
            if (!scene_->surfaces.valid(page.owner)) {
                continue;
            }
            const auto& where = scene_->surfaces.placement(page.owner);
            for (const auto& point : line.points.subspan(page.first, page.count)) {
                const double off = prkos::math::length(scene_->drawn(where.toLevel(point.at.wide())) - drawn);
                if (off < nearest) {
                    nearest = off;
                    found = id;
                }
            }
        }
    }
    return found;
}
void Experiment::keepReference(std::string label) {
    Reference kept{.label = std::move(label),
                   .rules = plant_.rules(),
                   .branching = plant_.branching(),
                   .preferences = plant_.preferences(),
                   .cover = coverOf(plant_, scene_->surfaces),
                   .lengthM = growth().lengthM(),
                   .branches = plant_.size() > 0 ? plant_.size() - 1 : 0,
                   .points = {},
                   .pages = {}};
    for (rz::BranchId id = 0; id < plant_.size(); ++id) {
        const auto line = plant_.line(id);
        const auto first = std::uint32_t(kept.points.size());
        kept.points.insert(kept.points.end(), line.points.begin(), line.points.end());
        for (auto page : line.pages) {
            page.first += first;
            kept.pages.push_back(page);
        }
    }
    keep(std::move(kept));
}
} // namespace atlas::rhizome
