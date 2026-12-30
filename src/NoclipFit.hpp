#pragma once
// Counting a noclip run, without the game: which click to move, and how far, so that the icon gets past a hazard it
// touched. An input has tick, frac, cbf, betweenSteps, down, button and player1.

#include "RunEdit.hpp"
#include "WindowFinder.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace tc {

inline constexpr int kFitFrame = 1000;   // moves are in thousandths of a frame
inline constexpr int kFitFar = 30 * kFitFrame;   // no input moves further than this
inline constexpr size_t kNoInput = runedit::kNone;

struct FitMove {
    size_t click = 0;
    size_t release = kNoInput;   // moves along: the hold stays as long as it was
    int by = 0;
};

// One way to get past the hazard, and how far that input can move between its neighbours.
struct FitOption {
    size_t click = 0;
    size_t release = kNoInput;
    int low = 0;
    int high = 0;
};

template <class Event>
void moveInput(Event& e, int by) {
    // Whole frames keep the part of the frame it was made at.
    if (by % kFitFrame == 0) e.tick += by / kFitFrame * runedit::kStepTicks;
    else runedit::setStep(e, runedit::stepOf(e) + by / static_cast<double>(kFitFrame));
}

template <class Event>
void applyMove(std::vector<Event>& events, FitMove const& move) {
    moveInput(events[move.click], move.by);
    if (move.release != kNoInput) moveInput(events[move.release], move.by);
}

// The last inputs before raw tick `failed`, and the ones after it that could have been made before it. The closest first.
template <class Event>
std::vector<FitOption> fitOptions(std::vector<Event> const& events, int failed) {
    constexpr int kInputs = 6;
    constexpr int kBack = 960;   // raw ticks, 2 seconds
    auto const timeOf = [&](size_t i) { return static_cast<int>(std::lround(runedit::stepOf(events[i]) * kFitFrame)); };
    auto const nextSame = [&](size_t i) {
        for (size_t k = i + 1; k < events.size(); ++k) {
            if (runedit::sameButton(events[k], events[i])) return k;
        }
        return kNoInput;
    };
    // Between frames an input can still count in the step of the hazard.
    auto const before = [&](size_t i) { return events[i].tick < failed + runedit::kStepTicks; };
    std::vector<FitOption> options;
    int inputs = 0;
    for (size_t i = events.size(); i-- > 0 && inputs < kInputs;) {
        if (events[i].tick < failed - kBack) break;
        int const time = timeOf(i);
        int low = std::max(-kFitFar, -time);
        for (size_t k = i; k-- > 0;) {
            if (!runedit::sameButton(events[k], events[i])) continue;
            low = std::max(low, timeOf(k) + 1 - time);
            break;
        }
        size_t const next = nextSame(i);
        // `last` moves too: up to the input after it.
        auto const room = [&](size_t last) {
            size_t const after = nextSame(last);
            return after == kNoInput ? kFitFar : std::clamp(timeOf(after) - 1 - timeOf(last), 0, kFitFar);
        };
        low = std::min(low, 0);
        bool const late = !before(i);
        if (late && time + low >= (failed / runedit::kStepTicks + 1) * kFitFrame) continue;
        if (!late) ++inputs;
        bool const held = events[i].down && next != kNoInput && !events[next].down;
        if (held) options.push_back({i, next, low, late ? 0 : room(next)});
        // A release after the hazard changes nothing about it.
        if (!held || before(next)) options.push_back({i, kNoInput, low, late ? 0 : room(i)});
    }
    std::stable_sort(options.begin(), options.end(), [&](FitOption const& a, FitOption const& b) {
        return std::abs(events[a.click].tick - failed) < std::abs(events[b.click].tick - failed);
    });
    return options;
}

// Looks for the best move past one hazard: first close to the clicks as they are, then further away, then for windows
// that are very narrow.
class ObstacleFit {
public:
    struct Found {
        FitMove move;
        int low = 0;    // everything from here
        int high = 0;   // to here gets past it
        int reach = 0;
    };
    static constexpr int kSame = 6;     // raw ticks: deaths this close to each other are the same
    static constexpr int kClear = 120;  // a quarter of a second further: past the hazard

private:
    struct Pass {
        int range;        // to both sides
        int gap;          // 0: as fine as the finder goes
        size_t options;
    };
    static constexpr Pass kPasses[] = {{5 * kFitFrame, kFitFrame / 2, kNoInput}, {kFitFar, kFitFrame, kNoInput}, {kFitFar, 0, 4}};

