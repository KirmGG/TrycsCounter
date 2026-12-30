#pragma once
// Pure math helpers for frame windows.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace tc {

struct WindowResult {
    int earlyTicks = 0;
    int lateTicks = 0;
    // Smallest shift the measurement could make, in raw ticks: 2 = one physics frame, 1 = half a frame.
    int stepTicks = 2;
    // Measurement units per raw tick: 1 normally, finer for Click Between Frames.
    int unitsPerTick = 1;
    bool earlyCapped = false;
    bool lateCapped = false;
    bool valid = false;
    // The window is wider than the display limit.
    bool exceeded = false;
    // The run ended soon after the click: shifts were checked only up to its end, so the window may be wider than it is.
    bool shortCheck = false;
    // A second window of the click beyond a gap.
    int earlyIslandFrom = 0;
    int earlyIslandTo = 0;
    int lateIslandFrom = 0;
    int lateIslandTo = 0;

    // Width of the whole window in raw ticks: every tested position covers one step.
    int widthTicks() const {
        return earlyTicks + lateTicks + stepTicks;
    }

    bool capped() const {
        return earlyCapped || lateCapped;
    }

    bool operator==(WindowResult const&) const = default;
};

inline int framesToTicks(int frames, int tps, int fps) {
    if (frames <= 0 || tps <= 0 || fps <= 0) return 0;
    return std::max(1, static_cast<int>(std::ceil(
        static_cast<double>(frames) * static_cast<double>(tps) / static_cast<double>(fps)
    )));
}

inline int ticksToFramesCeil(int ticks, int tps, int fps) {
    if (ticks <= 0 || tps <= 0 || fps <= 0) return 0;
    return std::max(1, static_cast<int>(std::ceil(
        static_cast<double>(ticks) * static_cast<double>(fps) / static_cast<double>(tps) - 1e-9
    )));
}

// Largest tick count that still maps to at most `frames` display frames.
inline int maxTicksForFrames(int frames, int tps, int fps) {
    if (frames <= 0 || tps <= 0 || fps <= 0) return 0;
    return static_cast<int>(std::floor(
        static_cast<double>(frames) * static_cast<double>(tps) / static_cast<double>(fps) + 1e-9
    ));
}

// Window width in display frames. Exact for any step size.
inline double windowFrames(int widthTicks, int tps, int fps) {
    if (widthTicks <= 0 || tps <= 0 || fps <= 0) return 0.0;
    return static_cast<double>(widthTicks) * static_cast<double>(fps) / static_cast<double>(tps);
}

// Windows are measured in fractions of a frame when the step is finer than one display frame.
inline bool isPrecise(int stepTicks, int tps, int fps) {
    return windowFrames(stepTicks, tps, fps) < 1.0 - 1e-9;
}

// Digits after the point a step of this many frames needs: 0 for whole frames, at most 3.
inline int stepDigits(double stepFrames) {
    if (stepFrames >= 1.0 - 1e-9) return 0;
    double scaled = stepFrames;
    for (int digits = 1; digits < 3; ++digits) {
        scaled *= 10.0;
        if (std::abs(scaled - std::round(scaled)) < 1e-6) return digits;
    }
    return 3;
}

// Frames as shown to the player: whole frames, or exact fractions in precise mode.
inline double shownFrames(double frames, bool precise) {
    if (precise) return std::round(frames * 1000.0) / 1000.0;
    return std::max(1.0, std::ceil(frames - 1e-9));
}

// The rows of the counter, NaN GD style (it lists them from the widest to the hardest). The player can change
// the edges between them.
inline constexpr size_t kBucketCount = 16;   // the most rows the counter can have

// Default edges: precise rows 0-1 ... 5-6, 6-8, <10, <=limit; whole-frame rows 1, 2, 3, 4, 5-6, 7-8, <=limit.
inline std::vector<double> defaultRowEdges(bool precise) {
    if (precise) return {1, 2, 3, 4, 5, 6, 8, 10};
    return {1, 2, 3, 4, 6, 8};
}

// A number without the zeros at its end: "2.2", not "2.20", and "7", not "7.00".
inline std::string shortNumber(double value, int digits) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", digits, value);
    std::string text = buffer;
    if (text.find('.') == std::string::npos) return text;
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return text;
}

