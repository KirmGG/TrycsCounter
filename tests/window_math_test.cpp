#include "../src/WindowMath.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

int main() {
    using namespace tc;

    // GD 2.2081 m_tickIndex uses two raw units per 240 Hz physics frame.
    assert(framesToTicks(1, 480, 240) == 2);
    assert(framesToTicks(1, 480, 60) == 8);
    assert(ticksToFramesCeil(8, 480, 60) == 1);
    assert(ticksToFramesCeil(9, 480, 60) == 2);

    // 16 displayed frames = 32 raw ticks of window width.
    assert(maxTicksForFrames(16, 480, 240) == 32);

    // Window widths: a step is one frame (2 raw) normally, half a frame (1 raw) with CBS.
    WindowResult whole;
    whole.earlyTicks = 4; whole.lateTicks = 2; whole.valid = true;  // step 2
    assert(whole.widthTicks() == 8);
    assert(std::abs(windowFrames(whole.widthTicks(), 480, 240) - 4.0) < 1e-9);
    assert(!isPrecise(whole.stepTicks, 480, 240));

    WindowResult half;
    half.stepTicks = 1; half.earlyTicks = 1; half.lateTicks = 2; half.valid = true;
    assert(half.widthTicks() == 4);
    assert(std::abs(windowFrames(half.widthTicks(), 480, 240) - 2.0) < 1e-9);
    assert(isPrecise(half.stepTicks, 480, 240));

    WindowResult tiny;
    tiny.stepTicks = 1; tiny.valid = true;   // only the original half step
    assert(std::abs(windowFrames(tiny.widthTicks(), 480, 240) - 0.5) < 1e-9);

    // Whole-frame rows: 1, 2, 3, 4, 5-6, 7-8, <=max.
    auto const frames = makeCounterRows(defaultRowEdges(false), false, 12);
    assert(frames.count() == 7);
    assert(frames.indexOf(1.0) == 0);
    assert(frames.indexOf(2.0) == 1);
    assert(frames.indexOf(4.0) == 3);
    assert(frames.indexOf(5.0) == 4);
    assert(frames.indexOf(6.0) == 4);
    assert(frames.indexOf(8.0) == 5);
    assert(frames.indexOf(9.0) == 6);
    assert(frames.indexOf(12.0) == 6);
    assert(frames.label(4) == "5+");
    assert(frames.label(6) == "<=12");

    // Precise rows are ranges, NaN GD style: 0-1 ... 5-6, 6-8, <10, <=max.
    auto const precise = makeCounterRows(defaultRowEdges(true), true, 12);
    assert(precise.count() == 9);
    assert(precise.indexOf(0.5) == 0);
    assert(precise.indexOf(1.0) == 1);
    assert(precise.indexOf(1.48) == 1);
    assert(precise.indexOf(1.99) == 1);
    assert(precise.indexOf(2.5) == 2);
    assert(precise.indexOf(4.5) == 4);
    assert(precise.indexOf(5.0) == 5);
    assert(precise.indexOf(7.99) == 6);
    assert(precise.indexOf(9.0) == 7);
    assert(precise.indexOf(11.0) == 8);
    assert(precise.label(0) == "0-1");
    assert(precise.label(1) == "1-2");
    assert(precise.label(7) == "<10");
    assert(precise.label(8) == "<=12");

    // Own rows: 0-1 cut in half, more rows above 10, edges past the limit dropped, unsorted input sorted.
    auto const own = makeCounterRows({2, 0.5, 1, 10, 15, 20, 40}, true, 30);
    assert(own.count() == 7);
    assert(own.label(0) == "0-0.5");
    assert(own.label(1) == "0.5-1");
    assert(own.label(3) == "<10");
    assert(own.label(4) == "10-15");
    assert(own.label(6) == "<=30");
    assert(own.indexOf(0.3) == 0);
    assert(own.indexOf(25.0) == 6);
    // Whole-frame rows keep whole edges only.
    auto const wholeOwn = makeCounterRows({1.4, 3, 3, 0}, false, 12);
    assert(wholeOwn.edges.size() == 2 && wholeOwn.edges[0] == 1.0 && wholeOwn.edges[1] == 3.0);
    assert(wholeOwn.label(1) == "2+");

    // Labels: at most as many digits as asked, no zeros at the end.
    assert(frameLabel(6.0, 0, false) == "6");
    assert(frameLabel(6.0, 0, true) == "6+");
    assert(frameLabel(2.5, 2, false) == "2.5" && frameLabel(20.0, 2, false) == "20" && frameLabel(0.0, 2, false) == "0");
    assert(frameLabel(1.48, 2, false) == "1.48");
    assert(frameLabel(0.25, 2, true) == "0.25+");
    assert(frameLabel(0.004, 3, false) == "0.004");
    assert(rowNumber(0.004) == "0.004" && rowNumber(2.5) == "2.5" && rowNumber(10.0) == "10");

    // The digits of a measurement: whole, half, tenth, hundredth and thousandth steps.
    assert(stepDigits(1.0) == 0 && stepDigits(0.5) == 1 && stepDigits(0.1) == 1);
    assert(stepDigits(0.05) == 2 && stepDigits(0.01) == 2 && stepDigits(0.001) == 3);
    assert(clickMarks(false, 0).empty());
    assert(clickMarks(true, 0) == "~");
    assert(clickMarks(false, 1) == "!");
    assert(clickMarks(true, 2) == "~!!");
    assert(clickMarks(false, 7) == "!!!");
    assert(clickMarks(false, 1, true) == "!?");
    assert(clickMarks(false, 0, true, false, false, true) == "*?");
    {
        // Two frames wide, counted in thousandths: tried between the two frames, shown as 2 whole ones.
        WindowResult w;
        w.unitsPerTick = 500;
        w.stepTicks = 1;
        w.lateTicks = 1003;
        assert((antiCbfShifts(w, 100) == std::vector<int>{50, 25}));
        auto const whole = wholeFrames(w);
        assert(whole.earlyTicks == 0 && whole.lateTicks == 1000 && whole.widthTicks() == 2000);
        w.lateTicks = 40;
        assert((antiCbfShifts(w, 100) == std::vector<int>{2, -2}));
        w.earlyTicks = 1000;
        assert((antiCbfShifts(w, 100) == std::vector<int>{-50, -25}));
    }
    assert(hudMs(windowMs(1.48, 240)) == "6.17MS");
    assert(hudHz(windowMs(1.48, 240)) == "162Hz");

    // Swift chains: presses of one key closer than the gap.
    {
        std::vector<SwiftInput> in = {
            {0, true, 0}, {4, false, 0}, {10, true, 0}, {12, false, 0}, {18, true, 0},
            {100, true, 1}, {200, true, 0}, {205, true, 1}};
        auto const levels = swiftLevels(in, 10);
        assert(levels[0] == 0 && levels[1] == 0);
        assert(levels[2] == 1 && levels[3] == 0);
        assert(levels[4] == 2);
        assert(levels[5] == 0 && levels[6] == 0 && levels[7] == 0);
    }

    assert(shownFrames(2.0041, true) == 2.004);
    assert(shownFrames(2.2, false) == 3.0);

    assert(formatMs(windowMs(3.0, 240), false) == "12.5ms");
    assert(formatMs(windowMs(1.0, 240), true) == "4.2ms+");
    assert(windowMs(0.0, 240) == 0.0);

    // Pitch: 1 frame is the highest, each frame goes down one semitone.
    assert(std::abs(dingPitch(8.0, 1.0) - 1.0) < 1e-9);
    assert(std::abs(dingPitch(20.0, 1.0) - 2.0) < 1e-9);
    assert(dingPitch(1.0, 1.0) < dingPitch(2.0, 1.0));
    assert(dingPitch(16.0, 1.0) > dingPitch(15.0, 1.0));
    // Below one frame three times as fast: 0.5 is 1.5 semitones under 1.
    assert(std::abs(dingPitch(0.5, 1.0) / dingPitch(1.0, 1.0) - std::exp2(-1.5 / 12.0)) < 1e-9);
    assert(dingPitch(0.1, 1.3) < dingPitch(0.9, 1.3));
    assert(dingPitch(500.0, 1.0) <= 4.0);

    // Disconnected windows: NaN GD's "(0.01, 1.85) U (2.09, 2.44) w/ 0.01".
    {
        assert(tc::clickMarks(false, 0, false, true) == "-");
        assert(tc::clickMarks(true, 1, false, true) == "~-!");
        assert(tc::clickMarks(false, 0, true, false, true) == "^?");
        assert(tc::clickMarks(true, 2, false, true, true) == "~-^!!");
        tc::WindowResult r;
        r.earlyTicks = 100;   // units of 0.01 frame
        r.lateTicks = 84;
        r.stepTicks = 1;
        r.lateIslandFrom = 108;
        r.lateIslandTo = 143;
        auto const spans = tc::windowSpans(r, 0.01);
        assert(spans.size() == 2);
        assert(std::abs(spans[0].width(0.01) - 1.85) < 1e-9);
        assert(std::abs(spans[1].width(0.01) - 0.36) < 1e-9);
        assert(tc::spansLabel(spans, 0.01, 2) == "(0.01, 1.85) U (2.09, 2.44) w/ 0.01");
    }

    // ~ shows the average window over the timings of the other inputs.
    {
        // Previous window [-4, 4]: middle weighs most, edges least.
        assert(tc::timingWeight(0, 4, 4) > tc::timingWeight(2, 4, 4));
        assert(std::abs(tc::timingWeight(4, 4, 4) - tc::timingWeight(-4, 4, 4)) < 1e-12);
        // The timings tried lie at the same places wherever in its window the input was recorded.
        for (int recorded : {0, 30, 80, 100}) {
            auto const shifts = tc::spreadTimings(recorded, 100 - recorded, 0.75, 5, 1);
            assert(shifts.size() >= 4 && std::abs(shifts.front() + recorded - 13) <= 1 && std::abs(shifts.back() + recorded - 88) <= 1);
        }
        assert(tc::spreadTimings(1, 1, 0.75, 5, 2).empty());
        // One sample is its own average, none leaves the window as it is.
        assert(tc::averageWindow({{3.0, 5.0, 1.0}}) == 5.0);
        assert(tc::expectedWindow(4.0, {}) == 4.0 && tc::expectedWindow(4.0, {{}}) == 4.0);
        // The same wherever the average of a rising window is taken from: 2 to 4 around the middle is 3.
        assert(std::abs(tc::averageWindow({{4.0, 4.0, 0.3}, {-4.0, 2.0, 0.3}, {0.0, 3.0, 1.0}}) - 3.0) < 1e-9);
        // Never outside what was measured.
        assert(tc::expectedWindow(10.0, {{{0.0, 4.0, 1.0}, {1.0, 4.0, 1.0}}, {{0.0, 4.0, 1.0}, {1.0, 4.0, 1.0}}}) == 4.0);
    }

    // One click recorded with four different patterns. Its window depends on the previous press, how long that one was
    // held and the own hold; Deep Count has to show the same number every time.
    {
        auto const window = [](double previous, double held, double hold) {
            return 3.0 + 0.03 * previous + (held > 40.0 ? 1.5 : 0.0) + 0.01 * hold;
        };
        double lowest = 1e9;
        double highest = 0.0;
        for (auto const& recorded : std::vector<std::array<int, 3>>{{50, 50, 50}, {10, 20, 90}, {95, 80, 5}, {30, 60, 40}}) {
            double const base = window(recorded[0], recorded[1], recorded[2]);
            std::vector<std::vector<tc::TimedSample>> inputs;
            for (size_t input = 0; input < 3; ++input) {
                int const early = recorded[input];
                int const late = 100 - early;
                std::vector<tc::TimedSample> samples;
                for (int shift : tc::spreadTimings(early, late, 0.75, 5, 1)) {
                    auto at = recorded;
                    at[input] += shift;
                    samples.push_back({double(shift), window(at[0], at[1], at[2]), tc::timingWeight(shift, early, late)});
                }
                auto const inner = tc::innerTimings(early, late, 0.75);
                if (inner.from <= 0.0 && inner.to >= 0.0) samples.push_back({0.0, base, tc::timingWeight(0, early, late)});
                inputs.push_back(samples);
            }
            double const shown = tc::expectedWindow(base, inputs);
            lowest = std::min(lowest, shown);
            highest = std::max(highest, shown);
        }
        // The recorded windows are 4.2 to 7.4 frames wide.
        assert(highest - lowest < 0.25);
    }

    // Display digits: never more than measured, fewer from the limits on, rounded.
    {
        assert(tc::windowDecimals(3.999, 3, 4.0, 0.0, 0.0) == 3 && tc::windowDecimals(4.0, 3, 4.0, 0.0, 0.0) == 2);
        assert(tc::windowDecimals(11.0, 3, 4.0, 0.0, 0.0) == 2 && tc::windowDecimals(11.0, 3, 0.0, 0.0, 0.0) == 3);
        assert(tc::windowDecimals(7.0, 3, 4.0, 6.0, 10.0) == 1 && tc::windowDecimals(10.0, 3, 4.0, 6.0, 10.0) == 0);
        assert(tc::windowDecimals(1.0, 2, 4.0, 0.0, 0.0) == 2 && tc::windowDecimals(1.0, 1, 4.0, 0.0, 0.0) == 1);
        assert(tc::windowDecimals(5.0, 2, 4.0, 0.0, 3.0) == 2 && tc::windowDecimals(5.0, 0, 4.0, 0.0, 0.0) == 0);
        assert(tc::frameLabelDecimals(2.345, 3, false) == "2.345" && tc::frameLabelDecimals(4.567, 2, false) == "4.57");
        assert(tc::frameLabelDecimals(1.917, 2, false) == "1.92" && tc::frameLabelDecimals(1.914, 2, false) == "1.91");
        assert(tc::frameLabelDecimals(4.565, 2, false) == "4.57" && tc::frameLabelDecimals(12.6, 0, false) == "13");
        assert(tc::frameLabelDecimals(6.47, 2, false) == "6.47");
        assert(tc::frameLabelDecimals(8.36, 1, false) == "8.4");
        assert(tc::frameLabelDecimals(7.96, 1, true) == "8+");
        assert(tc::frameLabelDecimals(12.0, 1, false) == "12");
        assert(tc::frameLabelDecimals(2.004, 2, false) == "2");
        assert(tc::frameLabelDecimals(8.04, 1, true) == "8+");
        assert(tc::frameLabelDecimals(2.30, 2, false) == "2.3" && tc::frameLabelDecimals(2.30, 3, true) == "2.3+");
        assert(tc::frameLabelDecimals(3.10, 2, false) == "3.1" && tc::frameLabelDecimals(3.12, 3, false) == "3.12");
        assert(tc::frameLabelDecimals(3.05, 2, false) == "3.05" && tc::frameLabelDecimals(10.0, 3, false) == "10" &&
            tc::frameLabelDecimals(100.0, 0, false) == "100");
    }

    // Every other tick is recorded. Dashes from 10 to 18 and from 30 to 34, a respawn at 36.
    {
        auto const dashing = [](int t) { return t % 2 != 0 || t == 36 ? -1 : (t >= 10 && t <= 18) || (t >= 30 && t <= 34) ? 1 : 0; };
        assert(tc::closestDashEnd(20, 60, dashing) == 20);
        assert(tc::closestDashEnd(14, 60, dashing) == 20 && tc::closestDashEnd(26, 60, dashing) == 20);
        assert(tc::closestDashEnd(38, 60, dashing) == 38 && tc::closestDashEnd(200, 60, dashing) == 38);
        assert(tc::closestDashEnd(20, 60, [](int) { return 0; }) == -1 && tc::closestDashEnd(20, 0, dashing) == -1);
    }

    std::cout << "Window math tests passed\n";
}
