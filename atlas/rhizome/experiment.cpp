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
    : scene_(std::move(scene)), growth_(points) {}

bool Experiment::plant(const rz::SurfaceRef& at, Vec3 towards) {
    origin_ = Anchor{at, towards, {}};
    return reset();
}
void Experiment::aim(const std::optional<rz::SurfaceRef>& goal) {
    goal_ = goal;
    if (goal_) {
        growth_.setGoal(scene_->surfaces, *goal_);
    } else {
        growth_.clearGoal();
    }
}
bool Experiment::reset() {
    if (!origin_) {
        return false;
    }
    times.clear();
    lateS_ = 0;
    if (goal_) {
        growth_.clear();
        growth_.setGoal(scene_->surfaces, *goal_);
    } else {
        growth_.clearGoal();
    }
    return growth_.plant(scene_->surfaces, origin_->at, origin_->towards);
}
void Experiment::clear() {
    origin_.reset();
    goal_.reset();
    growth_.clearGoal();
    growth_.clear();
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
    goal_ = to;
    const auto& where = scene_->surfaces.placement(from->instance);
    return plant(*from, where.unturned(recipe.towards)) ? "" : "its place is not a surface";
}

template <class Work> void Experiment::timed(Work&& work) {
    const auto before = growth_.cost().ticks + growth_.cost().moves;
    const auto start = std::chrono::steady_clock::now();
    work();
    const double us =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
    if (growth_.cost().ticks + growth_.cost().moves != before) {
        times.add(us);
    }
}
int Experiment::advance(double seconds) {
    if (growth_.state() == rz::GrowthState::Empty || growth_.state() == rz::GrowthState::Paused) {
        return 0;
    }
    lateS_ += seconds * speed;
    const double tickS = growth_.rules().tickS;
    int ticks = 0;
    while (ticks < ticksAtOnce && lateS_ > 0) {
        const double part = std::min(lateS_, tickS);
        lateS_ -= part;
        timed([&] { ticks += growth_.update(scene_->surfaces, part); });
    }
    if (lateS_ < 1e-9) {
        lateS_ = 0;
    }
    return ticks;
}
void Experiment::step() {
    timed([&] { growth_.step(scene_->surfaces); });
}
void Experiment::toDecision() {
    timed([&] { growth_.stepToDecision(scene_->surfaces); });
}
void Experiment::keepReference(std::string label) {
    const auto& trail = growth_.trail();
    reference = Reference{std::move(label),
                          growth_.rules(),
                          {trail.points().begin(), trail.points().end()},
                          {trail.pages().begin(), trail.pages().end()}};
}
} // namespace atlas::rhizome
