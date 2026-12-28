#include "prkos/rhizome/plant.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::rhizome {
namespace {
/// Room for the line of one side branch while it grows, and for all that are done. The densest line, wound
/// round a thin rib, takes about 85 points to a metre.
constexpr std::size_t tipPoints = 2048, storedPoints = 65536, storedPages = 4096;
/// How much a side branch keeps from its own line and from its company.
constexpr double keepsApart = .5;
/// Which side of its parent has more room is judged this far around, in heights; one side is better than the
/// other from this much on.
constexpr double besideH = .3, betterBy = .05;
/// So near its end a branch puts out no more: it would only go on as its own child. Metres.
constexpr double atEndM = 1e-4;
/// Where a chance lies on a border the surface behind it is taken: so far on.
constexpr double beyondM = 1e-3;
/// Ticks to look for the next choice of a branch.
constexpr int mostSteps = 64;

std::uint64_t mixed(std::uint64_t a, std::uint64_t b) {
    auto z = a + (b + 1) * 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
void add(GrowthCost& sum, const GrowthCost& more) {
    sum.ticks += more.ticks;
    sum.moves += more.moves;
    sum.decisions += more.decisions;
    sum.ranked += more.ranked;
    sum.tried += more.tried;
    sum.passages += more.passages;
    sum.searches += more.searches;
    sum.unpaid += more.unpaid;
    sum.pieces += more.pieces;
}
/// Whether something goes on by itself, now or when it is its turn.
bool alive(GrowthState state) {
    return state == GrowthState::Growing || state == GrowthState::Paused;
}
} // namespace

Branching Branching::clamped() const {
    Branching b = *this;
    b.spacingH = std::clamp(spacingH, .1, 3.);
    b.probability = std::clamp(probability, 0., 1.);
    b.angleDeg = std::clamp(angleDeg, 10., 85.);
    b.lengthH = std::clamp(lengthH, .25, 8.);
    b.speed = std::clamp(speed, .1, 1.5);
    b.depth = std::clamp(depth, 0, deepest);
    b.mostTips = std::clamp(mostTips, 1, mostActiveTips);
    return b;
}
std::string_view nameOf(Refusal refusal) {
    constexpr std::array<std::string_view, 4> names{"none", "too many tips", "no surface to either side",
                                                    "no room for more branches"};
    return names[std::size_t(refusal)];
}

Plant::Plant(std::size_t points)
    : work_(Growth::makeWorkspace()), habitat_(std::make_shared<Habitat>()), main_(points, work_) {
    branches_.reserve(1);
}

GrowthRules Plant::sideRules(std::uint64_t key) const {
    auto rules = main_.rules();
    rules.rateH *= branching_.speed;
    rules.longestH = branching_.lengthH;
    rules.seed = mixed(rules.seed, key);
    rules.apart = keepsApart;
    return rules;
}
void Plant::setPreferences(const Preferences& preferences) {
    preferences_ = preferences.clamped();
    if (preferences_.saturation > 0 && !habitat_->cells.reserved()) {
        habitat_->cells.reserve(main_.rules().heightM);
    }
    main_.setPreferences(preferences_, habitat_);
    for (auto& tip : tips_) {
        tip.growth.setPreferences(preferences_, habitat_);
    }
}
void Plant::setView(const View& view) {
    habitat_->appeal.setView(view);
    judged_ = false;
}
void Plant::watchCells(const Surfaces& surfaces, bool on) {
    watched_ = on;
    prepare(surfaces);
}
void Plant::prepare(const Surfaces& surfaces) {
    auto& cells = habitat_->cells;
    const bool changed = topology_ != surfaces.topology();
    topology_ = surfaces.topology();
    if (preferences_.any() && (changed || !judged_)) {
        for (const auto instance : surfaces.instances()) {
            habitat_->appeal.ready(surfaces, instance);
        }
        judged_ = true;
    }
    habitat_->counting = watched_ || preferences_.saturation > 0;
    if (!habitat_->counting) {
        counted_ = false;
        return;
    }
    counted_ = counted_ && !(changed && cells.orphaned(surfaces));
    if (counted_) {
        return;
    }
    cells.reserve(main_.rules().heightM);
    for (BranchId id = 0; id < size(); ++id) {
        const auto all = line(id);
        for (const auto& page : all.pages) {
            if (!surfaces.valid(page.owner)) {
                continue;
            }
            const auto& patches = surfaces.shape(page.owner).patches;
            const auto points = all.points.subspan(page.first, page.count);
            for (std::size_t k = 1; k < points.size(); ++k) { // as Growth adds them
                const auto &a = points[k - 1], &b = points[k];
                cells.add(page.owner, patches[a.patch].region, a.at.wide(), b.at.wide(),
                          a.normal.wide() + b.normal.wide(), double(b.alongM) - a.alongM);
            }
        }
    }
    counted_ = true;
}
void Plant::setRules(const GrowthRules& rules) {
    counted_ = counted_ && rules.heightM == main_.rules().heightM; // cells are shares of it
    main_.setRules(rules);
    setBranching(branching_);
}
void Plant::setBranching(const Branching& wanted) {
    const double before = branching_.spacingH;
    branching_ = wanted.clamped();
    if (branching_.on && tips_.size() < std::size_t(branching_.mostTips)) {
        if (tips_.empty()) {
            branches_.reserve(mostBranches);
            tips_.reserve(std::size_t(Branching::mostActiveTips));
            open_.reserve(std::size_t(Branching::mostActiveTips));
            turns_.reserve(std::size_t(Branching::mostActiveTips));
            company_.reserve(std::size_t(Branching::mostActiveTips) + 1);
            points_.reserve(storedPoints);
            pages_.reserve(storedPages);
        }
        while (tips_.size() < std::size_t(branching_.mostTips)) {
            tips_.push_back({Growth(tipPoints, work_), none});
            tips_.back().growth.setPreferences(preferences_, habitat_);
        }
    }
    if (branching_.spacingH != before) {
        for (auto& record : branches_) {
            const auto id = BranchId(&record - branches_.data());
            if (const auto* growth = tip(id)) {
                record.buds.fromM = growth->lengthM();
                record.buds.passed = 0;
            }
        }
    }
    for (const auto id : open_) {
        tips_[branches_[id].tip].growth.setRules(sideRules(branches_[id].facts.key));
    }
}

bool Plant::plant(const Surfaces& surfaces, const SurfaceRef& at, Vec3 tangent) {
    clear();
    prepare(surfaces);
    const bool planted = main_.plant(surfaces, at, tangent);
    if (planted) {
        auto& record = branches_.emplace_back();
        record.facts.origin = at;
        record.facts.at = evaluate(surfaces, at).at;
        record.facts.towards = main_.tangent();
    }
    return planted;
}
void Plant::clear() {
    main_.clear();
    for (auto& tip : tips_) {
        tip.growth.clear();
        tip.branch = none;
    }
    branches_.clear();
    open_.clear();
    points_.clear();
    pages_.clear();
    past_ = {};
    count_ = {};
    missed_ = {};
    turn_ = none;
    waitingS_ = 0;
    paused_ = false;
    counted_ = false;
    ++planting_;
}
void Plant::pause() {
    paused_ = !branches_.empty();
    main_.pause();
}
void Plant::resume() {
    paused_ = false;
    main_.resume();
}

std::size_t Plant::rooms() const {
    const int taken = alive(main_.state()) ? 1 : 0;
    return branching_.on ? std::size_t(std::max(0, branching_.mostTips - taken)) : 0;
}
int Plant::growing() const {
    const auto side = std::ranges::count_if(
        open_, [&](BranchId id) { return alive(tips_[branches_[id].tip].growth.state()); });
    return int(std::min<std::size_t>(std::size_t(side), rooms())) + alive(main_.state());
}

void Plant::tick(const Surfaces& surfaces) {
    if (branches_.empty() || paused_) {
        return;
    }
    ++count_.ticks;
    prepare(surfaces);
    // Who grows in this tick is settled before anything does: what is born in it waits for the next.
    turns_.clear();
    std::size_t room = rooms();
    for (const auto id : open_) {
        auto& growth = tips_[branches_[id].tip].growth;
        if (branches_[id].facts.depth > branching_.depth && branching_.on) {
            branches_[id].facts.done = true; // put away below
            continue;
        }
        const bool goes = room > 0 && alive(growth.state());
        branches_[id].facts.held = !goes && alive(growth.state());
        if (goes || growth.state() == GrowthState::Suspended) { // that one looks whether it may go on
            turns_.push_back(id);
            room -= goes ? 1 : 0;
        } else {
            growth.rest();
        }
    }
    if (main_.begin(surfaces)) {
        for (int k = 0; k < main_.rules().substeps; ++k) {
            const bool more = main_.move(surfaces);
            bud(surfaces, main_, mainStem);
            if (!more) {
                break;
            }
        }
        main_.end(surfaces);
    }
    if (!turns_.empty()) {
        takeTurns(surfaces);
    }
    sweep();
}

void Plant::takeTurns(const Surfaces& surfaces) {
    company_.clear();
    company_.push_back(&main_);
    for (const auto id : open_) {
        company_.push_back(&tips_[branches_[id].tip].growth);
    }
    std::erase_if(turns_, [&](BranchId id) { return !tips_[branches_[id].tip].growth.begin(surfaces); });
    if (const auto first = std::ranges::find(turns_, turn_); first != turns_.end()) {
        std::ranges::rotate(turns_, first);
    }
    turn_ = none;
    int moves = sideMoves;
    // One move each, round and round, as long as somebody is owed something.
    for (std::size_t left = turns_.size(); left > 0 && moves > 0;) {
        for (std::size_t k = 0; k < left;) {
            if (moves == 0) {
                turn_ = turns_[k];
                break;
            }
            const auto id = turns_[k];
            auto& growth = tips_[branches_[id].tip].growth;
            const bool more = growth.move(surfaces, company_);
            --moves;
            bud(surfaces, growth, id);
            if (more) {
                ++k;
                continue;
            }
            growth.end(surfaces);
            std::rotate(turns_.begin() + std::ptrdiff_t(k), turns_.begin() + std::ptrdiff_t(k) + 1,
                        turns_.begin() + std::ptrdiff_t(left));
            --left;
        }
        if (moves == 0 && left > 0) {
            ++count_.behind;
            turn_ = turn_ == none ? turns_.front() : turn_;
            for (std::size_t k = 0; k < left; ++k) {
                tips_[branches_[turns_[k]].tip].growth.end(surfaces);
            }
        }
    }
}

void Plant::bud(const Surfaces& surfaces, const Growth& growth, BranchId id) {
    const auto stride = growth.stride();
    const double spacing = branching_.spacingH * main_.rules().heightM;
    const double end = branching_.lengthH * main_.rules().heightM - atEndM;
    for (double at = 0; (at = branches_[id].buds.next(spacing)) <= stride.toM;) {
        auto& buds = branches_[id].buds;
        const auto chance = buds.count++;
        ++buds.passed;
        const auto& facts = branches_[id].facts;
        if (!branching_.on || facts.depth >= branching_.depth || at <= stride.fromM ||
            (id != mainStem && at >= end)) {
            continue;
        }
        ++count_.chances;
        const auto drawn = mixed(mixed(main_.rules().seed, facts.key), chance) >> 11;
        if (!(double(drawn) * (1. / double(1ull << 53)) < branching_.probability)) {
            continue;
        }
        ++count_.taken;
        const auto open = std::ranges::count_if(
            open_, [&](BranchId other) { return alive(tips_[branches_[other].tip].growth.state()); });
        if (std::size_t(open) >= rooms()) {
            refuse(Refusal::TooMany, id, at);
        } else if (branches_.size() == mostBranches ||
                   std::ranges::none_of(tips_, [](const Tip& tip) { return tip.branch == none; })) {
            refuse(Refusal::NoRoom, id, at);
        } else {
            sprout(surfaces, growth, id, chance, at);
        }
    }
}
void Plant::refuse(Refusal why, BranchId on, double alongM, Closed closed) {
    ++(why == Refusal::TooMany ? count_.tooMany : why == Refusal::NoWay ? count_.noWay : count_.noRoom);
    missed_ = {why, closed, on, alongM};
}

void Plant::sprout(const Surfaces& surfaces, const Growth& growth, BranchId id, std::uint32_t chance,
                   double atM) {
    const auto stride = growth.stride();
    const double h = main_.rules().heightM;
    const auto limits = WalkLimits::forHeight(h);
    auto& trial = work_->trial[2];
    // The move again, only as far as the chance: exactly there, whatever the points of the line.
    trace(surfaces, stride.from, stride.tangent, atM - stride.fromM, limits, trial);
    if (trial.count == 0 || std::abs(trial.lengthM - (atM - stride.fromM)) > 1e-4) {
        refuse(Refusal::NoWay, id, atM, trial.closed);
        return;
    }
    auto at = trial.at;
    auto ahead = trial.tangent;
    if (stride.crosses && stride.toM - atM > 1e-6) { // on a border: what the parent really went on over
        trace(surfaces, at, ahead, std::min(beyondM, stride.toM - atM), limits, trial);
        if (trial.lengthM > 0 && (trial.at.patch != at.patch || !(trial.at.instance == at.instance))) {
            at = trial.at;
            ahead = trial.tangent;
        }
    }
    const auto here = evaluate(surfaces, at);
    ahead = ahead - here.normal * math::dot(ahead, here.normal);
    if (!here.valid || !(math::length(ahead) > 1e-6)) {
        refuse(Refusal::NoWay, id, atM);
        return;
    }
    ahead = math::normalized(ahead);
    const auto left = math::cross(here.normal, ahead);
    const double angle = branching_.angleDeg * std::numbers::pi / 180, step = main_.rules().decideH * h;
    struct Side {
        Vec3 way{};
        double lengthM{}, worth{};
        Closed closed{};
    };
    std::array<Side, 2> sides{}; // left, right
    company_.clear();
    company_.push_back(&main_);
    for (const auto other : open_) {
        company_.push_back(&tips_[branches_[other].tip].growth);
    }
    for (int k = 0; k < 2; ++k) {
        auto& side = sides[std::size_t(k)];
        side.way =
            math::normalized(ahead * std::cos(angle) + left * (k == 0 ? std::sin(angle) : -std::sin(angle)));
        trace(surfaces, at, side.way, step, limits, trial);
        side.closed = trial.closed;
        if (trial.end == TraceEnd::Success || (trial.end == TraceEnd::Deferred && trial.lengthM > step / 4)) {
            const auto end = evaluate(surfaces, trial.at);
            side.lengthM = trial.lengthM;
            side.worth = trial.lengthM / step - growth.crowding(company_, trial.at.instance, end.at,
                                                                trial.tangent, end.normal, here.at, besideH);
            if (preferences_.any()) {
                side.worth += growth.liking(surfaces, at, trial.at, trial.tangent);
            }
        }
    }
    const std::size_t turn = chance % 2;
    std::size_t taken = turn;
    if (!(sides[turn].lengthM > 0) ||
        (sides[1 - turn].lengthM > 0 && sides[1 - turn].worth > sides[turn].worth + betterBy)) {
        taken = 1 - turn;
    }
    const auto& side = sides[taken];
    if (!(side.lengthM > 0)) {
        refuse(Refusal::NoWay, id, atM, side.closed);
        return;
    }
    const auto free = std::ranges::find(tips_, none, &Tip::branch);
    const auto born = BranchId(branches_.size());
    Record record;
    record.facts.parent = id;
    record.facts.key = mixed(branches_[id].facts.key, chance);
    record.facts.origin = at;
    record.facts.at = here.at;
    record.facts.towards = side.way;
    record.facts.onParentM = atM;
    record.facts.depth = branches_[id].facts.depth + 1;
    record.tip = std::uint32_t(free - tips_.begin());
    free->growth.clearGoal();
    free->growth.setRules(sideRules(record.facts.key));
    // The way it was tried; it makes this move itself in the next tick, whatever has changed by then.
    if (!free->growth.plant(surfaces, at, side.way, side.lengthM)) {
        refuse(Refusal::NoWay, id, atM);
        return;
    }
    free->branch = born;
    branches_.push_back(record);
    open_.push_back(born);
    ++count_.born;
}

void Plant::close(BranchId id, GrowthState state, Cause cause, Closed closed) {
    auto& record = branches_[id];
    auto& tip = tips_[record.tip];
    const auto& trail = tip.growth.trail();
    const auto points = trail.points();
    const auto pages = trail.pages();
    record.facts.state = state;
    record.facts.cause = cause;
    record.facts.closed = closed;
    record.facts.lengthM = tip.growth.lengthM();
    record.facts.done = true;
    record.facts.held = false;
    if (points_.size() + points.size() > storedPoints || pages_.size() + pages.size() > storedPages) {
        return; // it keeps its tip, and with it its line
    }
    record.point = std::uint32_t(points_.size());
    record.points = std::uint32_t(points.size());
    record.page = std::uint32_t(pages_.size());
    record.pages = std::uint32_t(pages.size());
    points_.insert(points_.end(), points.begin(), points.end());
    pages_.insert(pages_.end(), pages.begin(), pages.end());
    add(past_, tip.growth.cost());
    record.tip = none;
    tip.branch = none;
    tip.growth.clear();
}
void Plant::sweep() {
    std::erase_if(open_, [&](BranchId id) {
        const auto& growth = tips_[branches_[id].tip].growth;
        if (branches_[id].facts.done) {
            close(id, GrowthState::CapacityReached, Cause::TooDeep, Closed::Open);
            return true;
        }
        if (alive(growth.state()) || growth.state() == GrowthState::Suspended) {
            return false;
        }
        close(id, growth.state(), growth.cause(), growth.closed());
        return true;
    });
}

int Plant::update(const Surfaces& surfaces, double seconds) {
    if (branches_.empty() || paused_) {
        return 0;
    }
    const double tickS = main_.rules().tickS;
    waitingS_ += seconds;
    int ticks = 0;
    while (waitingS_ >= tickS * (1 - 1e-6)) { // as Growth::update
        waitingS_ = std::max(0., waitingS_ - tickS);
        tick(surfaces);
        ++ticks;
    }
    return ticks;
}
void Plant::step(const Surfaces& surfaces) {
    const bool was = paused_;
    resume();
    tick(surfaces);
    if (was) {
        pause();
    }
}
void Plant::stepToDecision(const Surfaces& surfaces, BranchId id) {
    if (branches_.empty()) {
        return;
    }
    const bool was = paused_;
    resume();
    if (!branching_.on) {
        prepare(surfaces);
        main_.stepToDecision(surfaces);
        bud(surfaces, main_, mainStem);
    } else {
        const auto* growth = tip(id);
        const auto number = growth ? growth->decision().number : 0;
        for (int k = 0; k < mostSteps; ++k) {
            tick(surfaces);
            const auto* now = tip(id);
            if (!now || now->decision().number != number || now->state() != GrowthState::Growing) {
                break;
            }
        }
    }
    if (was) {
        pause();
    }
}

const Growth* Plant::tip(BranchId id) const {
    if (id >= branches_.size()) {
        return nullptr;
    }
    const auto& record = branches_[id];
    return id == mainStem ? &main_ : record.facts.done ? nullptr : &tips_[record.tip].growth;
}
Branch Plant::branch(BranchId id) const {
    if (id >= branches_.size()) {
        return {};
    }
    auto facts = branches_[id].facts;
    if (const auto* growth = tip(id)) {
        facts.state = growth->state();
        facts.cause = growth->cause();
        facts.closed = growth->closed();
        facts.lengthM = growth->lengthM();
    }
    return facts;
}
Plant::Line Plant::line(BranchId id) const {
    if (id >= branches_.size()) {
        return {};
    }
    const auto& record = branches_[id];
    if (id == mainStem || record.tip != none) {
        const auto& trail = id == mainStem ? main_.trail() : tips_[record.tip].growth.trail();
        return {trail.pages(), trail.points()};
    }
    return {std::span(pages_).subspan(record.page, record.pages),
            std::span(points_).subspan(record.point, record.points)};
}
double Plant::untilChanceM(BranchId id) const {
    const auto* growth = tip(id);
    if (!growth || !branching_.on || branches_[id].facts.depth >= branching_.depth) {
        return -1;
    }
    const double h = main_.rules().heightM, at = branches_[id].buds.next(branching_.spacingH * h);
    return id != mainStem && at >= branching_.lengthH * h - atEndM ? -1 : at - growth->lengthM();
}
double Plant::shownM(BranchId id, double share) const {
    const auto* growth = tip(id);
    return growth ? growth->shownM(share) : id < branches_.size() ? branches_[id].facts.lengthM : 0;
}
double Plant::shareOfTick() const {
    const double tickS = main_.rules().tickS;
    return paused_ || !(tickS > 0) ? 1 : waitingS_ / tickS;
}
GrowthCost Plant::cost() const {
    auto sum = past_;
    add(sum, main_.cost());
    for (const auto& tip : tips_) {
        if (tip.branch != none) {
            add(sum, tip.growth.cost());
        }
    }
    return sum;
}
std::size_t Plant::points() const {
    auto sum = main_.trail().points().size() + points_.size();
    for (const auto& tip : tips_) {
        sum += tip.branch != none ? tip.growth.trail().points().size() : 0;
    }
    return sum;
}
std::size_t Plant::bytes() const {
    return (main_.trail().capacity() + tips_.size() * tipPoints + points_.capacity()) * sizeof(TrailPoint) +
           pages_.capacity() * sizeof(TrailPage) + branches_.capacity() * sizeof(Record) +
           sizeof(Growth::Workspace);
}
} // namespace prkos::rhizome
