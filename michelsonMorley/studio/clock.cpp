#include "studio/clock.hpp"

#include "prkos/aether/random.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace michelsonMorley {
namespace {
constexpr std::array<double, 5> speedList{.1, .25, .5, 1, 2};
/// Whole steps in an accumulator are counted with this slack, so 0.1 s of 1/60 s steps is 6, not 5.99999.
constexpr double slack = 1e-9;
} // namespace

PreviewClock::PreviewClock(ClockSettings settings) : config(settings) {
    if (!(config.stepSeconds > 0)) {
        config.stepSeconds = 1. / 60;
    }
}

void PreviewClock::setStepSeconds(double stepSeconds) {
    if (!(stepSeconds > 0)) {
        return;
    }
    const double now = seconds();
    const double inSeconds = double(in) * config.stepSeconds, outSeconds = double(out) * config.stepSeconds;
    config.stepSeconds = stepSeconds;
    accumulator = 0;
    if (loopOn) {
        in = nearestStep(inSeconds, stepSeconds);
        out = std::max(in + 1, nearestStep(outSeconds, stepSeconds));
    }
    current = nearestStep(now, stepSeconds);
}

void PreviewClock::play() {
    running = true;
}

void PreviewClock::pause() {
    running = false;
    accumulator = 0;
}

void PreviewClock::setSpeed(double speed) {
    if (speed > 0 && std::isfinite(speed)) {
        rate = speed;
    }
}

std::span<const double> PreviewClock::speeds() {
    return speedList;
}

void PreviewClock::moveTo(std::int64_t step) {
    current = std::max<std::int64_t>(0, step);
    if (loopOn && current >= out) {
        current = in;
        ++wraps;
    }
}

void PreviewClock::stepForward() {
    moveTo(current + 1);
}

void PreviewClock::stepBack() {
    const std::int64_t floor = loopOn ? in : 0;
    current = std::max(floor, current - 1);
}

void PreviewClock::restart() {
    current = loopOn ? in : 0;
    accumulator = 0;
}

void PreviewClock::seekStep(std::int64_t step) {
    current = std::max<std::int64_t>(0, step);
    accumulator = 0;
}

void PreviewClock::seekSeconds(double seconds) {
    seekStep(nearestStep(seconds, config.stepSeconds));
}

std::int64_t PreviewClock::nearestStep(double seconds, double stepSeconds) {
    if (!(seconds > 0) || !(stepSeconds > 0)) {
        return 0;
    }
    return std::int64_t(std::floor(seconds / stepSeconds + .5 + slack));
}

void PreviewClock::setLoop(std::int64_t loopIn, std::int64_t loopOut) {
    if (loopOut <= loopIn) {
        return;
    }
    in = std::max<std::int64_t>(0, loopIn);
    out = std::max(in + 1, loopOut);
    loopOn = true;
    if (current < in || current >= out) {
        current = in;
    }
}

void PreviewClock::clearLoop() {
    loopOn = false;
}

ClockTick PreviewClock::advance(double elapsedSeconds, std::int64_t workerStep) {
    ClockTick tick;
    if (!running || !(elapsedSeconds > 0)) {
        tick.step = current;
        return tick;
    }
    sinceHeld += elapsedSeconds;
    accumulator += elapsedSeconds * rate;
    if (accumulator > config.maxCatchUpSeconds) {
        // After a stall the time is dropped, not caught up in a burst.
        tick.droppedSeconds += accumulator - config.maxCatchUpSeconds;
        accumulator = config.maxCatchUpSeconds;
    }
    const auto wanted = std::int64_t(std::floor(accumulator / config.stepSeconds + slack));
    // The lead over the worker: a worker past the clock (still on an older target) holds it.
    const std::int64_t lead = current - workerStep;
    const std::int64_t allowed = lead < 0 ? 0 : std::max<std::int64_t>(0, config.maxLeadSteps - lead);
    const std::int64_t steps = std::min(wanted, allowed);
    accumulator -= double(wanted) * config.stepSeconds;
    accumulator = std::max(accumulator, 0.);
    if (steps < wanted) {
        tick.droppedSeconds += double(wanted - steps) * config.stepSeconds;
        tick.heldByWorker = true;
        sinceHeld = 0;
    }
    for (std::int64_t k = 0; k < steps; ++k) {
        const std::uint64_t before = wraps;
        moveTo(current + 1);
        tick.wrapped = tick.wrapped || wraps != before;
    }
    tick.advanced = int(steps);
    tick.step = current;
    droppedTotal += tick.droppedSeconds;
    return tick;
}

bool SeedControl::randomize(std::uint64_t entropy) {
    if (locked) {
        return false;
    }
    std::uint32_t next =
        prkos::aether::mix32(std::uint32_t(entropy) ^ prkos::aether::mix32(std::uint32_t(entropy >> 32)));
    if (next == seed) {
        next = prkos::aether::mix32(next + 1);
    }
    seed = next;
    return true;
}
} // namespace michelsonMorley
