/// @file Tests of the toolkit's head-less half: graph layout, value/pixel mapping, hit-testing, drag limits,
/// grid steps, dashes, readouts, and the parameter panel's slider rules over tables of sliders.
///
///     toolkit_tests <case>      runs one case (see `cases` below); no argument runs them all
#include "toolkit/graph.hpp"
#include "toolkit/params.hpp"

#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using prkos::math::Vec2;
using namespace toolkit;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}

Graph speedGraph() {
    Graph graph;
    graph.x = {.minimum = 0, .maximum = 1.2, .gridStep = 0.2, .unit = "s"};
    graph.y = {.minimum = 0, .maximum = 12, .gridStep = 2, .unit = "m/s"};
    return graph;
}

void layoutAndMapping() {
    Graph graph = speedGraph();
    GraphLayout layout = layoutGraph(graph, graph.x, graph.y, 400, 200);
    const PixelRect& plot = layout.mapping.plot();
    require(near(plot.left, 28) && near(plot.top, 8), "the plot starts inside the margins");
    require(near(plot.width, 400 - 28 - 8) && near(plot.height, 200 - 8 - 18), "the plot fills the rest");
    require(near(layout.mapping.pixelX(0), plot.left) && near(layout.mapping.pixelX(1.2), plot.right()),
            "x runs from the plot's left to its right");
    require(near(layout.mapping.pixelY(0), plot.bottom()) && near(layout.mapping.pixelY(12), plot.top),
            "y runs upwards");
    for (const Vec2 v : {Vec2{0.3, 4.5}, Vec2{1.1, 11.0}, Vec2{-0.2, 13.0}}) {
        const Vec2 back = layout.mapping.value(layout.mapping.pixel(v));
        require(near(back.x, v.x, 1e-12) && near(back.y, v.y, 1e-12), "pixels map back to the same values");
    }

    // Interface scale multiplies the margins.
    const GraphLayout scaled = layoutGraph(graph, graph.x, graph.y, 800, 400, 2);
    require(near(scaled.mapping.plot().left, 56) && near(scaled.mapping.plot().height, 400 - 52),
            "the margins scale with the interface");

    // Lanes stack between the plot and the x labels, the last one lowest.
    graph.lanes.resize(2);
    layout = layoutGraph(graph, graph.x, graph.y, 400, 200);
    require(layout.laneCount == 2, "two lanes are laid out");
    require(near(layout.lanes[1].bottom(), 200 - 18 - 3), "the last lane ends one gap above the labels");
    require(near(layout.lanes[0].top, 200 - 18 - 2 * 14), "lanes are 11 px with a 3 px gap");
    require(near(layout.mapping.plot().bottom(), layout.lanes[0].top - 4), "the plot ends 4 px above them");
    require(near(layout.lanesTop, layout.lanes[0].top) && near(layout.lanesBottom, layout.lanes[1].bottom()),
            "the lanes' block spans both");

    // A degenerate axis is shown as a unit range rather than dividing by zero.
    graph.x.maximum = graph.x.minimum;
    layout = layoutGraph(graph, graph.x, graph.y, 400, 200);
    require(std::isfinite(layout.mapping.pixelX(0.5)), "a zero-width axis still maps");
}

