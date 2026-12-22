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

// Frames as shown to the player: whole frames, or exact fractions in precise mode.
inline double shownFrames(double frames, bool precise) {
    if (precise) return std::round(frames * 100.0) / 100.0;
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

// "0.5", "2", "10".
inline std::string rowNumber(double value) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    std::string text = buffer;
    while (text.back() == '0') text.pop_back();
    if (text.back() == '.') text.pop_back();
    return text;
}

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

// "5" for a whole-frame window, "2.50" / "1.48" for a precise one, with "+" when a side hit a limit.
inline std::string frameLabel(double frames, bool precise, bool capped) {
    std::string text;
    if (precise) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.2f", frames);
        text = buffer;
    } else {
        text = std::to_string(static_cast<int>(std::lround(frames)));
    }
    return text + (capped ? "+" : "");
}

// A precise window with `decimals` digits.
inline std::string frameLabelDecimals(double frames, int decimals, bool capped) {
    decimals = std::clamp(decimals, 0, 2);
    double const scale = decimals == 0 ? 1.0 : decimals == 1 ? 10.0 : 100.0;
    double const cut = std::floor(frames * scale + 1e-6) / scale;
    // A whole number is written without its zeros: "7", not "7.0" or "7.00".
    if (std::abs(cut - std::round(cut)) < 1e-9) decimals = 0;
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, cut);
    return std::string(buffer) + (capped ? "+" : "");
}

// Digits of a precise window: two below `twoBelow` frames, one below `oneBelow`, none above.
inline int windowDecimals(double frames, double twoBelow, double oneBelow) {
    if (frames < twoBelow - 1e-9) return 2;
    return frames < oneBelow - 1e-9 ? 1 : 0;
}

// One window of a click measured with the previous click at some timing.
struct WeightedWindow {
    double frames = 0.0;
    double weight = 1.0;
};

// How likely a player hits `shift` inside a window [-early, late].
inline double timingWeight(double shift, double early, double late) {
    double const half = (early + late) / 2.0;
    if (half <= 0.0) return 1.0;
    double const off = (shift - (late - early) / 2.0) / half;
    return std::exp(-2.0 * off * off);
}

// The window the click usually has.
inline double typicalWindow(std::vector<WeightedWindow> const& samples, double tolerance, double prefer) {
    if (samples.empty()) return prefer;
    double bestScore = -1.0;
    double best = prefer;
    for (auto const& a : samples) {
        double score = 0.0;
        for (auto const& b : samples) {
            if (std::abs(a.frames - b.frames) <= tolerance + 1e-9) score += b.weight;
        }
        bool const better = score > bestScore + 1e-9 ||
            (std::abs(score - bestScore) <= 1e-9 && std::abs(a.frames - prefer) < std::abs(best - prefer));
        if (better) {
            bestScore = score;
            best = a.frames;
        }
    }
    double sum = 0.0;
    double weight = 0.0;
    for (auto const& b : samples) {
        if (std::abs(b.frames - best) > tolerance + 1e-9) continue;
        sum += b.frames * b.weight;
        weight += b.weight;
    }
    return weight > 0.0 ? sum / weight : best;
}

// One connected piece of a window on the shift axis, in frames.
struct WindowSpan {
    double from = 0.0;
    double to = 0.0;
    double width(double step) const { return to - from + step; }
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
inline std::string spansLabel(std::vector<WindowSpan> const& spans, double step, bool precise) {
    if (spans.empty()) return {};
    double const origin = spans.front().from;
    std::string text;
    for (auto const& span : spans) {
        if (!text.empty()) text += " U ";
        text += "(" + frameLabel(span.from - origin + step, precise, false) + ", " +
            frameLabel(span.to - origin + step, precise, false) + ")";
    }
    if (precise) text += " w/ " + frameLabel(step, true, false);
    return text;
}

// Marks written after the window of a click.
inline std::string clickMarks(bool dependent, int swiftLevel, bool uncertain = false, bool disconnected = false,
    bool easier = false) {
    std::string text;
    if (dependent) text += "~";
    if (disconnected) text += "-";
    if (easier) text += "^";
    if (swiftLevel > 0) text.append(static_cast<size_t>(std::min(swiftLevel, 3)), '!');
    if (uncertain) text += "?";
    return text;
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

// Playback-speed factor for the ding.
inline double dingPitch(double frames, double semitonesPerFrame, double baseFrames = 8.0) {
    double const steps = std::max(frames, 1.0) - baseFrames;
    double const factor = std::exp2(steps * semitonesPerFrame / 12.0);
    return std::clamp(factor, 0.25, 4.0);
}

} // namespace tc