// "0.5", "2", "10", "0.004".
inline std::string rowNumber(double value) { return shortNumber(value, 3); }

// A precise window below edge i is in row i; a whole-frame one up to edge i. The last row goes up to the limit.
struct CounterRows {
    std::vector<double> edges;
    bool precise = false;
    int limit = 12;

    size_t count() const { return edges.size() + 1; }

    size_t indexOf(double frames) const {
        if (precise) {
            for (size_t i = 0; i < edges.size(); ++i) {
                if (frames < edges[i] - 1e-9) return i;
            }
            return edges.size();
        }
        double const whole = static_cast<double>(std::max(1L, std::lround(frames)));
        for (size_t i = 0; i < edges.size(); ++i) {
            if (whole <= edges[i] + 1e-9) return i;
        }
        return edges.size();
    }

    // Smallest and largest window (frames) of a row.
    std::pair<double, double> bounds(size_t index) const {
        index = std::min(index, edges.size());
        double const top = index == edges.size() ? static_cast<double>(limit) : edges[index];
        if (precise) return {index == 0 ? 0.0 : edges[index - 1], top};
        return {index == 0 ? 1.0 : edges[index - 1] + 1.0, top};
    }

    // "<=" at the start is drawn as the single sign "≤" by the HUD.
    std::string label(size_t index) const {
        if (index >= edges.size()) return "<=" + std::to_string(limit);
        auto const [lo, hi] = bounds(index);
        if (precise && lo < 10.0 && hi >= 10.0) return "<" + rowNumber(hi);
        if (lo == hi) return rowNumber(lo);
        // Whole frames: "5+" for 5 to 6, the row above starts where it ends.
        if (!precise) return rowNumber(lo) + "+";
        return rowNumber(lo) + "-" + rowNumber(hi);
    }
};

// Sorted, each edge inside the limit, whole frames for whole-frame rows, at most kBucketCount rows.
inline CounterRows makeCounterRows(std::vector<double> edges, bool precise, int limit) {
    CounterRows rows;
    rows.precise = precise;
    rows.limit = limit;
    for (double& e : edges) e = precise ? std::round(e * 100.0) / 100.0 : std::round(e);
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    for (double e : edges) {
        if (e > (precise ? 0.0 : 0.5) && e < limit - 1e-9 && rows.edges.size() + 1 < kBucketCount) rows.edges.push_back(e);
    }
    return rows;
}

// "5" without digits, "2.5" / "1.48" with two, with "+" when a side hit a limit.
inline std::string frameLabel(double frames, int digits, bool capped) {
    std::string const text = digits > 0 ? shortNumber(frames, digits) : std::to_string(static_cast<int>(std::lround(frames)));
    return text + (capped ? "+" : "");
}

// A precise window rounded to at most `decimals` digits. The hair more is for halves: 4.565 is stored a little below that.
inline std::string frameLabelDecimals(double frames, int decimals, bool capped) {
    decimals = std::clamp(decimals, 0, 3);
    double const scale = std::pow(10.0, decimals);
    double const rounded = std::floor(frames * scale + 0.5 + 1e-6) / scale;
    return shortNumber(rounded, decimals) + (capped ? "+" : "");
}

// Digits shown of a window measured with `digits`: three only below `threeBelow` frames, two only below `twoBelow`,
// one only below `oneBelow`. 0 is no limit.
inline int windowDecimals(double frames, int digits, double threeBelow, double twoBelow, double oneBelow) {
    double const below[] = {oneBelow, twoBelow, threeBelow};
    while (digits > 0 && below[digits - 1] > 0.0 && frames >= below[digits - 1] - 1e-9) --digits;
    return digits;
}

// How likely a player hits `shift` inside a window [-early, late].
inline double timingWeight(double shift, double early, double late) {
    double const half = (early + late) / 2.0;
    if (half <= 0.0) return 1.0;
    double const off = (shift - (late - early) / 2.0) / half;
    return std::exp(-2.0 * off * off);
}

