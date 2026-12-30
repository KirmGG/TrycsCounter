// Deep Count: previous-click timings, holes, easier approach, deeper corrections.

#include "App.hpp"

namespace tc {

namespace {

// The normal count measures every click with all other clicks where they were.

// A value in the measurement units of `result`, converted to those of this count.
int toCurrentUnits(Session const& s, int value, WindowResult const& result) {
    int const from = std::max(1, result.unitsPerTick);
    return static_cast<int>(std::lround(static_cast<double>(value) * s.units / from));
}

// Moves input `index` of `list` by `shift` units, with its release when whole taps move.
void moveWithRelease(std::vector<InputEvent>& list, std::vector<InputEvent> const& events, size_t index, int shift,
    int units, size_t keep) {
    list[index] = shiftedEvent(events[index], shift, units);
    auto const partner = moveHold() ? partnerOf(events, index) : std::string::npos;
    if (partner != std::string::npos && partner != keep) list[partner] = shiftedEvent(events[partner], shift, units);
}

// Part of an input's window Deep Count moves it within: at the very edge the run only just survives.
constexpr double kDeepSampleReach = 0.75;

// The two candidates of the next input of an easier approach search.
bool pushApproachJobs(Session& s, size_t k) {
    auto it = s.approach.find(k);
    if (it == s.approach.end()) return false;
    auto& state = it->second;
    int const step = std::max(1, s.stepTicks);
    int const reachUnits = 3 * frameUnits(s);
    while (state.next < state.inputs.size()) {
        size_t const j = state.inputs[state.next];
        auto const& w = s.deepBase[j];
        int const early = static_cast<int>(std::min(toCurrentUnits(s, w.earlyTicks, w), reachUnits) * kDeepSampleReach) / step * step;
        int const late = static_cast<int>(std::min(toCurrentUnits(s, w.lateTicks, w), reachUnits) * kDeepSampleReach) / step * step;
        state.pending = 0;
        state.candidateBest = 0.0;
        state.candidateShift = 0;
        for (int shift : {-early, late}) {
            if (shift == 0) continue;
            s.deepJobs.push_back({k, j, shift, 4});
            ++state.pending;
            ++s.deepJobsTotal;
        }
        if (state.pending > 0) return true;
        ++state.next;
    }
    return false;
}

// A candidate of the easier approach search is measured.
void finishApproachJob(Session& s, size_t k, int shift, WindowResult const& result) {
    auto it = s.approach.find(k);
    if (it == s.approach.end()) return;
    auto& state = it->second;
    double const frames = result.valid ? cfg::framesOrLimit(result) : 0.0;
    if (frames > state.candidateBest) {
        state.candidateBest = frames;
        state.candidateShift = shift;
    }
    if (--state.pending > 0) return;
    if (state.candidateBest > state.best + 1e-6) {
        state.best = state.candidateBest;
        state.keep.push_back({state.inputs[state.next], state.candidateShift});
    }
    ++state.next;
    pushApproachJobs(s, k);
}

// "the press before it 1.50 frames later, the 2nd release before it 0.50 earlier"
std::string describeApproach(Session const& s, size_t k, std::vector<ApproachMove> const& moves) {
    auto const& events = s.source.events;
    std::string text;
    for (auto const& move : moves) {
        if (move.input >= events.size()) continue;
        bool const down = events[move.input].down;
        int nth = 0;
        for (size_t i = move.input; i < k; ++i) {
            if (events[i].down == down) ++nth;
        }
        double const frames = std::abs(move.shift) / static_cast<double>(frameUnits(s));
        std::string const which = nth <= 1 ? "" : nth == 2 ? "2nd " : nth == 3 ? "3rd " : fmt::format("{}th ", nth);
        if (!text.empty()) text += ", ";
        text += fmt::format("the {}{} before {} {}", which, down ? "press" : "release",
            frameLabel(frames, cfg::digits(s.stepTicks, s.units), false),
            move.shift < 0 ? "earlier" : "later");
    }
    return text;
}

// The press that belongs to the release at `index`, or npos.
size_t pressOf(std::vector<InputEvent> const& events, size_t index) {
    for (size_t i = index; i-- > 0;) {
        if (partnerOf(events, i) == index) return i;
    }
    return std::string::npos;
}

// The window of input `other` in units of this count. A free one was measured only until it was wide enough: a side that
// was not reached counts as half of the display limit.
struct OtherTimings {
    int early = 0;
    int late = 0;
    bool guess = false;
};
OtherTimings timingsOf(Session const& s, size_t other) {
    auto const& w = s.deepBase[other];
    OtherTimings t{toCurrentUnits(s, w.earlyTicks, w), toCurrentUnits(s, w.lateTicks, w)};
    if (w.exceeded && t.late == 0) {
        t.late = cfg::maxWindowTicks() * s.units / 2;
        t.early = std::min(t.early, t.late);
        t.guess = true;
    }
    return t;
}

// The window of input `k` with everything as recorded, the free ones as the display limit.
double recordedWindow(Session const& s, size_t k) {
    return cfg::framesOrLimit(k < s.deepRebase.size() && s.deepRebase[k] ? *s.deepRebase[k] : s.deepBase[k]);
}

enum class Timings { All, Ends, Between };

// Holds that change a window by less than this (in frames, and as a part of it) do not matter: the game rounds speeds, so
// every hold moves the icon by a hair.
constexpr double kSameWindow = 0.02;
constexpr double kSameWindowPart = 0.05;

// Measures input `k` again with input `other` at other timings: spread evenly over the inner three quarters of its window.
void pushSamples(Session& s, size_t k, size_t other, int variant, Timings which) {
    auto const& events = s.source.events;
    auto const range = timingsOf(s, other);
    int const samples = std::clamp(static_cast<int>(cfg::integer("deep-samples")), 2, 9);
    // Letting go inside a step splits it, and that moves the icon a little wherever it happens, also in a UFO where the hold
    // does nothing. A release moved by whole frames is split at the same place.
    int const frame = frameUnits(s);
    bool const wholeFrames = !events[other].down && (range.early + range.late) * kDeepSampleReach >= (samples - 1) * frame;
    auto const shifts = spreadTimings(range.early, range.late, kDeepSampleReach, samples,
        wholeFrames ? frame : std::max(1, s.stepTicks));
    for (size_t i = 0; i < shifts.size(); ++i) {
        bool const end = i == 0 || i + 1 == shifts.size();
        if ((which == Timings::Ends && !end) || (which == Timings::Between && end)) continue;
        auto moved = events;
        moveWithRelease(moved, events, other, shifts[i], s.units, k);
        if (!keepsButtonOrder(events, moved)) continue;
        DeepJob job{k, other, shifts[i], variant};
        job.ends = which == Timings::Ends;
        job.guess = range.guess;
        s.deepJobs.push_back(job);
        ++s.deepJobsTotal;
    }
}

// Keeps the window measured by `job`. The timings between the ends follow when an end changed the window.
void storeSample(Session& s, DeepJob const& job, WindowResult const& result) {
    size_t const k = job.index;
    if (!result.valid && job.guess) return;
    s.deepSamples[k].push_back({job.prev, job.prevShift, job.follow, result});
    if (!job.ends || (result.valid && std::abs(cfg::framesOrLimit(result) - recordedWindow(s, k)) <= 0.06)) return;
    for (auto& other : s.deepJobs) {
        if (other.index == k && other.prev == job.prev && other.variant == job.variant) other.ends = false;
    }
    pushSamples(s, k, job.prev, job.variant, Timings::Between);
}

// The early side of a release can go on past its press, which then moves along. Only the normal count measures that.
bool wentPastPress(Session const& s, size_t k) {
    auto const& events = s.source.events;
    if (events[k].down) return false;
    auto const inputs = plannerInputs(events, s.units, &s.freeFlight);
    for (size_t i = k; i-- > 0;) {
        if (events[i].button != events[k].button || events[i].player1 != events[k].player1) continue;
        auto const& w = s.deepBase[k];
        return toCurrentUnits(s, w.earlyTicks, w) > inputs[k].tick - inputs[i].tick;
    }
    return false;
}

} // namespace

void buildDeepJobs(Session& s) {
    auto const& events = s.source.events;
    s.deepJobs.clear();
    s.deepSamples.assign(events.size(), {});
    s.deepHoles.assign(events.size(), std::nullopt);
    s.approach.clear();
    s.deepRebase.assign(events.size(), std::nullopt);
    s.unneeded.assign(events.size(), 0);
    s.deepJobsTotal = 0;
    // Only a click shortly before can change the outcome of this one.
    int const reach = 2 * cfg::lookaheadTicks() + cfg::maxShiftTicks();
    for (size_t k = 0; k < events.size() && k < s.deepBase.size(); ++k) {
        // Free with the recorded timings, but maybe not with the previous click earlier or later.
        bool const free = events[k].down && s.deepBase[k].valid && s.deepBase[k].exceeded;
        if (!free && !overlay::isShown(events[k], s.deepBase[k])) continue;
        // Works only on whole frames: windows measured in fractions say nothing about it.
        if (s.precise && k < s.antiCbf.size() && s.antiCbf[k]) continue;
        if (!events[k].down) {
            // How long there is to let go can depend on when the button was pressed.
            size_t const press = pressOf(events, k);
            if (press != std::string::npos && s.deepBase[press].valid && !wentPastPress(s, k) &&
                cfg::frames(s.deepBase[k]) <= cfg::maxDisplayFrames() / 2.0 + 1e-9)
                pushSamples(s, k, press, 0, Timings::All);
            s.deepJobs.push_back({k, k, 0, 5});
            continue;
        }
        size_t prev = std::string::npos;
        for (size_t i = k; i-- > 0;) {
            if (events[i].down) {
                prev = i;
                break;
            }
        }
        if (prev != std::string::npos && events[k].tick - events[prev].tick <= reach && s.deepBase[prev].valid) {
            pushSamples(s, k, prev, 0, free ? Timings::Ends : Timings::All);
            // How long the previous click was held: in ship and wave this decides where you are when you click.
            auto const release = partnerOf(events, prev);
            if (!free && release < k && s.deepBase[release].valid) pushSamples(s, k, release, 10, Timings::Ends);
        }
        if (free) continue;
        // Measured with the best hold already: no other holds, and no window past its edges.
        bool const bestHold = usesBestHold(s, k);
        // Another hold: the release of this click earlier or later, over the inner part of the release's window.
        // A whole tap moves when the click is measured, so the hold can change the window.
        auto const release = moveHold() ? partnerOf(events, k) : std::string::npos;
        if (!bestHold && release != std::string::npos && release < s.deepBase.size() && s.deepBase[release].valid) {
            pushSamples(s, k, release, 9, Timings::All);
        }
        // Holes: does the click work again beyond the edges of its window?
        if (!bestHold && cfg::integer("island-frames") > 0) s.deepJobs.push_back({k, k, 0, 2});
        // Easier approach of a hard click (at most a quarter of the display limit).
        double const base = cfg::frames(s.deepBase[k]);
        int const approachInputs = cfg::integer("approach-inputs");
        if (approachInputs > 0 && base <= cfg::maxDisplayFrames() / 4.0 + 1e-9) {
            ApproachState state;
            state.base = base;
            state.best = base;
            for (size_t i = k; i-- > 0 && static_cast<int>(state.inputs.size()) < approachInputs;) {
                if (events[k].tick - events[i].tick > reach) break;
                if (s.deepBase[i].valid) state.inputs.push_back(i);
            }
            if (!state.inputs.empty()) {
                s.approach[k] = std::move(state);
                pushApproachJobs(s, k);
            }
        }
        // The window itself again, strictly and with the wide search. Runs first: the others use the corrections it found.
        s.deepJobs.push_back({k, k, 0, 5});
    }
    // Is the click needed at all?
    for (size_t k = 0; k < events.size() && k < s.deepBase.size(); ++k) {
        if (overlay::isShown(events[k], s.deepBase[k])) s.deepJobs.push_back({k, k, 0, 8});
    }
    // Duals played by one player.
    s.otherMarker.resize(events.size(), 0);
    for (size_t k = 0; k < events.size() && k < s.deepBase.size(); ++k) {
        auto const& w = s.deepBase[k];
        if (!events[k].dual || !overlay::isShown(events[k], w) || w.earlyCapped || w.lateCapped) continue;
        int const step = std::max(1, toCurrentUnits(s, w.stepTicks, w));
        auto const early = s.trialDeathP2.find({k, -(toCurrentUnits(s, w.earlyTicks, w) + step)});
        auto const late = s.trialDeathP2.find({k, toCurrentUnits(s, w.lateTicks, w) + step});
        if (early == s.trialDeathP2.end() || late == s.trialDeathP2.end()) continue;
        bool const upper = events[k].otherP2;
        if (early->second == upper && late->second == upper) s.deepJobs.push_back({k, k, 0, 7});
    }
    // Run from the back, using up the checkpoints on the way: they must be in level order.
    std::stable_sort(s.deepJobs.begin(), s.deepJobs.end(), [](DeepJob const& a, DeepJob const& b) { return a.index < b.index; });
    s.deepJobsTotal = s.deepJobs.size();
    s.deepJobActive = false;
}

// Stores what the finished job found and starts the next one.
bool beginNextDeepJob(Session& s) {
    if (s.deepJobActive) {
        auto const& results = s.planner.results();
        size_t const k = s.deepCurrent.index;
        s.deepJobActive = false;
        if (s.deepCurrent.variant == 5) {
            if (k < results.size() && k < s.deepRebase.size() && results[k].valid) {
                s.deepRebase[k] = results[k];
                // The easier approach starts from this window.
                if (auto it = s.approach.find(k); it != s.approach.end()) {
                    auto const& r = results[k];
                    double const frames = cfg::framesOrLimit(r);
                    it->second.base = frames;
                    it->second.best = frames;
                }
            }
        } else if (s.deepCurrent.variant == 8) {
            auto const& outcomes = s.planner.fixedOutcomes();
            if (!outcomes.empty() && outcomes[0] == 1) {
                for (size_t i : leftOutWith(s.source.events, k)) {
                    if (i < s.unneeded.size()) s.unneeded[i] = 1;
                }
            }
        } else if (s.deepCurrent.variant == 9) {
            // A hold the click does not work with at your timing says nothing about its window.
            if (k < results.size() && k < s.deepSamples.size() && results[k].valid) storeSample(s, s.deepCurrent, results[k]);
        } else if (s.deepCurrent.variant == 7) {
            // The upper player's click is the hard one if the lower one alone has more than 2 frames more.
            if (k < results.size() && k < s.otherMarker.size() && results[k].valid)
                s.otherMarker[k] = cfg::framesOrLimit(results[k]) - cfg::frames(s.deepBase[k]) > 2.0 + 1e-6;
        } else if (k < results.size() && s.deepCurrent.variant == 4) {
            finishApproachJob(s, k, s.deepCurrent.prevShift, results[k]);
        } else if (k < results.size() && k < s.deepSamples.size() && k < s.deepHoles.size()) {
            if (s.deepCurrent.variant == 2) {
                s.deepHoles[k] = results[k];
            } else if (!results[k].valid && !s.deepCurrent.follow) {
                // With the previous click earlier or later a player clicks this one earlier or later too.
                auto again = s.deepCurrent;
                again.follow = true;
                s.deepJobs.push_back(again);
                ++s.deepJobsTotal;
            } else {
                storeSample(s, s.deepCurrent, results[k]);
            }
        }
    }
    s.immunePlayer = 0;
    if (s.deepJobs.empty()) return false;
    s.deepCurrent = s.deepJobs.back();
    s.deepJobs.pop_back();
    s.deepJobActive = true;

    // Strict trials: the re-measure that replaces the window.
    size_t const index = s.deepCurrent.index;
    s.strictTrials = s.deepCurrent.variant == 5;

    auto const& events = s.source.events;
    if (s.deepCurrent.variant == 8) {
        // One trial without the click; the other clicks stay where they were, none is re-timed.
        s.trialBase = events;
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(index);
        config.fixedShifts = {0};
        s.planner.begin(plannerInputs(s.trialBase, s.units), config);
        return true;
    }
    if (s.deepCurrent.variant == 7) {
        // The lower player alone: the upper one cannot die.
        s.immunePlayer = events[index].otherP2 ? 2 : 1;
        s.trialBase = events;
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(index);
        s.planner.begin(plannerInputs(s.trialBase, s.units, &s.freeFlight), config);
        return true;
    }
    if (s.deepCurrent.variant == 5) {
        // The click where it was, everything else as recorded: the deeper corrections only.
        s.trialBase = events;
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(s.deepCurrent.index);
        s.planner.begin(plannerInputs(s.trialBase, s.units, &s.freeFlight), config);
        return true;
    }
    if (s.deepCurrent.variant == 4) {
        // Easier approach: the moves kept so far and the candidate.
        size_t const k = s.deepCurrent.index;
        s.trialBase = events;
        if (auto it = s.approach.find(k); it != s.approach.end()) {
            for (auto const& kept : it->second.keep) moveWithRelease(s.trialBase, events, kept.input, kept.shift, s.units, k);
        }
        moveWithRelease(s.trialBase, events, s.deepCurrent.prev, s.deepCurrent.prevShift, s.units, k);
        if (!keepsButtonOrder(events, s.trialBase)) {
            // Not a playable variant: counts as nothing found.
            finishApproachJob(s, k, s.deepCurrent.prevShift, WindowResult{});
            s.deepJobActive = false;
            return beginNextDeepJob(s);
        }
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(k);
        config.controlTrial = true;
        s.planner.begin(plannerInputs(s.trialBase, s.units, &s.freeFlight), config);
        return true;
    }
    if (s.deepCurrent.variant == 2) {
        // The window is known: only the shifts past its edges are tried.
        size_t const k = s.deepCurrent.index;
        auto const& w = k < s.deepRebase.size() && s.deepRebase[k] ? *s.deepRebase[k] : s.deepBase[k];
        s.trialBase = events;
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(s.deepCurrent.index);
        config.knownEarly = toCurrentUnits(s, w.earlyTicks, w);
        config.knownLate = toCurrentUnits(s, w.lateTicks, w);
        config.islandSteps = config.coarseSteps * cfg::integer("island-frames");
        s.planner.begin(plannerInputs(s.trialBase, s.units, &s.freeFlight), config);
        return true;
    }
    s.trialBase = events;
    moveWithRelease(s.trialBase, events, s.deepCurrent.prev, s.deepCurrent.prevShift, s.units, s.deepCurrent.index);
    if (s.deepCurrent.follow) {
        // This click (with its release) keeps its distance to the previous one.
        size_t const k = s.deepCurrent.index;
        moveWithRelease(s.trialBase, events, k, s.deepCurrent.prevShift, s.units, s.deepCurrent.prev);
        if (!keepsButtonOrder(events, s.trialBase)) {
            storeSample(s, s.deepCurrent, WindowResult{});
            s.deepJobActive = false;
            return beginNextDeepJob(s);
        }
    }

    auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
    config.onlyIndex = static_cast<int>(s.deepCurrent.index);
    // With the previous click or the release moved, this click must still work where it is.
    config.controlTrial = true;
    s.planner.begin(plannerInputs(s.trialBase, s.units, &s.freeFlight), config);
    return true;
}

// Ranges of every click after Deep Count, from the normal windows and the jobs.
void finishDeep(Session& s) {
    auto const& events = s.source.events;
    s.deep.assign(events.size(), DeepRange{});
    if (s.dependent.size() != events.size()) s.dependent.assign(events.size(), 0);
    double const framesPerUnit = static_cast<double>(cfg::windowFps()) / (static_cast<double>(cfg::rawTps()) * s.units);
    for (size_t k = 0; k < events.size() && k < s.deepSamples.size() && k < s.deepHoles.size() && k < s.deepBase.size(); ++k) {
        // The window with the deeper corrections replaces the normal one.
        if (k < s.deepRebase.size() && s.deepRebase[k] && k < s.windows.size()) {
            auto r = *s.deepRebase[k];
            if (wentPastPress(s, k)) {
                r.earlyTicks = toCurrentUnits(s, s.deepBase[k].earlyTicks, s.deepBase[k]);
                r.earlyCapped = s.deepBase[k].earlyCapped;
            }
            s.windows[k] = r;
        }
        auto const& found = s.deepSamples[k];
        auto const& holes = s.deepHoles[k];
        if (found.empty() && !holes) continue;
        double const base = cfg::framesOrLimit(k < s.windows.size() ? s.windows[k] : s.deepBase[k]);
        DeepRange range{base, base, false};
        bool const precise = cfg::isPrecise(s.deepBase[k]);
        std::map<size_t, std::vector<TimedSample>> byInput;
        if (holes && holes->valid) {
            auto spans = windowSpans(*holes, framesPerUnit);
            if (spans.size() > 1) {
                range.spans = std::move(spans);
                range.step = holes->stepTicks * framesPerUnit;
            }
        }
        for (auto const& sample : found) {
            auto const& result = sample.result;
            if (!result.valid) {
                range.broken = true;
                continue;
            }
            // A single-step window with the previous click moved.
            if (precise && result.earlyTicks == 0 && result.lateTicks == 0 && base > 0.5) continue;
            double const frames = cfg::framesOrLimit(result);
            range.lo = std::min(range.lo, frames);
            range.hi = std::max(range.hi, frames);
            auto const other = timingsOf(s, sample.other);
            byInput[sample.other].push_back({static_cast<double>(sample.shift), frames, timingWeight(sample.shift, other.early, other.late)});
        }
        if (range.hi - range.lo <= std::min(kSameWindow, base * kSameWindowPart)) range.lo = range.hi = base;
        // The average over the timings of the other inputs, weighted by how likely each one is.
        if (range.ranged()) {
            std::vector<std::vector<TimedSample>> inputs;
            for (auto& [index, samples] : byInput) {
                auto const other = timingsOf(s, index);
                auto const inner = innerTimings(other.early, other.late, kDeepSampleReach);
                if (inner.from <= 0.0 && inner.to >= 0.0) samples.push_back({0.0, base, timingWeight(0.0, other.early, other.late)});
                inputs.push_back(std::move(samples));
            }
            range.typical = expectedWindow(base, inputs);
            // Free only with the recorded timings: the measured window closest to the average takes its place.
            if (k < s.windows.size() && s.windows[k].exceeded && range.typical < base - 1e-6) {
                DeepSample const* closest = nullptr;
                for (auto const& sample : found) {
                    if (!overlay::isShown(events[k], sample.result)) continue;
                    if (!closest || std::abs(cfg::frames(sample.result) - range.typical) <
                        std::abs(cfg::frames(closest->result) - range.typical)) closest = &sample;
                }
                if (closest) {
                    auto r = closest->result;
                    if (closest->follow) {
                        // Seen from where the click was recorded.
                        int const sides = r.earlyTicks + r.lateTicks;
                        r.earlyTicks = std::clamp(r.earlyTicks - closest->shift, 0, sides);
                        r.lateTicks = sides - r.earlyTicks;
                    }
                    s.windows[k] = r;
                }
            }
            // Still free.
            if (k < s.windows.size() && s.windows[k].exceeded) continue;
        }
        s.deep[k] = range;
    }
    // A click the run does not need is cut: no marker, not counted, like a free window.
    for (size_t k = 0; k < events.size() && k < s.unneeded.size() && k < s.windows.size(); ++k) {
        if (!s.unneeded[k]) continue;
        s.windows[k].exceeded = true;
        if (k < s.deep.size()) s.deep[k] = DeepRange{};
        if (k < s.dependent.size()) s.dependent[k] = 0;
    }
    for (auto const& [k, state] : s.approach) {
        if (k >= s.deep.size() || state.keep.empty() || state.best <= state.base + 1e-6) continue;
        if (s.deep[k].lo <= 0.0) s.deep[k].lo = s.deep[k].hi = state.base;
        s.deep[k].easier = state.best;
        s.deep[k].easierHow = describeApproach(s, k, state.keep);
    }
    for (size_t k = 0; k < events.size() && k < s.deep.size(); ++k) {
        if (s.deep[k].broken || s.deep[k].ranged()) s.dependent[k] = 1;
    }
}

} // namespace tc
