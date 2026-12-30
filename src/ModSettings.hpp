#pragma once
// Typed access to the mod settings and the unit conversions that depend on them.

#include <Geode/Geode.hpp>

#include "WindowMath.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace tc::cfg {

// GD 2.2081 m_tickIndex advances two raw units per 240 Hz physics frame.
inline constexpr int kRawTicksPerPhysicsFrame = 2;

inline int integer(char const* key) {
    return static_cast<int>(geode::Mod::get()->getSettingValue<int64_t>(key));
}

inline float real(char const* key) {
    return static_cast<float>(geode::Mod::get()->getSettingValue<double>(key));
}

inline bool flag(char const* key) {
    return geode::Mod::get()->getSettingValue<bool>(key);
}

inline std::string text(char const* key) {
    return geode::Mod::get()->getSettingValue<std::string>(key);
}

inline int tps() { return integer("physics-tps"); }
inline int windowFps() { return integer("window-fps"); }
inline int rawTps() { return tps() * kRawTicksPerPhysicsFrame; }

inline int framesToTicks(int frames) { return tc::framesToTicks(frames, rawTps(), windowFps()); }
inline int ticksToFrames(int ticks) { return tc::ticksToFramesCeil(ticks, rawTps(), windowFps()); }

// Each side of a window is checked up to the display width, so the two sides together always cover it.
inline int maxWindowTicks();
inline int maxShiftTicks() { return maxWindowTicks(); }
inline int lookaheadTicks() { return framesToTicks(integer("lookahead-frames")); }
inline int checkpointTicks() { return framesToTicks(integer("checkpoint-interval")); }
inline int leadTicks() { return framesToTicks(integer("lead-frames")); }

// Digits after the point of the next count: 0 whole frames, 3 thousandths of a frame. The recording does not matter.
inline int countDecimals() { return std::clamp(integer("count-decimals"), 0, 3); }

// Measurement units per raw tick, and the smallest shift the count makes in them.
inline int countUnits() {
    static constexpr int kUnits[] = {1, 5, 50, 500};
    return kUnits[countDecimals()];
}
inline int countStep() { return countDecimals() == 0 ? kRawTicksPerPhysicsFrame : 1; }

inline bool isPrecise(int stepUnits, int unitsPerTick = 1) {
    return tc::isPrecise(stepUnits, rawTps() * std::max(1, unitsPerTick), windowFps());
}
inline bool isPrecise(tc::WindowResult const& result) { return isPrecise(result.stepTicks, result.unitsPerTick); }

// Digits after the point a window was measured with.
inline int digits(int stepUnits, int unitsPerTick) {
    return tc::stepDigits(tc::windowFrames(stepUnits, rawTps() * std::max(1, unitsPerTick), windowFps()));
}
inline int digits(tc::WindowResult const& result) { return digits(result.stepTicks, result.unitsPerTick); }

// Width of a measured window in display frames (whole frames unless precise).
inline double frames(tc::WindowResult const& result) {
    int const units = std::max(1, result.unitsPerTick);
    return tc::shownFrames(tc::windowFrames(result.widthTicks(), rawTps() * units, windowFps()), isPrecise(result));
}

// A live verdict waits for the lookahead after the click plus the largest late shift.
inline int liveVerdictDelayTicks() { return lookaheadTicks() + maxShiftTicks(); }

inline int maxDisplayFrames() { return integer("max-display-window"); }

// A window in frames, a free one (wider than the display limit) as the limit.
inline double framesOrLimit(tc::WindowResult const& result) {
    return result.exceeded ? static_cast<double>(maxDisplayFrames()) : frames(result);
}

// The window as the player sees it, measured with `digits` digits.
inline std::string windowLabel(double frames, int digits, bool capped) {
    if (digits == 0) return tc::frameLabel(frames, 0, capped);
    int const shown = tc::windowDecimals(frames, digits, static_cast<double>(real("three-digits-below")),
        static_cast<double>(real("two-digits-below")), static_cast<double>(real("one-digit-below")));
    return tc::frameLabelDecimals(frames, shown, capped);
}
std::string windowLabel(double, bool, bool) = delete;

// The counter list on the right side of the screen (and the notes on the left).
inline bool hudRight() { return text("hud-side") == "Right"; }

// The edges between the rows of the counter, as the player set them (saved values, edited in the TC menu).
inline char const* rowEdgesKey(bool precise) { return precise ? "counter-rows-precise" : "counter-rows-frames"; }

inline int& rowEdgesVersion() {
    static int version = 0;
    return version;
}

inline std::vector<double> rowEdges(bool precise) {
    return geode::Mod::get()->getSavedValue<std::vector<double>>(rowEdgesKey(precise), tc::defaultRowEdges(precise));
}

inline void setRowEdges(bool precise, std::vector<double> const& edges) {
    geode::Mod::get()->setSavedValue(rowEdgesKey(precise), edges);
    ++rowEdgesVersion();
}

// The rows of the counter for precise or whole-frame windows, read again only after a change.
inline tc::CounterRows const& counterRows(bool precise) {
    struct Cache {
        int version = -1;
        int limit = 0;
        tc::CounterRows rows;
    };
    static Cache caches[2];
    auto& cache = caches[precise ? 1 : 0];
    int const limit = maxDisplayFrames();
    if (cache.version != rowEdgesVersion() || cache.limit != limit)
        cache = {rowEdgesVersion(), limit, tc::makeCounterRows(rowEdges(precise), precise, limit)};
    return cache.rows;
}
inline int maxWindowTicks() { return tc::maxTicksForFrames(maxDisplayFrames(), rawTps(), windowFps()); }

} // namespace tc::cfg