    std::vector<FitOption> m_options;
    WindowFinder m_finder;
    std::optional<Found> m_best;
    size_t m_option = 0;
    size_t m_pass = 0;
    size_t m_passes = 0;
    int m_far = 0;
    int m_failed = 0;
    int m_clear = 0;
    bool m_whole = false;
    bool m_running = false;

    bool clears(Found const& f) const { return f.reach >= m_clear; }

    // What gets well past the hazard, with the most room for the click. Else what gets furthest.
    bool better(Found const& a, Found const& b) const {
        if (this->clears(a) != this->clears(b)) return this->clears(a);
        if (!this->clears(a) && std::abs(a.reach - b.reach) > kSame) return a.reach > b.reach;
        return a.high - a.low > b.high - b.low;
    }

    void search(FitOption const& option, int gap) {
        m_finder.begin(std::max(option.low, -m_far), std::min(option.high, m_far), kFitFrame, runedit::kStepTicks, false, gap,
            m_whole ? kFitFrame : 1, true);
        m_running = true;
    }

    void judge(FitOption const& option) {
        auto const w = m_finder.found();
        if (!w || w->own || w->reach <= m_failed + kSame) return;
        Found f{{option.click, option.release, w->middle()}, w->low, w->high, w->reach};
        if (m_whole) {
            f.move.by = static_cast<int>(std::lround(f.move.by / static_cast<double>(kFitFrame))) * kFitFrame;
            if (f.move.by < f.low || f.move.by > f.high) return;
        }
        if (!m_best || this->better(f, *m_best)) m_best = f;
    }

public:
    // `failed`: raw tick of the hazard. A try that gets to `goal` lived. `whole`: the clicks were made on whole frames only.
    void begin(std::vector<FitOption> options, int failed, int goal, bool whole, bool quick) {
        *this = {};
        m_options = std::move(options);
        m_failed = failed;
        m_clear = std::min(goal, failed + kClear);
        m_whole = whole;
        m_passes = whole || quick ? 2 : std::size(kPasses);
    }

    // The next move to try, the same one until its end is reported. Nullopt: done.
    std::optional<FitMove> next() {
        while (m_pass < m_passes) {
            auto const& pass = kPasses[m_pass];
            if (m_option < std::min(m_options.size(), pass.options)) {
                auto const& option = m_options[m_option];
                if (!m_running) {
                    m_far = pass.range;
                    this->search(option, pass.gap);
                }
                if (auto const by = m_finder.next()) return FitMove{option.click, option.release, *by};
                // The window goes on where this pass stopped looking: all of it is needed.
                if (auto const w = m_finder.found(); w && !w->own && m_far < kFitFar &&
                    ((w->openLow && option.low < -m_far) || (w->openHigh && option.high > m_far))) {
                    m_far = kFitFar;
                    this->search(option, kFitFrame);
                    continue;
                }
                m_running = false;
                this->judge(option);
                ++m_option;
                continue;
            }
            if (m_best && (m_pass > 0 || this->clears(*m_best))) break;
            m_option = 0;
            ++m_pass;
        }
        return std::nullopt;
    }

    void report(FindTry const& end) { m_finder.report(end); }
    std::optional<Found> const& best() const { return m_best; }
    bool clear() const { return m_best && this->clears(*m_best); }
};

// The clicks of a noclip run, moved from hazard to hazard. The caller plays them: failed() says where the icon touches
// something, next() and report() try moves there, settle() takes the best one.
template <class Event>
class RunFit {
    // Where in its window the last click is put instead, when nothing gets past the hazard after it.
    static constexpr double kOthers[] = {0.25, 0.75, 0.1, 0.9, 0.4, 0.6};
    static constexpr int kMaxRounds = 12;   // without getting further

    struct Undo {
        std::vector<Event> events;   // before the last move
        ObstacleFit::Found found;
        int hazard = 0;
        int stuckAt = -1;            // the hazard after it, with the click in the middle
        size_t tried = 0;
    };

    // The clicks before a move that only made the icon die a little later.
    struct Before {
        std::vector<Event> events;
        int hazard = 0;
        size_t moves = 0;
    };

