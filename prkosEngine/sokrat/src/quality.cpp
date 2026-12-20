#include "prkos/sokrat/quality.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace prkos::sokrat {
const char* reasonName(QualityDecision::Reason reason) {
    switch (reason) {
    case QualityDecision::Reason::Shadows:
        return "shadows";
    case QualityDecision::Reason::Picture:
        return "picture";
    case QualityDecision::Reason::NoGain:
        return "no gain";
    case QualityDecision::Reason::Reserve:
        break;
    }
    return "reserve";
}

QualityGovernor::QualityGovernor(const QualityLimits& given, std::vector<QualitySetting> all)
    : limits(given), known(std::move(all)), state(known.size()) {
    for (std::size_t i = 0; i < known.size(); ++i) {
        if (known[i].least < known[i].best) {
            throw std::invalid_argument(known[i].name + ": the least quality allowed is above the best");
        }
        state[i].now = known[i].best;
        state[i].raiseAfter = limits.reserveSeconds;
    }
}

double QualityGovernor::slowest(double from, double to) const {
    sorted.clear();
    for (const auto& frame : window) {
        if (frame.at > from && frame.at <= to) {
            sorted.push_back(frame.workMs);
        }
    }
    if (sorted.empty()) {
        return 0;
    }
    const auto nth = sorted.begin() + std::ptrdiff_t(.95 * double(sorted.size() - 1));
    std::ranges::nth_element(sorted, nth);
    return *nth;
}

const QualityDecision* QualityGovernor::change(QualityDecision::Reason reason, std::size_t setting, int to,
                                               double beforeMs, double expectedMs) {
    last = {.reason = reason,
            .setting = setting,
            .from = state[setting].now,
            .to = to,
            .atSeconds = clock,
            .beforeMs = beforeMs,
            .expectedMs = expectedMs};
    state[setting].now = to;
    open = true;
    window.clear();
    since = clock + limits.settleSeconds;
    roomSince = -1;
    return &last;
}

const QualityDecision* QualityGovernor::judge(double nowMs) {
    open = false;
    judged = true;
    last.afterMs = nowMs;
    State& s = state[last.setting];
    if (last.reason == QualityDecision::Reason::Reserve) {
        return nullptr;
    }
    if (nowMs <= last.beforeMs * (1 - limits.leastGain)) {
        s.gains.push_back(last.beforeMs / std::max(nowMs, 1e-6));
        s.closedFor = 0;
        return nullptr;
    }
    s.closedFor = std::min(std::max(limits.tryAgainSeconds, 2 * s.closedFor), limits.longestSeconds);
    s.closedUntil = clock + s.closedFor;
    judged = false;
    const auto* back = change(QualityDecision::Reason::NoGain, last.setting, last.from, nowMs, last.beforeMs);
    open = false; // it leads back to where it was: nothing to wait for
    return back;
}

const QualityDecision* QualityGovernor::lower(double nowMs) {
    // Every quarter of the window: not one bad moment, wherever it lies.
    const double quarter = limits.windowSeconds / 4;
    for (int k = 0; k < 4; ++k) {
        if (!tooSlow(slowest(clock - (k + 1) * quarter, clock - k * quarter))) {
            return nullptr;
        }
    }
    // A GPU that is behind shows it a frame later: a late frame is the shadows' if they were cast in it or in
    // the one before.
    std::size_t late = 0, lateWithShadows = 0, others = 0, othersLate = 0;
    bool before = false;
    for (const auto& frame : window) {
        const bool shadows = frame.shadows || before, slow = tooSlow(frame.workMs);
        before = frame.shadows;
        late += slow;
        lateWithShadows += slow && shadows;
        others += !shadows;
        othersLate += slow && !shadows;
    }
    const auto step = [&](Strain strain) -> const QualityDecision* {
        for (std::size_t i = 0; i < known.size(); ++i) {
            if (known[i].answers == strain && state[i].now < known[i].least &&
                clock >= state[i].closedUntil) {
                auto& after = state[i].raiseAfter;
                after = clock - state[i].raisedAt < limits.tryAgainSeconds
                            ? std::min(2 * after, limits.longestSeconds)
                            : limits.reserveSeconds;
                return change(strain == Strain::Shadows ? QualityDecision::Reason::Shadows
                                                        : QualityDecision::Reason::Picture,
                              i, state[i].now + 1, nowMs, 0);
            }
        }
        return nullptr; // nothing that is allowed answers it: the quality stays
    };
    if (4 * lateWithShadows < 3 * late || 2 * othersLate > others) {
        return step(Strain::Picture);
    }
    // Where shadows are cast in every frame it cannot be told apart. If doing less for them helped nothing,
    // it was not them.
    bool inVain = false;
    for (std::size_t i = 0; i < known.size(); ++i) {
        inVain = inVain || (known[i].answers == Strain::Shadows && clock < state[i].closedUntil);
    }
    return step(inVain ? Strain::Picture : Strain::Shadows);
}

const QualityDecision* QualityGovernor::raise(double nowMs) {
    const double room = limits.reserve * limits.targetMs;
    if (nowMs >= room) {
        roomSince = -1;
        return nullptr;
    }
    if (roomSince < 0) {
        roomSince = clock - limits.windowSeconds; // the window has it already
    }
    // The one that gives back the least, as long as there is room for that as well.
    std::size_t best = known.size();
    for (std::size_t i = 0; i < known.size(); ++i) {
        const auto& gains = state[i].gains;
        if (!gains.empty() && nowMs * gains.back() < room && clock - roomSince >= state[i].raiseAfter &&
            (best == known.size() || gains.back() < state[best].gains.back())) {
            best = i;
        }
    }
    if (best == known.size()) {
        return nullptr;
    }
    const double expected = nowMs * state[best].gains.back();
    state[best].gains.pop_back();
    state[best].raisedAt = clock;
    return change(QualityDecision::Reason::Reserve, best, state[best].now - 1, nowMs, expected);
}

const QualityDecision* QualityGovernor::follow(const QualityFrame& frame) {
    judged = false;
    if (!frame.counts) { // what comes after is measured from the beginning
        window.clear();
        since = std::max(since, clock);
        roomSince = -1;
        return nullptr;
    }
    clock += frame.seconds;
    if (clock <= since) {
        return nullptr;
    }
    window.push_back({clock, frame.workMs, frame.shadowsCast});
    while (window.front().at <= clock - limits.windowSeconds) {
        window.pop_front();
    }
    if (clock - since < limits.windowSeconds || window.size() < limits.leastFrames) {
        return nullptr;
    }
    const double nowMs = slowest(0, clock);
    if (open) {
        return judge(nowMs);
    }
    if (tooSlow(nowMs)) {
        roomSince = -1;
        return lower(nowMs);
    }
    return raise(nowMs);
}
} // namespace prkos::sokrat
