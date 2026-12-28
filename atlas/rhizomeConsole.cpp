#include "atlas/rhizomeConsole.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace atlas {
namespace rz = prkos::rhizome;
namespace math = prkos::math;
using rhizome::Experiment;
namespace {
constexpr std::array<std::string_view, 4> tabNames{"experiment", "behaviour", "inspector", "cost"};
}

RhizomeConsole::RhizomeConsole(std::filesystem::path assets, Source source)
    : assets_(std::move(assets)), source_(std::move(source)) {
    try {
        presets_ = rhizome::loadPresets(assets_ / "rhizome" / "presets.json");
        rules_ = presets_.all.at(0).rules;
        rules_.seed = 37;
    } catch (const std::exception& e) {
        message_ = e.what();
    }
}
RhizomeConsole::~RhizomeConsole() = default;

void RhizomeConsole::enable(bool wait) {
    if (!live_ && !loading_.valid()) {
        if (!source_) {
            message_ = "This level has no surfaces to offer";
            return;
        }
        message_ = "Describing the buildings as surfaces...";
        loading_ = std::async(std::launch::async, source_);
    }
    if (wait && loading_.valid()) {
        loading_.wait();
    }
    ready();
}
void RhizomeConsole::ready() {
    if (!loading_.valid() || loading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        return;
    }
    try {
        live_ = std::make_unique<Experiment>(loading_.get());
        live_->setRules(rules_);
        message_ = live_->scene().things.empty() ? "This level has no buildings"
                                                 : "Ready: choose Plant and press on a building";
    } catch (const std::exception& e) {
        message_ = e.what();
    }
}