void hitTesting() {
    Graph graph = speedGraph();
    graph.lanes.resize(1);
    graph.handles.push_back({.at = {0.2, 6}, .shape = HandleShape::Square});
    graph.handles.push_back({.at = {0.25, 6}, .shape = HandleShape::Round});
    graph.handles.push_back({.at = {0.8, 0}, .shape = HandleShape::Bar, .lane = 0});
    const GraphLayout layout = layoutGraph(graph, graph.x, graph.y, 400, 200);
    const Vec2 first = layout.mapping.pixel(graph.handles[0].at);
    const Vec2 second = layout.mapping.pixel(graph.handles[1].at);

    require(hitHandle(graph, layout, first + Vec2{-2, 1}) == 0u, "the nearest handle is taken");
    require(hitHandle(graph, layout, second + Vec2{2, 0}) == 1u, "the other one when nearer to it");
    require(!hitHandle(graph, layout, first + Vec2{0, 40}), "nothing beyond the grab radius");
    require(hitHandle(graph, layout, first + Vec2{0, 11.9}) == 0u, "within 12 px it grabs");
    require(!hitHandle(graph, layout, first + Vec2{0, 12}), "at 12 px it does not");

    // A bar is grabbed anywhere over the lanes by its x alone, and not from the plot.
    const double barX = layout.mapping.pixelX(0.8);
    const float laneMiddle = layout.lanes[0].top + layout.lanes[0].height / 2;
    require(hitHandle(graph, layout, {barX + 5, laneMiddle}) == 2u, "a bar is taken over its lane");
    require(hitHandle(graph, layout, {barX - 5, layout.lanesTop - 2}) == 2u, "and just above it");
    require(!hitHandle(graph, layout, {barX, layout.mapping.pixelY(0) - 30}), "but not from the plot");

    // The radius scales with the interface.
    const GraphLayout scaled = layoutGraph(graph, graph.x, graph.y, 800, 400, 2);
    require(hitHandle(graph, scaled, scaled.mapping.pixel(graph.handles[0].at) + Vec2{0, -20}) == 0u,
            "the grab radius doubles with the scale");

    // Of two handles in the same place, the first wins.
    graph.handles[1].at = graph.handles[0].at;
    require(hitHandle(graph, layout, first) == 0u, "the first of equals is taken");
}

void dragLimits() {
    const DragLimits free{};
    require(free.apply({1.234, -5.5}) == Vec2{1.234, -5.5}, "no limits leave the point");
    const DragLimits held{.minX = 0.1, .maxX = 0.9, .minY = 0, .stepX = 0.05};
    const Vec2 a = held.apply({0.432, -3});
    require(near(a.x, 0.45) && near(a.y, 0), "rounded to the step, held at the bottom");
    require(near(held.apply({2, 1}).x, 0.9), "held at the right");
    require(near(held.apply({-1, 1}).x, 0.1), "held at the left");
    const DragLimits steppedY{.maxY = 10, .stepY = 0.5};
    require(near(steppedY.apply({0, 3.74}).y, 3.5) && near(steppedY.apply({0, 12}).y, 10),
            "y steps and holds");
}

void gridAndText() {
    require(near(niceStep(10), 2) && near(niceStep(1.2), 0.2) && near(niceStep(12, 4), 5) &&
                near(niceStep(0.07), 0.01),
            "round steps of 1, 2 and 5");
    const std::vector<double> lines = gridLines({.minimum = 0, .maximum = 1.2, .gridStep = 0.2});
    require(lines.size() == 7 && near(lines.back(), 1.2, 1e-9), "the last line a hair past the end stays");
    const std::vector<double> negative = gridLines({.minimum = -0.3, .maximum = 0.5, .gridStep = 0.25});
    require(negative.size() == 4 && near(negative[0], -0.25) && negative[1] == 0 && near(negative[3], 0.5),
            "multiples of the step");

    require(axisDecimals({.gridStep = 2}) == 0 && axisDecimals({.gridStep = 0.25}) == 2 &&
                axisDecimals({.gridStep = 0.2, .decimals = 3}) == 3,
            "decimals as the step needs, or as given");
    require(formatValue(6.3, 2, "m/s") == "6.30 m/s", "value and unit");
    require(formatValue(-0.001, 2, "") == "0.00", "no minus on a value that rounds to zero");
    require(formatValue(35, 0, "°") == "35°" && formatValue(40, 0, "%") == "40%",
            "degrees and percent stick to the number");

    GraphTrace trace{.points = {{0, 0}, {1, 10}, {2, 10}}};
    require(traceValueAt(trace, 0.25) == 2.5 && traceValueAt(trace, 1.5) == 10, "linear between points");
    require(!traceValueAt(trace, 2.5) && !traceValueAt(trace, -1), "nothing outside the trace");
}

