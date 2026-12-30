#pragma once
// The run editor's logic, without the game: moving, adding and removing clicks, and windows typed by hand.
// An item is anything with an input `e` (tick, cbf, frac, betweenSteps, down, button, player1).

#include "WindowMath.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tc::runedit {

inline constexpr size_t kNone = std::string::npos;

// Raw ticks of one step.
inline constexpr int kStepTicks = 2;

// Time of an input in steps, with the part of the step it was made at.
template <class Event>
double stepOf(Event const& e) {
    return e.tick / static_cast<double>(kStepTicks) + (e.cbf ? e.frac : 0.0);
}

// To a thousandth of a step.
template <class Event>
void setStep(Event& e, double step) {
    long long const thousandths = std::llround(std::max(0.0, step) * 1000.0);
    e.tick = static_cast<int>(thousandths / 1000) * kStepTicks;
    e.frac = static_cast<double>(thousandths % 1000) / 1000.0;
    e.cbf = thousandths % 1000 != 0;
    e.betweenSteps = false;
}

template <class Event>
bool sameButton(Event const& a, Event const& b) {
    return a.button == b.button && a.player1 == b.player1;
}

template <class Items>
size_t previousSame(Items const& items, size_t i) {
    for (size_t k = i; k-- > 0;) {
        if (sameButton(items[k].e, items[i].e)) return k;
    }
    return kNone;
}

template <class Items>
size_t nextSame(Items const& items, size_t i) {
    for (size_t k = i + 1; k < items.size(); ++k) {
        if (sameButton(items[k].e, items[i].e)) return k;
    }
    return kNone;
}

// The release of a press, the press of a release.
template <class Items>
size_t partnerOf(Items const& items, size_t i) {
    if (i >= items.size()) return kNone;
    size_t const other = items[i].e.down ? nextSame(items, i) : previousSame(items, i);
    return other != kNone && items[other].e.down != items[i].e.down ? other : kNone;
}

template <class Items>
void sortByTime(Items& items) {
    std::stable_sort(items.begin(), items.end(), [](auto const& a, auto const& b) { return stepOf(a.e) < stepOf(b.e); });
}

// Presses while the button is held and releases while it is not. Recorded runs can have some.
template <class Items>
int orderFaults(Items const& items) {
    std::map<std::pair<int, bool>, bool> held;
    int faults = 0;
    for (auto const& item : items) {
        auto& down = held[{item.e.button, item.e.player1}];
        if (down == item.e.down) ++faults;
        down = item.e.down;
    }
    return faults;
}

// Moves an input to `step`, no further than its neighbours on the same button and the end of the run. `withRelease`: the
// release of a press keeps its distance. True when something moved.
template <class Items>
bool moveTo(Items& items, size_t i, double step, double end, bool withRelease) {
    if (i >= items.size()) return false;
    size_t const release = withRelease && items[i].e.down ? partnerOf(items, i) : kNone;
    size_t const last = release != kNone ? release : i;
    size_t const before = previousSame(items, i);
    size_t const after = nextSame(items, last);
    double const from = stepOf(items[i].e);
    double const hold = stepOf(items[last].e) - from;
    double const low = before == kNone ? 0.0 : stepOf(items[before].e);
    double const high = (after == kNone ? std::max(end, from + hold) : stepOf(items[after].e)) - hold;
    double const to = std::clamp(step, low, std::max(low, high));
    if (std::abs(to - from) < 5e-4) return false;
    setStep(items[i].e, to);
    if (release != kNone) setStep(items[release].e, to + hold);
    sortByTime(items);
    return true;
}

// Raw tick of the first difference between two runs, nullopt when they have the same inputs.
template <class Items>
std::optional<int> firstChange(Items const& a, Items const& b) {
    size_t const both = std::min(a.size(), b.size());
    for (size_t i = 0; i < both; ++i) {
        auto const& x = a[i].e;
        auto const& y = b[i].e;
        if (x.down == y.down && sameButton(x, y) && x.tick == y.tick && x.cbf == y.cbf && (!x.cbf || x.frac == y.frac)) continue;
        return std::min(x.tick, y.tick);
    }
    if (a.size() == b.size()) return std::nullopt;
    return (a.size() > both ? a : b)[both].e.tick;
}

// A window of `frames`, kept with as few digits as it needs (at most 3). `ticksPerFrame`: raw ticks of a frame.
inline WindowResult windowOf(double frames, double ticksPerFrame) {
    constexpr std::pair<int, int> kUnits[] = {{1, 2}, {5, 1}, {50, 1}, {500, 1}};   // units per raw tick, step
    frames = std::clamp(frames, 0.001, 9999.0);
    WindowResult w;
    double scale = 1.0;
    for (auto const& [units, step] : kUnits) {
        w.unitsPerTick = units;
        w.stepTicks = step;
        if (std::abs(frames * scale - std::round(frames * scale)) < 1e-6 && frames * scale > 0.5) break;
        scale *= 10.0;
    }
    int const total = std::max(w.stepTicks,
        static_cast<int>(std::lround(frames * ticksPerFrame * w.unitsPerTick / w.stepTicks)) * w.stepTicks);
    w.earlyTicks = (total - w.stepTicks) / w.stepTicks / 2 * w.stepTicks;
    w.lateTicks = total - w.stepTicks - w.earlyTicks;
    w.valid = true;
    return w;
}

} // namespace tc::runedit
