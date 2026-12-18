/// @file
/// @brief The reaction test of the Hit timing card ("Measure my reaction"), head-less.
/// @details The prototype's `rtStart` ... `rtEnd`: twelve flashes 1.2-2.5 s apart in the middle of the view,
/// eight yellow (press J, X or Space at once) and four blue (do not): a go / no-go, choosing whether this is
/// the one as picking a way does. The time is from the frame that draws a flash to the key: the whole loop
/// (the display, the reaction, the keyboard). Under 100 ms is too early (a guess); none within a second is
/// missed; a key before the flash makes it wait again. The reaction time it gives is the median less the
/// system's delay, so that the lead is what was measured; the spread of the answers is kept.
///
/// Time is the caller's: seconds on any clock, the same one in every call. The shuffle and the gaps come
/// from the test's own generator, seeded at construction, so a run can be repeated.
///
/// @code
///   puppetworks::ReactionTest test(/*seed=*/42);
///   test.start(now);
///   // every frame while it runs:
///   test.advance(now);                                  // the flash due is shown, one shown 1 s ended
///   if (test.flashShown()) drawCircle(test.flashIsGo() ? yellow : blue);
///   // on J, X or Space:
///   test.press(now);
///   if (!test.running() && test.hasResult()) { timing.reactMs = test.reactMs(timing.lagMs); }
/// @endcode
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace puppetworks {

class ReactionTest {
public:
    explicit ReactionTest(std::uint64_t seed = 0x9e3779b97f4a7c15ull) : state_(seed ? seed : 1) {}

    /// @brief Begin a run at `now` seconds: the first flash is 1.5 s away.
    void start(double now);
    /// @brief Stop it ("Stopped.").
    void stop();
    /// @brief Run its clock to `now`: show the flash that is due, end one shown a second.
    void advance(double now);
    /// @brief A key (J, X or Space) went down at `now`.
    void press(double now);

    bool running() const {
        return running_;
    }
    /// @return A flash is on screen (`advance` has drawn it).
    bool flashShown() const {
        return running_ && shown_;
    }
    /// @return The flash on screen is yellow (press), else blue (do not).
    bool flashIsGo() const {
        return flashes_[index_] != 0;
    }
    int index() const {
        return index_;
    }
    int count() const {
        return int(flashes_.size());
    }

    /// @brief What the last finished run measured.
    bool hasResult() const {
        return hasResult_;
    }
    double medianMs() const {
        return median_;
    }
    /// @return The spread of the answers, ms (the sample standard deviation); 0 until a run measured one.
    double spreadMs() const {
        return spread_;
    }
    /// @return The reaction time to set: the median less `lagMs`, to tens of ms, within 0 .. 600.
    double reactMs(double lagMs) const;
    /// @brief The line the card shows: what is going on, or the last result (set with `lagMs` and the
    /// reaction it gave).
    std::string status(double lagMs) const;

private:
    double random();
    double gap(double now);
    void next(double now);
    void finish();

    std::uint64_t state_;
    bool running_ = false;
    bool shown_ = false;
    bool hasOnset_ = false;
    double onset_ = 0;
    double nextAt_ = 0;
    int index_ = 0;
    std::vector<int> flashes_ = std::vector<int>(12, 1);
    std::vector<double> answers_;
    int falseAlarms_ = 0, early_ = 0, missed_ = 0;
    bool hasResult_ = false;
    double median_ = 0, spread_ = 0;
    std::string message_;
};

} // namespace puppetworks