    std::vector<Event> m_events;
    std::vector<int> m_moves;
    std::optional<Undo> m_undo;
    std::optional<Before> m_before;
    ObstacleFit m_search;
    int m_hazard = -1;
    int m_furthest = -1;
    int m_rounds = 0;
    int m_changedFrom = INT_MAX;
    bool m_whole = false;

    void take(FitMove const& move) {
        auto const note = [&](size_t i) {
            if (i != kNoInput) m_changedFrom = std::min(m_changedFrom, m_events[i].tick);
        };
        note(move.click);
        applyMove(m_events, move);
        note(move.click);
        std::stable_sort(m_events.begin(), m_events.end(),
            [](Event const& a, Event const& b) { return runedit::stepOf(a) < runedit::stepOf(b); });
    }

public:
    // `whole`: the clicks were made on whole frames only, and stay there.
    void begin(std::vector<Event> events, bool whole) {
        *this = {};
        m_events = std::move(events);
        m_whole = whole;
    }

    // The icon touches a hazard at raw tick `tick`. The run ends at `endTick`.
    void failed(int tick, int endTick) {
        constexpr int kAhead = 480;   // raw ticks, 1 second: a try that lives this long passed
        constexpr int kLeast = 60;
        m_hazard = tick;
        if (tick > m_furthest + ObstacleFit::kSame) {
            m_furthest = tick;
            m_rounds = 0;
        } else {
            ++m_rounds;
        }
        if (m_before && tick > m_before->hazard + ObstacleFit::kClear) m_before.reset();
        m_search.begin(fitOptions(m_events, tick), tick, this->goal(endTick, kAhead, kLeast), m_whole, m_undo && m_undo->tried > 0);
    }

    int goal(int endTick, int ahead = 480, int least = 60) const {
        return std::min(m_hazard + ahead, std::max(endTick, m_hazard + least));
    }

    std::optional<FitMove> next() { return m_search.next(); }
    void report(FindTry const& end) { m_search.report(end); }

    // After the last try. True: the clicks were moved, play them again. False: nothing gets past hazard().
    bool settle() {
        constexpr int kNear = 1200;   // raw ticks: this far a click still has to do with the next hazard
        if (m_rounds <= kMaxRounds) {
            if (auto const& best = m_search.best()) {
                if (!m_before && !m_search.clear()) m_before = Before{m_events, m_hazard, m_moves.size()};
                m_undo = Undo{m_events, *best, m_hazard};
                m_moves.push_back(best->move.by);
                this->take(best->move);
                return true;
            }
            // Maybe the click before is at a place in its window from where this one cannot be passed.
            if (m_undo && m_hazard <= m_undo->hazard + kNear) {
                auto& undo = *m_undo;
                if (undo.stuckAt < 0) undo.stuckAt = m_hazard;
                while (undo.tried < std::size(kOthers)) {
                    auto move = undo.found.move;
                    int const middle = move.by;
                    move.by = undo.found.low + static_cast<int>((undo.found.high - undo.found.low) * kOthers[undo.tried++]);
                    if (m_whole) move.by = static_cast<int>(std::lround(move.by / static_cast<double>(kFitFrame))) * kFitFrame;
                    if (move.by == middle || move.by < undo.found.low || move.by > undo.found.high) continue;
                    m_events = undo.events;
                    m_moves.back() = move.by;
                    this->take(move);
                    return true;
                }
                m_events = undo.events;
                m_moves.back() = undo.found.move.by;
                m_hazard = undo.stuckAt;
                this->take(undo.found.move);
            }
        }
        if (auto const before = std::exchange(m_before, std::nullopt)) {
            m_events = before->events;
            m_hazard = before->hazard;
            m_moves.resize(before->moves);
        }
        m_undo.reset();
        m_rounds = 0;
        return false;
    }

    int hazard() const { return m_hazard; }
    std::vector<Event> const& events() const { return m_events; }
    size_t places() const { return m_moves.size(); }
    // The longest move, in frames.
    double longest() const {
        int most = 0;
        for (int by : m_moves) most = std::max(most, std::abs(by));
        return most / static_cast<double>(kFitFrame);
    }
    // Up to this raw tick the run is the recorded one.
    int changedFrom() const { return m_changedFrom; }
};

} // namespace tc