// One window of a click, measured with another input `shift` away from where it was recorded.
struct TimedSample {
    double shift = 0.0;
    double frames = 0.0;
    double weight = 1.0;
};

// The part of a window [-early, late] that players use, around its middle: the same place wherever the recorded input was.
struct InnerTimings {
    double from = 0.0;
    double to = 0.0;
};
inline InnerTimings innerTimings(int early, int late, double part) {
    double const middle = (late - early) / 2.0;
    double const half = (late + early) / 2.0 * part;
    return {middle - half, middle + half};
}

// `count` timings spread evenly over that part, without the recorded one.
inline std::vector<int> spreadTimings(int early, int late, double part, int count, int step) {
    auto const inner = innerTimings(early, late, part);
    std::vector<int> shifts;
    for (int i = 0; i < count; ++i) {
        double const at = count > 1 ? inner.from + (inner.to - inner.from) * i / (count - 1) : inner.from;
        int const shift = static_cast<int>(std::lround(at / step)) * step;
        if (shift == 0 || shift < -early || shift > late) continue;
        if (std::find(shifts.begin(), shifts.end(), shift) == shifts.end()) shifts.push_back(shift);
    }
    return shifts;
}

// The average window over the timings of one other input; between two of them it changes evenly.
inline double averageWindow(std::vector<TimedSample> samples) {
    if (samples.empty()) return 0.0;
    std::sort(samples.begin(), samples.end(), [](TimedSample const& a, TimedSample const& b) { return a.shift < b.shift; });
    double sum = 0.0;
    double total = 0.0;
    for (size_t i = 0; i + 1 < samples.size(); ++i) {
        auto const& a = samples[i];
        auto const& b = samples[i + 1];
        double const width = b.shift - a.shift;
        sum += width * (a.weight * a.frames + b.weight * b.frames) / 2.0;
        total += width * (a.weight + b.weight) / 2.0;
    }
    return total > 0.0 ? sum / total : samples.front().frames;
}

// The window of a click whatever the timings of the inputs around it were: the measured one plus what each of them
// changes on average. Two recordings of the same click get the same number this way.
inline double expectedWindow(double base, std::vector<std::vector<TimedSample>> const& inputs) {
    double result = base;
    double lo = base;
    double hi = base;
    for (auto const& samples : inputs) {
        if (samples.empty()) continue;
        result += averageWindow(samples) - base;
        for (auto const& sample : samples) {
            lo = std::min(lo, sample.frames);
            hi = std::max(hi, sample.frames);
        }
    }
    return std::clamp(result, lo, hi);
}

// One connected piece of a window on the shift axis, in frames.
struct WindowSpan {
    double from = 0.0;
    double to = 0.0;
    double width(double step) const { return to - from + step; }
    bool operator==(WindowSpan const&) const = default;
};

// The pieces of a window, earliest first.
inline std::vector<WindowSpan> windowSpans(WindowResult const& r, double framesPerUnit) {
    std::vector<WindowSpan> spans;
    double const f = framesPerUnit;
    if (r.earlyIslandFrom > 0) spans.push_back({-r.earlyIslandTo * f, -r.earlyIslandFrom * f});
    spans.push_back({-r.earlyTicks * f, r.lateTicks * f});
    if (r.lateIslandFrom > 0) spans.push_back({r.lateIslandFrom * f, r.lateIslandTo * f});
    return spans;
}

// " U w/ 0.01": the pieces from the earliest passing test, like NaN GD's notes.
inline std::string spansLabel(std::vector<WindowSpan> const& spans, double step, int digits) {
    if (spans.empty()) return {};
    double const origin = spans.front().from;
    std::string text;
    for (auto const& span : spans) {
        if (!text.empty()) text += " U ";
        text += "(" + frameLabel(span.from - origin + step, digits, false) + ", " +
            frameLabel(span.to - origin + step, digits, false) + ")";
    }
    if (digits > 0) text += " w/ " + frameLabel(step, digits, false);
    return text;
}