void dashes() {
    const std::vector<Vec2> line{{0, 0}, {10, 0}, {10, 10}};
    std::vector<std::pair<Vec2, Vec2>> out;
    forEachDash(line, 4, 2, [&](Vec2 a, Vec2 b) { out.emplace_back(a, b); });
    // 20 px of 6 px periods: dashes at 0-4, 6-10, then 12-16 (round the corner: 10,2-10,6), 18-20.
    require(out.size() == 4, "four dashes along 20 px of 4 + 2");
    require(out[0].first == Vec2{0, 0} && out[0].second == Vec2{4, 0}, "the first dash starts at the start");
    require(out[1].first == Vec2{6, 0} && out[1].second == Vec2{10, 0}, "the second ends at the corner");
    require(near(out[2].first.y, 2) && near(out[2].second.y, 6) && out[2].first.x == 10,
            "the pattern runs on round the corner");
    require(near(out[3].first.y, 8) && near(out[3].second.y, 10), "the last dash is cut at the end");
    int none = 0;
    forEachDash(std::span<const Vec2>(line.data(), 1), 4, 2, [&](Vec2, Vec2) { ++none; });
    require(none == 0, "a single point draws nothing");
}

void builder() {
    Graph graph = speedGraph();
    {
        GraphBuilder build(graph);
        for (int i = 0; i < 3; ++i) {
            GraphTrace& t = build.trace();
            for (int k = 0; k < 100; ++k) {
                t.points.push_back({k * 0.01, double(i)});
            }
        }
        build.lane().name = "R foot";
        build.area().top = {{0, 0}, {0.5, 1}};
        build.area().top = {{0.6, 0}, {0.9, 1}};
        build.handle().at = {1, 2};
        build.label().text = "Ta 0.24 s";
        build.graph().marker = GraphMarker{.at = {0.2, 3}};
    }
    require(graph.traces.size() == 3 && graph.lanes.size() == 1 && graph.lanes[0].areas.size() == 2 &&
                graph.handles.size() == 1 && graph.labels.size() == 1 && graph.marker,
            "the builder hands out what was described");
    const Vec2* storage = graph.traces[0].points.data();
    const std::size_t capacity = graph.traces[0].points.capacity();
    {
        GraphBuilder build(graph);
        GraphTrace& t = build.trace();
        require(t.points.empty() && t.points.capacity() == capacity, "a reused trace keeps its storage");
        t.points.push_back({0, 0});
        build.lane();
        build.area().top.push_back({0, 0});
    }
    require(graph.traces.size() == 1 && graph.traces[0].points.data() == storage, "the same storage is used");
    require(graph.lanes[0].areas.size() == 1 && graph.handles.empty() && graph.labels.empty() &&
                !graph.marker,
            "what was not described again is gone, the marker too");
    bool threw = false;
    try {
        GraphBuilder build(graph);
        for (std::size_t i = 0; i <= maxLanes; ++i) {
            build.lane();
        }
    } catch (const std::length_error&) {
        threw = true;
    }
    require(threw, "more lanes than a graph lays out are refused");
}

// ---- parameters ---------------------------------------------------------------------------------

struct Tuning {
    double speed = 9.6 * 25; // units of 4 cm per second, shown in m/s
    double angle = 35;
    int count = 3;
};
struct MemberSlider { // like prkos::platformer::ParamSlider
    double Tuning::* member;
    std::string_view label;
    double minimum, maximum, step, unitsPerDisplayUnit;
    std::string_view unit;
    constexpr int decimals() const {
        return 3;
    }
};
struct OwnSlider { // like seedAndSprocket::play::Slider: converts on its own
    int Tuning::* whole;
    std::string_view label;
    double minimum, maximum, step;
    std::string_view unit;
    double shown(const Tuning& t) const {
        return t.*whole;
    }
    void set(Tuning& t, double v) const {
        t.*whole = static_cast<int>(std::lround(v));
    }
};

