#include "atlas/rhizome/probe.hpp"
#include "atlas/rhizome/library.hpp"
#include "atlas/rhizome/reference.hpp"
#include "atlas/rhizome/tolerances.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numbers>
#include <thread>

namespace atlas::rhizome {
namespace math = prkos::math;
namespace {
constexpr std::array<std::string_view, statusCount> statusNames{"waiting", "running", "passed", "failed",
                                                                "blocked", "skipped", "aborted"};
bool finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
std::string number(double value) {
    char text[40];
    std::snprintf(text, sizeof text, "%.5g", value);
    return text;
}
} // namespace

std::string_view nameOf(Status status) {
    return statusNames[std::size_t(status)];
}
std::optional<Status> statusFrom(std::string_view name) {
    const auto found = std::ranges::find(statusNames, name);
    return found == statusNames.end() ? std::nullopt : std::optional(Status(found - statusNames.begin()));
}
std::string CaseKey::text() const {
    std::string out = test;
    if (!variant.empty()) {
        out += "/" + variant;
    }
    out += "/seed=" + std::to_string(seed);
    if (rules) {
        const auto& r = *rules;
        const double all[]{r.heightM,
                           r.rateH,
                           r.tickS,
                           double(r.substeps),
                           r.decideH,
                           r.turnDegPerH,
                           double(r.candidates),
                           r.ahead,
                           r.structure,
                           r.axis,
                           r.edge,
                           r.climb,
                           r.wrap,
                           r.goal,
                           r.organic,
                           r.wideTurnDeg,
                           r.wideH,
                           r.fineTurnDeg,
                           r.fineH,
                           r.spiralH,
                           double(r.hand),
                           r.edgeReachH,
                           double(r.innerOnly),
                           r.fewerVisits,
                           r.goalH,
                           r.longestH};
        std::uint32_t hash = 2166136261u;
        for (const double value : all) {
            unsigned char bytes[sizeof value];
            std::memcpy(bytes, &value, sizeof value);
            for (const auto byte : bytes) {
                hash = (hash ^ byte) * 16777619u;
            }
        }
        char text[16];
        std::snprintf(text, sizeof text, "/rules=%08x", hash);
        out += text;
    }
    return out;
}
const Metric* RunResult::metric(std::string_view name) const {
    const auto found = std::ranges::find(metrics, name, &Metric::name);
    return found == metrics.end() ? nullptr : &*found;
}
std::string RunResult::brief() const {
    if (!reason.empty()) {
        return reason;
    }
    for (const auto& a : assertions) {
        if (!a.passed) {
            return a.name + ": " + number(a.actual) + (a.unit.empty() ? "" : " " + a.unit);
        }
    }
    if (!metrics.empty()) {
        const auto& m = metrics.front();
        return m.name + " " + number(m.value) + (m.unit.empty() ? "" : " " + m.unit);
    }
    return assertions.empty() ? "" : std::to_string(assertions.size()) + " checks";
}

/// What every tick of every tip is held against, whatever the test is about.
class Probe::Watch {
public:
    Watch(Probe& probe, const rz::Growth& growth, const Scene& scene)
        : t(probe), g(growth), s(scene), start_(growth.lengthM()), owed_(growth.owedM()),
          passages_(growth.cost().passages), seen_(growth.decision().number) {
        copy();
    }
    /// @param asked How much this tick was to add; 0 when it was not growing.
    void after(double asked) {
        asked_ += asked;
        const auto& surfaces = s.surfaces;
        const auto& tip = g.tip();
        const bool there = surfaces.valid(tip.instance);
        if (there) {
            t.look(s, tip);
            t.focus_->alongM = g.lengthM();
        }
        t.is("everything is a number", finite(g.tangent()) && std::isfinite(tip.uv.x) &&
                                           std::isfinite(tip.uv.y) && std::isfinite(g.lengthM()) &&
                                           std::isfinite(g.owedM()));
        if (there) {
            const auto& shape = surfaces.shape(tip.instance);
            const bool known = tip.patch < shape.patches.size();
            t.is("the tip stands on a patch there is", known);
            const auto here = known ? evaluate(shape, tip.patch, tip.cursor, tip.uv) : rz::Evaluation{};
            t.is("the surface has a normal under it", here.valid && finite(here.normal) && finite(here.at));
            if (here.valid) {
                t.is("inside the edges of its patch", nearlyInside(shape, tip));
                t.near("its direction lies along the surface", math::dot(g.tangent(), here.normal), 0, 1e-5,
                       "");
                t.near("and has length 1", math::length(g.tangent()), 1, 1e-6, "");
            }
        }
        // Length: nothing is lost, and what is given up at a stop is known.
        const bool stopped = g.state() != rz::GrowthState::Growing && g.state() != rz::GrowthState::Paused;
        const double grown = g.lengthM() - start_, missing = owed_ + asked_ - grown - g.owedM();
        if (!stopped) {
            t.near("asked = grown + owed + written off", missing - written_, 0, 1e-5 * std::max(1., grown),
                   "m");
        } else {
            t.is("a stop writes off, it does not invent", missing - written_ > -1e-5 * std::max(1., grown));
            written_ = missing;
        }
        // What has grown stays.
        const auto points = g.trail().points();
        if (g.trail().revision() != revision_) {
            // The last point may move on while the line goes straight.
            const auto fixed = before_.empty() ? 0 : before_.size() - 1;
            t.is("what has grown stays as it was",
                 points.size() >= fixed &&
                     std::equal(before_.begin(), before_.begin() + std::ptrdiff_t(fixed), points.begin(),
                                [](const rz::TrailPoint& a, const rz::TrailPoint& b) {
                                    return a.at == b.at && a.alongM == b.alongM;
                                }));
            joined(fixed);
            copy();
        }
        const auto& d = g.decision();
        if (d.number != seen_) {
            seen_ = d.number;
            decided(d);
        }
        passed();
    }
    double writtenOffM() const {
        return written_;
    }

private:
    static bool nearlyInside(const rz::Shape& shape, const rz::SurfaceRef& at) {
        const auto& patch = shape.patches[at.patch];
        if (patch.kind == rz::PatchKind::Mesh) {
            return at.uv.x > -1e-6 && at.uv.y > -1e-6 && at.uv.x + at.uv.y < 1 + 1e-6 &&
                   at.cursor < shape.meshes[patch.data].triangles;
        }
        if (contains(shape, at.patch, at.uv)) {
            return true;
        }
        // On its edge, or as near as numbers say it.
        const auto here = evaluate(shape, at.patch, at.cursor, at.uv);
        const auto on = rz::project(shape, at.patch, here.at, here.normal);
        return on.found && on.distanceM < 1e-3;
    }
    void copy() {
        revision_ = g.trail().revision();
        before_.assign(g.trail().points().begin(), g.trail().points().end());
    }
    void joined(std::size_t from) {
        const auto points = g.trail().points();
        for (const auto& page : g.trail().pages()) {
            if (page.first + page.count <= from) {
                continue;
            }
            const auto own = g.trail().pointsOf(page);
            for (std::size_t k = std::max<std::size_t>(1, from > page.first ? from - page.first : 0);
                 k < own.size(); ++k) {
                const double way = own[k].alongM - own[k - 1].alongM;
                t.is("lengths only grow", way >= 0);
                t.atMost("no jump: a stretch is no longer than its way over the surface",
                         math::length(own[k].at.wide() - own[k - 1].at.wide()) - way, .0005 * H + 1e-4, "m");
            }
        }
        (void)points;
    }
    void decided(const rz::Decision& d) {
        if (t.ring_.size() < 128) {
            t.ring_.push_back(d);
        } else {
            t.ring_[t.ringAt_++ % 128] = d;
        }
        // One move from the goal, and where nothing leads on, there is no fan to choose from.
        bool sane = d.choice != rz::Choice::Fan || (d.count >= 3 && d.count <= rz::mostCandidates);
        for (int k = 0; k < d.count; ++k) {
            sane &= std::isfinite(d.candidates[std::size_t(k)].score);
        }
        t.is("every candidate has a score", sane);
        const auto& r = g.rules();
        if (d.choice == rz::Choice::Fan) {
            const auto& c = d.candidates[std::size_t(d.chosen)];
            t.is("what is taken was tried and leads on",
                 c.tried && (c.end == rz::TraceEnd::Success || c.end == rz::TraceEnd::Deferred));
            // To a goal it may turn more sharply than it wanders, up to 60 degrees: through a joint, right
            // beside the goal, and when it does not get nearer.
            const bool sharp =
                d.distanceM >= 0 &&
                (d.distanceM < .5 * H || g.attempts() > 0 || g.withoutHeadwayM() > .1 * H ||
                 (s.surfaces.valid(d.at.instance) &&
                  s.surfaces.shape(d.at.instance).patches[d.at.patch].kind == rz::PatchKind::Mesh));
            t.atMost("it turns no more than its rules allow", std::abs(d.turnRad) * 180 / std::numbers::pi,
                     sharp ? 60.1 : r.turnDegPerH * r.decideH + .1, "deg");
        }
        idle_ = d.choice == rz::Choice::None ? idle_ + 1 : 0;
        t.atMost("decisions in a row that lead nowhere", idle_, 8, "");
    }
    void passed() {
        const auto count = g.cost().passages;
        const auto passages = g.passages();
        const auto fresh = std::min<std::size_t>(std::size_t(count - passages_), passages.size());
        passages_ = count;
        for (const auto& p : passages.last(fresh)) {
            if (!s.surfaces.valid(p.instance) || p.portal < 0) {
                continue;
            }
            const auto& shape = s.surfaces.shape(p.instance);
            const bool known = std::size_t(p.portal) < shape.portals.size();
            t.is(
                "it went over a border that joins the two", known && [&] {
                    const auto& portal = shape.portals[std::size_t(p.portal)];
                    return (portal.patch[0] == p.from && portal.patch[1] == p.to) ||
                           (portal.patch[1] == p.from && portal.patch[0] == p.to);
                }());
            t.is("and that was open", known && s.surfaces.isOpen(p.instance, std::uint32_t(p.portal)));
        }
    }