// Marks written after the window of a click.
inline std::string clickMarks(bool dependent, int swiftLevel, bool uncertain = false, bool disconnected = false,
    bool easier = false, bool antiCbf = false) {
    std::string text;
    if (dependent) text += "~";
    if (disconnected) text += "-";
    if (easier) text += "^";
    if (swiftLevel > 0) text.append(static_cast<size_t>(std::min(swiftLevel, 3)), '!');
    if (antiCbf) text += "*";
    if (uncertain) text += "?";
    return text;
}

// Anti-CBF check: the shifts to try, in units of `frame` per frame. A click that also works on the frame before or after it
// is tried between the two; one that works on a single frame right next to it.
inline std::vector<int> antiCbfShifts(WindowResult const& w, int frame) {
    int const ownFrame = 2 * std::max(1, w.unitsPerTick);
    int side = 0;
    if (w.lateTicks >= ownFrame) side = 1;
    else if (w.earlyTicks >= ownFrame) side = -1;
    if (side != 0) return {side * frame / 2, side * frame / 4};
    int const tiny = std::max(1, frame / 50);
    return {tiny, -tiny};
}

// The window of a click that works only exactly on a frame, in whole frames.
inline WindowResult wholeFrames(WindowResult w) {
    int const frame = 2 * std::max(1, w.unitsPerTick);
    w.earlyTicks = w.earlyTicks / frame * frame;
    w.lateTicks = w.lateTicks / frame * frame;
    w.stepTicks = frame;
    return w;
}

// One input as the swift detection sees it: position on the measurement axis.
struct SwiftInput {
    int pos = 0;
    bool down = false;
    int key = 0;      // button and player together
};

// Swift level of every input.
inline std::vector<int> swiftLevels(std::vector<SwiftInput> const& inputs, int maxGap) {
    std::vector<int> levels(inputs.size(), 0);
    if (maxGap <= 0) return levels;
    std::vector<std::pair<int, size_t>> lastPress;   // key -> index of its last press
    for (size_t i = 0; i < inputs.size(); ++i) {
        auto const& input = inputs[i];
        if (!input.down) continue;
        auto it = std::find_if(lastPress.begin(), lastPress.end(), [&](auto const& e) { return e.first == input.key; });
        if (it != lastPress.end()) {
            if (input.pos - inputs[it->second].pos <= maxGap) levels[i] = levels[it->second] + 1;
            it->second = i;
        } else {
            lastPress.push_back({input.key, i});
        }
    }
    return levels;
}

// Time available for the click, in milliseconds.
inline double windowMs(double frames, int fps) {
    if (frames <= 0.0 || fps <= 0) return 0.0;
    return frames * 1000.0 / static_cast<double>(fps);
}

inline std::string formatMs(double ms, bool capped) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.1fms%s", ms, capped ? "+" : "");
    return buffer;
}

// HUD lines of a window: "6.17MS" and "162Hz".
inline std::string hudMs(double ms) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2fMS", ms);
    return buffer;
}

inline std::string hudHz(double ms) {
    if (ms <= 0.0) return "-";
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.0fHz", 1000.0 / ms);
    return buffer;
}

// Playback-speed factor for the ding. Below one frame it falls three times as fast.
inline double dingPitch(double frames, double semitonesPerFrame, double baseFrames = 8.0) {
    double const below = std::max(1.0 - std::max(frames, 0.0), 0.0);
    double const steps = std::max(frames, 1.0) - baseFrames - 3.0 * below;
    double const factor = std::exp2(steps * semitonesPerFrame / 12.0);
    return std::clamp(factor, 0.1, 4.0);
}

// The tick closest to `tick` where a dash of a recorded run was just over, -1 if there is none. `dashing(t)`: 1 or 0,
// -1 where nothing was recorded. Only every other tick is, and none at a practice respawn.
template <class Dashing>
int closestDashEnd(int tick, int size, Dashing dashing) {
    auto const over = [&](int t) {
        if (t < 1 || t >= size || dashing(t) != 0) return false;
        for (int before = t - 1; before >= std::max(0, t - 4); --before) {
            if (int const state = dashing(before); state >= 0) return state == 1;
        }
        return false;
    };
    for (int by = 0; by < std::max(size, tick + 1); ++by) {
        if (over(tick - by)) return tick - by;
        if (over(tick + by)) return tick + by;
    }
    return -1;
}

} // namespace tc