void stepping() {
    const SliderSpec spec{.label = "Run speed", .minimum = 1, .maximum = 12, .step = 0.1, .unit = "m/s"};
    require(decimalsFor(1) == 0 && decimalsFor(0.5) == 1 && decimalsFor(0.1) == 1 && decimalsFor(0.05) == 2,
            "decimals for a step");
    require(decimalsOf(spec) == 1, "the step's decimals unless given");
    require(stepped(spec, 9.64) == 9.6 && stepped(spec, 9.66) == 9.7, "rounded to the step");
    require(stepped(spec, 0.3) == 1 && stepped(spec, 40) == 12, "held to the range");
    require(stepped(spec, 1.3) == 1.3, "no binary residue: 1.3 and not 1.3000000000000003");
    require(stepped(spec, std::nan("")) == 1, "not a number goes to the minimum");
    const SliderSpec odd{.minimum = 0, .maximum = 1, .step = 0.4};
    require(near(stepped(odd, 1), 0.8), "a range of no whole number of steps stays below its top");
    const SliderSpec free{.minimum = 0, .maximum = 1};
    require(stepped(free, 0.123456) == 0.123456, "a continuous slider is only held to its range");
    const SliderSpec reversed{.minimum = 5, .maximum = -5, .step = 1};
    require(stepped(reversed, 7) == 5 && stepped(reversed, -2.4) == -2, "a reversed range works too");

    require(!differs(spec, 9.64, 9.6) && differs(spec, 9.66, 9.6), "differs by what the slider shows");
    require(formatValue(spec, 9.6) == "9.6 m/s", "the value as the slider writes it");
}

void tables() {
    const std::vector<MemberSlider> sliders{{&Tuning::speed, "Run speed", 1, 12, 0.1, 25, "m/s"},
                                            {&Tuning::angle, "Angle", 0, 90, 1, 1, "°"}};
    Tuning values;
    const Tuning defaults;
    const SliderSpec speed = specOf(sliders[0]);
    require(speed.label == "Run speed" && speed.maximum == 12 && speed.unit == "m/s", "spec from the table");
    require(speed.decimals == 3, "the table's own decimals are kept");
    require(near(shownValue(sliders[0], values), 9.6), "a member shown in display units");
    setShownValue(sliders[0], values, 4);
    require(near(values.speed, 100), "and set from them");
    require(differs(speed, shownValue(sliders[0], values), shownValue(sliders[0], defaults)),
            "a changed member differs from its default");
    resetValue(sliders[0], values, defaults);
    require(values.speed == defaults.speed, "reset restores the member exactly");

    // Pointers to sliders work as table elements, as do sliders with their own conversion.
    const MemberSlider* pointer = &sliders[1];
    require(&sliderOf(pointer) == pointer && &sliderOf(sliders[1]) == &sliders[1], "elements or pointers");
    const OwnSlider count{&Tuning::count, "Count", 0, 9, 1, ""};
    setShownValue(count, values, 6.7);
    require(values.count == 7 && shownValue(count, values) == 7, "a slider's own set and shown are used");
    resetValue(count, values, defaults);
    require(values.count == 3, "and reset through them");
    require(specOf(count).decimals == -1 && decimalsOf(specOf(count)) == 0, "decimals from the step");
}

struct Case {
    const char* name;
    std::function<void()> run;
};
const Case cases[] = {
    {"graph-layout", layoutAndMapping}, {"graph-hit-testing", hitTesting},
    {"graph-drag-limits", dragLimits},  {"graph-grid-and-text", gridAndText},
    {"graph-dashes", dashes},           {"graph-builder", builder},
    {"params-stepping", stepping},      {"params-tables", tables},
};

} // namespace

int main(int argc, char** argv) {
    const std::string_view only = argc > 1 ? argv[1] : "";
    int failed = 0;
    int ran = 0;
    for (const Case& c : cases) {
        if (!only.empty() && only != c.name) {
            continue;
        }
        ++ran;
        try {
            c.run();
            std::printf("ok   %s\n", c.name);
        } catch (const std::exception& e) {
            ++failed;
            std::printf("FAIL %s: %s\n", c.name, e.what());
        }
    }
    if (ran == 0) {
        std::printf("no case named %.*s\n", int(only.size()), only.data());
        return 2;
    }
    return failed == 0 ? 0 : 1;
}