void RhizomeConsole::obey() {
    ready();
    std::swap(orders_, doing_);
    orders_.clear();
    for (auto& order : doing_) {
        if (order.what == Order::Enable) {
            enable(false);
            continue;
        }
        if (order.what == Order::Disable) {
            live_.reset();
            lines_.clear();
            tool = Tool::None;
            dragged_.reset();
            message_ = "Off";
            continue;
        }
        if (!live_) {
            if (loading_.valid()) {
                orders_.push_back(std::move(order)); // once the scene is there
            }
            continue;
        }
        auto& e = *live_;
        switch (order.what) {
        case Order::Plant:
            message_ = e.plant(order.at, order.towards) ? "Planted" : "There is no surface";
            break;
        case Order::Goal:
            e.aim(order.at);
            message_ = e.growth().state() == rz::GrowthState::NoRoute ? "Nothing leads there" : "Goal set";
            break;
        case Order::ClearGoal:
            e.aim({});
            message_ = "Grows freely";
            break;
        case Order::Turn:
            e.growth().turn(e.scene().surfaces, order.towards);
            break;
        case Order::Run:
            e.growth().resume();
            break;
        case Order::Pause:
            e.growth().pause();
            break;
        case Order::Step:
            e.step();
            break;
        case Order::Decision:
            e.toDecision();
            break;
        case Order::Reset:
            message_ = e.reset() ? "Planted again" : "Nothing was planted yet";
            break;
        case Order::Clear:
            e.clear();
            message_ = "Cleared";
            break;
        case Order::Rules:
            rules_ = order.rules;
            e.setRules(rules_);
            break;
        case Order::Speed:
            e.speed = std::clamp(order.value, .01, 1000.);
            break;
        case Order::Keep:
            e.keepReference(order.text);
            break;
        case Order::Forget:
            e.reference.reset();
            break;
        case Order::Follow:
            try {
                const auto recipe = rhizome::loadRecipe(assets_ / order.text);
                const auto* preset = presets_.find(recipe.preset);
                const auto problem = e.follow(recipe, preset ? preset->rules : rz::GrowthRules{});
                rules_ = e.growth().rules();
                message_ = problem.empty() ? recipe.name : recipe.name + ": " + problem;
            } catch (const std::exception& error) {
                message_ = error.what();
            }
            break;
        default:
            break;
        }
    }
    doing_.clear();
}
void RhizomeConsole::grow(double seconds) {
    if (live_ && seconds > 0) {
        live_->advance(seconds);
    }
}
void RhizomeConsole::gather() {
    if (!live_) {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    lines_.gather(*live_, layers,
                  live_->growth().state() == rz::GrowthState::Growing ? live_->growth().shareOfTick() : 1);
    gatherMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
void RhizomeConsole::show(const std::filesystem::path& recipe, double seconds) {
    enable(true);
    ask({.what = Order::Follow, .text = recipe.string()});
    obey();
    if (live_ && seconds > 0) {
        const auto most = std::exchange(live_->ticksAtOnce, 1 << 30);
        live_->advance(seconds);
        live_->ticksAtOnce = most;
    }
}

void RhizomeConsole::look(std::string_view names) {
    struct Layer {
        std::string_view name;
        bool RhizomeLayers::* on;
    };
    constexpr std::array known{
        Layer{"borders", &RhizomeLayers::portals},       Layer{"joints", &RhizomeLayers::joints},
        Layer{"surfaces", &RhizomeLayers::surfaces},     Layer{"normal", &RhizomeLayers::normals},
        Layer{"candidates", &RhizomeLayers::candidates}, Layer{"plan", &RhizomeLayers::plan},
        Layer{"through", &RhizomeLayers::through}};
    while (!names.empty()) {
        const auto name = names.substr(0, names.find(','));
        names.remove_prefix(std::min(names.size(), name.size() + 1));
        const auto layer = std::ranges::find(known, name, &Layer::name);
        const auto tab = std::ranges::find(tabNames, name);
        if (layer != known.end()) {
            layers.*layer->on = true;
        } else if (tab != tabNames.end()) {
            tab_ = int(tab - tabNames.begin());
        } else {
            throw std::invalid_argument("RHIZOME shows nothing called " + std::string(name));
        }
    }
}

rz::Pick RhizomeConsole::under(prkos::math::Vec2 drawn) const {
    if (!live_) {
        return {};
    }
    const auto& scene = live_->scene();
    rz::Vec3 from, way;
    rz::pointerRay(drawn, scene.rise, scene.frontM, from, way);
    return pick(scene.surfaces, from, way);
}
void RhizomeConsole::hover(prkos::math::Vec2 drawn) {
    if (dragged_ && live_) {
        // Where the pointer is on the plane that touches the surface at the place.
        const auto& scene = live_->scene();
        const auto here = scene.inLevel(dragged_->at);
        rz::Vec3 from, way;
        rz::pointerRay(drawn, scene.rise, scene.frontM, from, way);
        const double across = math::dot(way, here.normal);
        if (here.valid && std::abs(across) > 1e-3) {
            const auto there = from + way * (math::dot(here.at - from, here.normal) / across);
            dragged_->to = scene.surfaces.placement(dragged_->at.instance).toLocal(there);
        }
        return;
    }
    hovered_ = tool == Tool::None ? rz::Pick{} : under(drawn);
}
bool RhizomeConsole::press(prkos::math::Vec2 drawn) {
    if (tool == Tool::None || !live_) {
        return false;
    }
    if (tool == Tool::Turn) {
        const auto& tip = live_->growth().tip();
        if (const auto here = evaluate(live_->scene().surfaces, tip); here.valid) {
            dragged_ = Drag{tip, here.at, here.at};
        }
        return true;
    }
    const auto hit = under(drawn);
    if (!hit.hit) {
        message_ = hit.glass ? "That is glass: nothing grows on it" : "There is no surface there";
        return true;
    }
    if (tool == Tool::Goal) {
        ask({.what = Order::Goal, .at = hit.ref});
        tool = Tool::None;
        return true;
    }
    const auto here = evaluate(live_->scene().surfaces, hit.ref);
    dragged_ = Drag{hit.ref, here.at, here.at};
    return true;
}
void RhizomeConsole::release(prkos::math::Vec2 drawn) {
    if (!dragged_) {
        return;
    }
    hover(drawn);
    const auto towards = dragged_->to - dragged_->from;
    if (tool == Tool::Turn) {
        ask({.what = Order::Turn, .towards = towards});
    } else {
        // A press without a drag leaves the way to the surface.
        ask({.what = Order::Plant,
             .at = dragged_->at,
             .towards = math::length(towards) > .05 ? towards : rz::Vec3{}});
    }
    dragged_.reset();
    tool = Tool::None;
}
} // namespace atlas
