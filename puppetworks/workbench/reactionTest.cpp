#include "workbench/reactionTest.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace puppetworks {

double ReactionTest::random() {
    // (xorshift64*: only for the shuffle and the gaps)
    state_ ^= state_ >> 12;
    state_ ^= state_ << 25;
    state_ ^= state_ >> 27;
    return double((state_ * 2685821657736338717ull) >> 11) / 9007199254740992.0;
}

double ReactionTest::gap(double now) {
    return now + 1.2 + random() * 1.3;
}

void ReactionTest::start(double now) {
    flashes_ = {1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0};
    for (std::size_t i = flashes_.size() - 1; i > 0; --i) {
        const auto j = std::size_t(std::floor(random() * double(i + 1)));
        std::swap(flashes_[i], flashes_[j]);
    }
    running_ = true;
    shown_ = false;
    hasOnset_ = false;
    index_ = 0;
    nextAt_ = now + 1.5;
    answers_.clear();
    falseAlarms_ = early_ = missed_ = 0;
    message_.clear();
}

void ReactionTest::stop() {
    running_ = false;
    message_ = "Stopped.";
}

void ReactionTest::next(double now) {
    ++index_;
    if (index_ >= count()) {
        index_ = count() - 1;
        finish();
        return;
    }
    shown_ = false;
    hasOnset_ = false;
    nextAt_ = gap(now);
}

void ReactionTest::advance(double now) {
    if (!running_) {
        return;
    }
    if (!shown_ && now >= nextAt_) {
        shown_ = true;
        hasOnset_ = true;
        onset_ = now; // the frame that draws the flash is its onset
    } else if (shown_ && hasOnset_ && now - onset_ > 1.0) {
        if (flashes_[std::size_t(index_)]) {
            ++missed_;
        }
        next(now);
    }
}

void ReactionTest::press(double now) {
    if (!running_) {
        return;
    }
    if (shown_ && hasOnset_) {
        const double ms = (now - onset_) * 1000;
        if (!flashes_[std::size_t(index_)]) {
            ++falseAlarms_;
        } else if (ms < 100) {
            ++early_;
        } else {
            answers_.push_back(ms);
        }
        next(now);
    } else {
        ++early_; // before the flash: it waits again
        nextAt_ = gap(now);
    }
}

void ReactionTest::finish() {
    running_ = false;
    std::vector<double> g = answers_;
    std::sort(g.begin(), g.end());
    const std::size_t n = g.size();
    char text[64];
    if (n < 4) {
        std::snprintf(text, sizeof text, "Too few answers (%zu) - try again.", n);
        message_ = text;
        return;
    }
    median_ = n % 2 ? g[(n - 1) / 2] : (g[n / 2 - 1] + g[n / 2]) / 2;
    double mean = 0;
    for (const double v : g) {
        mean += v;
    }
    mean /= double(n);
    double sum = 0;
    for (const double v : g) {
        sum += (v - mean) * (v - mean);
    }
    spread_ = std::sqrt(sum / double(n - 1));
    hasResult_ = true;
    message_ = "done";
}

double ReactionTest::reactMs(double lagMs) const {
    return std::clamp(std::floor((median_ - lagMs) / 10 + 0.5) * 10, 0.0, 600.0);
}

std::string ReactionTest::status(double lagMs) const {
    char text[400];
    if (running_) {
        std::snprintf(text, sizeof text,
                      "Testing %d / %d: yellow - press J, X or Space at once; blue - do not. Esc stops.",
                      index_ + 1, count());
        return text;
    }
    if (message_ == "done") {
        const double react = reactMs(lagMs);
        int used = std::snprintf(text, sizeof text, "Measured %.0f ms (median of %zu), spread ±%.0f ms",
                                 std::floor(median_ + 0.5), answers_.size(), std::floor(spread_ + 0.5));
        const auto add = [&](const char* format, int number) {
            if (number) {
                used += std::snprintf(text + used, sizeof text - std::size_t(used), format, number);
            }
        };
        add(", %d pressed at blue", falseAlarms_);
        add(", %d too early", early_);
        add(", %d missed", missed_);
        std::snprintf(text + used, sizeof text - std::size_t(used),
                      ": the reaction time set to %.0f ms - with the system delay a lead of %.0f ms.", react,
                      react + lagMs);
        return text;
    }
    return message_;
}

} // namespace puppetworks