    Probe& t;
    const rz::Growth& g;
    const Scene& s;
    double start_, owed_, asked_{}, written_{};
    std::uint64_t passages_{}, seen_{};
    std::uint32_t revision_{};
    int idle_{};
    std::vector<rz::TrailPoint> before_;
};

Probe::Probe(const Library& library, RunResult& result, Control& control)
    : library_(library), result_(result), control_(control) {}
Probe::~Probe() {
    if (result_.first || result_.status == Status::Failed) {
        // In the order they were made.
        std::rotate(ring_.begin(), ring_.begin() + std::ptrdiff_t(ring_.size() < 128 ? 0 : ringAt_ % 128),
                    ring_.end());
        result_.decisions = std::move(ring_);
    }
    if (!scenes_.empty() && !result_.place) {
        result_.place = scenes_.back();
    }
}

Scene& Probe::scene(std::string_view id) {
    scenes_.push_back(library_.make(id));
    auto& scene = *scenes_.back();
    const auto geometry = Library::geometryOf(scene);
    if (result_.scene.empty()) {
        result_.scene = library_.examining() && id == "S1" ? scene.title : std::string(id);
        result_.geometry = geometry;
    } else if (result_.geometry != geometry) {
        result_.scene += "+" + std::string(id);
        result_.geometry = result_.geometry * 1099511628211ull ^ geometry;
    }
    result_.place = scenes_.back();
    return scene;
}
const Anchor& Probe::anchor(const Scene& scene, std::string_view name) const {
    if (const auto* found = scene.anchor(name)) {
        return *found;
    }
    const std::string text = "the scene has no " + std::string(name);
    // In the scene that is kept for this a missing place is a fault; in any other it is only not there.
    if (!library_.examining()) {
        result_.assertions.push_back({"anchor " + std::string(name), "", 1, 0, 0, false, 1, -1, text});
        result_.first = Failure{"anchor " + std::string(name), -1, 0, {}, {}, false};
    }
    throw CannotRun(text);
}

rz::GrowthRules Probe::plain() const {
    rz::GrowthRules r;
    r.ahead = 1;
    r.structure = r.axis = r.edge = r.climb = r.wrap = r.organic = 0;
    r.wideTurnDeg = r.fineTurnDeg = 0;
    r.seed = seed();
    return r;
}
rz::GrowthRules Probe::preset(std::string_view id) {
    const auto* found = library_.presets().find(id);
    if (!found) {
        throw CannotRun("there is no preset " + std::string(id));
    }
    result_.preset = found->id;
    result_.presetVersion = found->version;
    auto rules = result_.key.rules.value_or(found->rules);
    rules.seed = seed();
    return rules;
}

Assertion& Probe::record(std::string_view name, bool passed, double actual, double expected, double tolerance,
                         std::string_view unit, double badness) {
    auto found = std::ranges::find(result_.assertions, name, &Assertion::name);
    std::size_t k = std::size_t(found - result_.assertions.begin());
    if (found == result_.assertions.end()) {
        Assertion fresh;
        fresh.name = name;
        fresh.unit = unit;
        fresh.expected = expected;
        fresh.actual = actual;
        fresh.tolerance = tolerance;
        result_.assertions.push_back(std::move(fresh));
        found = result_.assertions.end() - 1;
        k = result_.assertions.size() - 1;
    }
    badness_.resize(result_.assertions.size(), -1);
    auto& a = *found;
    ++a.made;
    // The first failure stays; before it the worst that still passed.
    if (!passed && a.passed) {
        a.passed = false;
        a.firstTick = tick_;
        a.actual = actual;
        a.expected = expected;
        a.tolerance = tolerance;
        badness_[k] = badness;
        if (!result_.first) {
            result_.first = focus_.value_or(Failure{});
            result_.first->assertion = a.name;
            result_.first->tick = tick_;
        }
    } else if (a.passed && (badness > badness_[k])) {
        a.actual = actual;
        a.expected = expected;
        a.tolerance = tolerance;
        badness_[k] = badness;
    }
    return a;
}
bool Probe::is(std::string_view name, bool holds, std::string_view note) {
    auto& a = record(name, holds, holds, 1, 0, "", holds ? 0 : 1);
    if (!holds && a.note.empty()) {
        a.note = note;
    }
    return holds;
}
bool Probe::near(std::string_view name, double actual, double expected, double tolerance,
                 std::string_view unit) {
    const double off = std::abs(actual - expected);
    const bool passed = off <= tolerance; // false for what is not a number
    record(name, passed, actual, expected, tolerance, unit, std::isfinite(off) ? off : 1e300);
    return passed;
}
bool Probe::atMost(std::string_view name, double actual, double most, std::string_view unit) {
    const bool passed = actual <= most;
    record(name, passed, actual, most, 0, unit, std::isfinite(actual) ? actual - most : 1e300).note =
        "at most";
    return passed;
}
bool Probe::atLeast(std::string_view name, double actual, double least, std::string_view unit) {
    const bool passed = actual >= least;
    record(name, passed, actual, least, 0, unit, std::isfinite(actual) ? least - actual : 1e300).note =
        "at least";
    return passed;
}
void Probe::metric(std::string_view name, double value, std::string_view unit) {
    const auto found = std::ranges::find(result_.metrics, name, &Metric::name);
    if (found == result_.metrics.end()) {
        result_.metrics.push_back({std::string(name), std::string(unit), value});
    } else {
        found->value = value;
    }
}
void Probe::warn(std::string text) {
    result_.warnings.push_back(std::move(text));
}
void Probe::event(std::string text) {
    result_.events.push_back("tick " + std::to_string(tick_) + ": " + std::move(text));
}
void Probe::unavailable(std::string what) {
    result_.unavailable.push_back(std::move(what));
}

void Probe::look(const Scene& scene, const rz::SurfaceRef& at) {
    const auto here = scene.inLevel(at);
    focus_ = Failure{{}, tick_, 0, here.at, here.normal, here.valid};
}
void Probe::breathe() {
    while (control_.hold && !control_.stop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (control_.stop) {
        throw BrokenOff{};
    }
}

rz::GrowthState Probe::grow(rz::Growth& growth, Scene& scene, const Until& until,
                            const std::function<void(int)>& before) {
    tick_ = 0;
    result_.rules = growth.rules();
    Watch watch(*this, growth, scene);
    // Stops of their own that a change may undo, as long as something still happens to the scene.
    const auto over = [&] {
        switch (growth.state()) {
        case rz::GrowthState::Growing:
            return false;
        case rz::GrowthState::Blocked:
        case rz::GrowthState::NoRoute:
        case rz::GrowthState::Suspended:
            return !before;
        default:
            return true;
        }
    };
    const double most = until.heights * H;
    for (int k = 0; k < until.ticks && !over() && growth.lengthM() < most; ++k) {
        if (k % 32 == 0) {
            breathe();
        }
        tick_ = k;
        if (before) {
            before(k);
        }
        const auto spent = growth.cost().ticks;
        growth.tick(scene.surfaces);
        ++result_.ticks;
        ++control_.ticks;
        const auto& r = growth.rules();
        // Only a tick that let its clock go on asks for anything: not one it stood still in.
        watch.after(growth.cost().ticks > spent ? r.rateH * r.heightM * r.tickS : 0);
    }
    if (until.settle && growth.owedM() > 1e-7) {
        for (int k = 0; k < 10000 && growth.payOff(scene.surfaces) > 1e-7; ++k) {
            watch.after(0);
            if (k % 32 == 0) {
                breathe();
            }
        }
    }
    tick_ = -1;
    return growth.state();
}
void Probe::run(rz::Growth& growth, const Scene& scene, double heights, int ticks) {
    for (int k = 0; k < ticks && growth.state() == rz::GrowthState::Growing && growth.lengthM() < heights * H;
         ++k) {
        growth.tick(scene.surfaces);
    }
}

void Probe::keep(const rz::Plant::Line& grown, const Scene& scene, std::string label) {
    Line line;
    line.label = std::move(label);
    line.points.reserve(grown.points.size());
    rz::Instance last{};
    for (const auto& page : grown.pages) {
        const bool there = scene.surfaces.valid(page.owner);
        const auto points = grown.points.subspan(page.first, page.count);
        if (!line.points.empty() && !(page.owner == last) && there) {
            // Two that parted: nothing is drawn through the air between them.
            const auto at = scene.surfaces.placement(page.owner).toLevel(points.front().at.wide());
            line.points.back().gap = math::length(at - line.points.back().at.wide()) > .005;
        }
        last = page.owner;
        for (std::size_t k = 0; there && k < points.size(); ++k) {
            const auto& where = scene.surfaces.placement(page.owner);
            line.points.push_back({rz::Point3::of(where.toLevel(points[k].at.wide())),
                                   rz::Point3::of(where.turned(points[k].normal.wide())), points[k].alongM,
                                   false});
        }
    }
    result_.lines.push_back(std::move(line));
}
void Probe::keep(const rz::Plant& plant, const Scene& scene, const std::string& label) {
    Line whole;
    whole.label = label;
    for (rz::BranchId id = 0; id < plant.size(); ++id) {
        keep(plant.line(id), scene, label);
        const auto branch = std::move(result_.lines.back().points);
        result_.lines.pop_back();
        if (!whole.points.empty()) {
            whole.points.back().gap = true;
        }
        whole.points.insert(whole.points.end(), branch.begin(), branch.end());
    }
    result_.lines.push_back(std::move(whole));
}

void Probe::onSurface(std::span<const rz::Plant::Line> lines, const Scene& scene, const Reference& reference,
                      const std::function<double(rz::Role)>& toleranceM, double inCorners) {
    std::uint64_t known = 0, unknown = 0, off = 0;
    double worst = 0, sum = 0;
    for (const auto& line : lines) {
        for (const auto& page : line.pages) {
            if (!scene.surfaces.valid(page.owner)) {
                continue;
            }
            const auto& shape = scene.surfaces.shape(page.owner);
            const auto points = line.points.subspan(page.first, page.count);
            for (std::size_t k = 1; k < points.size(); ++k) {
                const auto a = points[k - 1].at.wide(), b = points[k].at.wide();
                const auto na = points[k - 1].normal.wide(), nb = points[k].normal.wide();
                const auto role = shape.patches[points[k].patch].role;
                const double allowed = toleranceM(role);
                const int pieces = std::max(2, int(math::length(b - a) / (.02 * H)));
                for (int q = 0; q < pieces; ++q) {
                    const double share = (q + .5) / pieces;
                    const auto at = a + (b - a) * share;
                    auto normal = na * (1 - share) + nb * share;
                    normal = math::length(normal) > 1e-6 ? math::normalized(normal) : nb;
                    const auto found = reference.nearest(at, normal);
                    if (!found.covered) {
                        ++unknown;
                        continue;
                    }
                    ++known;
                    sum += found.distanceM;
                    worst = std::max(worst, found.distanceM);
                    look(scene.surfaces.placement(page.owner).toLevel(at),
                         scene.surfaces.placement(page.owner).turned(normal));
                    focus_->alongM = points[k].alongM;
                    char name[80];
                    std::snprintf(name, sizeof name, "off the cast on a %s",
                                  std::string(nameOf(role)).c_str());
                    if (inCorners > 0 && found.distanceM > allowed) {
                        ++off;
                        atMost("off the cast in a corner of three coves", found.distanceM,
                               tolerance("shell.corner"), "m");
                    } else {
                        atMost(name, found.distanceM, allowed, "m");
                    }
                }
            }
        }
    }
    metric("furthest from the cast", worst * 1000, "mm");
    metric("mean distance from the cast", known ? sum / double(known) * 1000 : 0, "mm");
    metric("places compared", double(known), "");
    if (inCorners > 0 && known > 0) {
        atMost("of the line in such corners", 100. * double(off) / double(known), 100 * inCorners, "%");
    }
    if (unknown * 20 > known) {
        char text[120];
        std::snprintf(text, sizeof text, "%.1f %% of the line lies where the cast says nothing",
                      100. * double(unknown) / double(known + unknown));
        warn(text);
    }
    is("there was something to compare with", known > 0);
}
} // namespace atlas::rhizome
