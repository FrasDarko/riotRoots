#include "atlas/rhizomeConsole.hpp"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace atlas {
namespace rz = prkos::rhizome;
namespace math = prkos::math;
using rhizome::Experiment;
namespace {
constexpr std::array<std::string_view, 5> tabNames{"experiment", "behaviour", "inspector", "cost", "tests"};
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
        live_->setBranching(branching_);
        live_->setPreferences(preferences_);
        message_ = live_->scene().things.empty() ? "This level has no buildings"
                                                 : "Ready: choose Plant and press on a building";
    } catch (const std::exception& e) {
        message_ = e.what();
    }
}

void RhizomeConsole::match() {
    live_->pauseAtM = match_ && live_->reference ? live_->reference->cover.lengthM : 0;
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
            match();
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
            e.resume();
            break;
        case Order::Pause:
            e.pause();
            break;
        case Order::Step:
            e.step();
            break;
        case Order::Decision:
            e.toDecision();
            break;
        case Order::Reset:
            message_ = e.reset() ? "Planted again" : "Nothing was planted yet";
            match();
            break;
        case Order::Clear:
            e.clear();
            message_ = "Cleared";
            break;
        case Order::Rules:
            rules_ = order.rules;
            e.setRules(rules_);
            break;
        case Order::Branching:
            branching_ = order.branching;
            e.setBranching(branching_);
            break;
        case Order::Preferences:
            preferences_ = order.preferences;
            e.setPreferences(preferences_);
            break;
        case Order::Select:
            e.select(order.branch);
            break;
        case Order::Speed:
            e.speed = std::clamp(order.value, .01, 1000.);
            break;
        case Order::Keep:
            e.keepReference(order.text);
            break;
        case Order::Match:
            match_ = order.value > 0;
            match();
            break;
        case Order::Forget:
            e.pauseAtM = 0;
            e.reference.reset();
            break;
        case Order::Follow:
            try {
                const auto recipe = rhizome::loadRecipe(assets_ / order.text);
                const auto* preset = presets_.find(recipe.preset);
                const auto problem = e.follow(recipe, preset ? preset->rules : rz::GrowthRules{});
                rules_ = e.growth().rules();
                branching_ = e.plant().branching();
                preferences_ = e.plant().preferences();
                match();
                message_ = problem.empty() ? recipe.name : recipe.name + ": " + problem;
            } catch (const std::exception& error) {
                message_ = error.what();
            }
            break;
        case Order::Compare:
            compare(*order.line);
            break;
        default:
            break;
        }
    }
    doing_.clear();
}
void RhizomeConsole::grow(double seconds) {
    if (live_) {
        live_->showCells(layers.saturation);
        if (seconds > 0) {
            live_->advance(seconds);
        }
    }
}
void RhizomeConsole::gather() {
    if (!live_) {
        return;
    }
    const auto start = std::chrono::steady_clock::now();
    lines_.gather(*live_, layers, live_->plant().growing() > 0 ? live_->plant().shareOfTick() : 1);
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
        Layer{"platforms", &RhizomeLayers::platforms},   Layer{"through", &RhizomeLayers::through},
        Layer{"affinity", &RhizomeLayers::affinity},     Layer{"saturation", &RhizomeLayers::saturation}};
    while (!names.empty()) {
        const auto name = names.substr(0, names.find(','));
        names.remove_prefix(std::min(names.size(), name.size() + 1));
        const auto layer = std::ranges::find(known, name, &Layer::name);
        const auto tab = std::ranges::find(tabNames, name);
        if (layer != known.end()) {
            layers.*layer->on = true;
        } else if (tab != tabNames.end()) {
            tab_ = int(tab - tabNames.begin());
        } else if (constexpr std::string_view branch = "branch-"; live_ && name.starts_with(branch)) {
            rz::BranchId id = rz::mainStem;
            std::from_chars(name.data() + branch.size(), name.data() + name.size(), id);
            live_->select(id);
        } else if (name == "compare" && live_) {
            ask({.what = Order::Keep, .text = "before"});
            ask({.what = Order::Preferences, .preferences = Experiment::usual});
            ask({.what = Order::Reset});
            obey();
            const auto most = std::exchange(live_->ticksAtOnce, 1 << 30);
            live_->advance(3600);
            live_->ticksAtOnce = most;
        } else if (name == "ten") {
            runTests(rhizome::mainCases());
        } else if (rhizome::findTest(name.substr(0, name.find('/')))) {
            auto keys = rhizome::filtered(name);
            selected_ = keys.front();
            runTests(std::move(keys));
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
    if (tool == Tool::Select) {
        if (const auto branch = live_->branchNear(drawn, .5)) {
            ask({.what = Order::Select, .branch = *branch});
            tool = Tool::None;
        } else {
            message_ = "No branch is near";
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

void RhizomeConsole::runTests(std::vector<rhizome::CaseKey> keys) {
    if (keys.empty()) {
        return;
    }
    try {
        if (!runner_) {
            library_ = std::make_unique<rhizome::Library>(assets_);
            runner_ = std::make_unique<rhizome::Runner>(*library_);
        }
        if (selected_.test.empty()) {
            selected_ = keys.front();
        }
        runner_->start(std::move(keys));
    } catch (const std::exception& e) {
        message_ = e.what();
    }
}
bool RhizomeConsole::comparable(const rhizome::RunResult& result) const {
    return live_ && result.scene == "S1" && !result.lines.empty() &&
           live_->scene().level.ends_with("greenhouse.json") &&
           live_->scene().surfaces.valid(live_->scene().find(rhizome::Library::mainRoom));
}
void RhizomeConsole::compare(const rhizome::Line& line) {
    const auto owner = live_->scene().find(rhizome::Library::mainRoom);
    if (!live_->scene().surfaces.valid(owner)) {
        return;
    }
    const auto& where = live_->scene().surfaces.placement(owner);
    Experiment::Reference shown;
    shown.label = line.label;
    shown.rules = rules_;
    bool gap = true;
    for (const auto& point : line.points) {
        if (gap || shown.pages.back().count == rz::TrailPage::capacity) {
            const bool goesOn = !gap;
            const auto last = goesOn ? shown.points.back() : rz::TrailPoint{};
            auto& page = shown.pages.emplace_back();
            page.owner = owner;
            page.first = std::uint32_t(shown.points.size());
            if (goesOn) { // pages in a row share a point
                shown.points.push_back(last);
                page.count = 1;
            }
        }
        shown.points.push_back({rz::Point3::of(where.toLocal(point.at.wide())),
                                rz::Point3::of(where.unturned(point.normal.wide())), point.alongM, 0});
        ++shown.pages.back().count;
        gap = point.gap;
    }
    for (auto& page : shown.pages) {
        page.low = page.high = shown.points[page.first].at;
        for (const auto& point : std::span(shown.points).subspan(page.first, page.count)) {
            page.low = {std::min(page.low.x, point.at.x), std::min(page.low.y, point.at.y),
                        std::min(page.low.z, point.at.z)};
            page.high = {std::max(page.high.x, point.at.x), std::max(page.high.y, point.at.y),
                         std::max(page.high.z, point.at.z)};
        }
    }
    shown.lengthM = line.points.empty() ? 0 : double(line.points.back().alongM);
    live_->keep(std::move(shown));
    message_ = "Shown as A: " + line.label;
}
} // namespace atlas
