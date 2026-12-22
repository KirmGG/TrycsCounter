// The count: baseline replay, trials from checkpoints, corrections, results.

#include "App.hpp"

namespace tc {

namespace {

// A checkpoint check replays this much further than the trial needs.
constexpr int kControlExtraTicks = 480;
constexpr char const* kOtherModCheckpoints = "Another mod changed the practice checkpoints or the level clock while counting (a mod that places, loads or removes checkpoints, or replays attempts, like Attempt Playback). Turn it off and count again.";
// An input that takes this long is logged with where its time went.
constexpr double kSlowInputSeconds = 5.0;

} // namespace

void startProbing(Session& s) {
    s.knownRuns.clear();
    s.nearPath = std::max(0.f, cfg::real("path-tolerance"));
    s.pendingOutcome = ProbeOutcome::None;
    s.stage = Stage::Probing;
    if (s.deepMode) {
        s.skipVisuals = cfg::flag("fast-visuals");
        s.skipVisualsRejections = 0;
        s.freeFlight = freeFlightInputs(s);
        // The edges first (setting "Check edges"), then the Deep Count jobs.
        if (s.borderMode) finishBorderSearch(s);
        else if (s.edgeCheckRan || !prepareEdgeChecks(s)) buildDeepJobs(s);
        s.trialBase.clear();
        // An empty planner: the first job starts in advanceProbing.
        s.planner.begin({}, plannerConfig(s, s.source.endTick, s.source.endKind));
        return;
    }
    s.skipVisuals = cfg::flag("fast-visuals");
    s.skipVisualsRejections = 0;
    s.trialBase = s.source.events;
    s.dependent.assign(s.source.events.size(), 0);
    s.deep.clear();
    s.exactTrials.clear();
    s.trialDeathP2.clear();
    s.otherMarker.clear();
    s.freeFlight = freeFlightInputs(s);
    auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
    config.carryFreePress = true;
    s.planner.begin(plannerInputs(s.source.events, s.units, &s.freeFlight), config);
    // Going on with a stopped count: the inputs it measured stay.
    if (auto resume = std::exchange(s.resume, std::nullopt)) {
        if (resume->signature == s.planner.signature() && s.planner.resumeAt(resume->index, resume->windows, resume->earlyAtPress)) {
            for (size_t k = static_cast<size_t>(resume->index) + 1; k < s.dependent.size() && k < resume->dependent.size(); ++k)
                s.dependent[k] = resume->dependent[k];
            log::info("Count goes on from input {} of {}", resume->index + 1, s.source.events.size());
        } else {
            Notification::create("Settings changed since the count stopped: counting all clicks again", NotificationIcon::Warning,
                5.f)->show();
        }
    }
}

// Removes checkpoints from the end of the game's list until `count` remain.
bool trimArrayTo(PlayLayer* play, size_t count, CCObject* owned) {
    auto* array = play->m_checkpointArray;
    if (!array) return count == 0;
    for (size_t guard = array->count() + 4; array->count() > count && guard > 0; --guard) {
        if (owned && array->lastObject() == owned) array->removeLastObject();
        else play->removeCheckpoint(false);
    }
    return array->count() == count;
}

namespace {

// Keeps the newest checkpoint that is still early enough for the current trial.
bool trimCheckpoints(PlayLayer* play, Session& s) {
    // Every input the trial moves (Deep Count also moves the previous click).
    int const earliest = s.trialEarliestMove;
    int const earliestNeeded = std::min(earliest, earliest + s.activeOffset()) - cfg::leadTicks();

    // A checkpoint whose runs leave the baseline before this trial ends is no use for it. Its check runs a little
    // further than the trial: a checkpoint that failed there would only fail the same check again, forever.
    int const needed = std::min(s.trialEndTick, s.trialHitLimit);
    int const checked = needed + kControlExtraTicks;
    int keepIndex = -1;
    for (size_t i = 0; i < s.checkpoints.size(); ++i) {
        auto const bad = s.checkpointBadFrom.find(s.checkpoints[i].tick);
        if (s.checkpoints[i].tick <= earliestNeeded && (bad == s.checkpointBadFrom.end() || bad->second > checked))
            keepIndex = static_cast<int>(i);
    }

    if (keepIndex < 0) {
        play->removeAllCheckpoints();
        s.checkpoints.clear();
        return true;
    }

    s.checkpoints.erase(s.checkpoints.begin() + keepIndex + 1, s.checkpoints.end());
    return trimArrayTo(play, s.checkpoints.back().arrayCount);
}

} // namespace

// Units of one physics frame in the current measurement.
int frameUnits(Session const& s) {
    return cfg::kRawTicksPerPhysicsFrame * s.units;
}

// Every button keeps its press / release order after inputs were moved.
bool keepsButtonOrder(std::vector<InputEvent> const& original, std::vector<InputEvent> moved) {
    sortByTick(moved);
    std::map<std::pair<int, bool>, std::vector<bool>> want;
    std::map<std::pair<int, bool>, std::vector<bool>> got;
    for (auto const& e : original) want[{e.button, e.player1}].push_back(e.down);
    for (auto const& e : moved) got[{e.button, e.player1}].push_back(e.down);
    return want == got;
}

namespace {

enum class TrialBuild { Ok, Skip, LevelExhausted, Exhausted };

// The deeper and wider corrections belong to the Deep Count jobs.
bool deepCorrections() {
    auto const& s = Session::get();
    return s.deepMode && !s.verifyMode;
}

// Deepest correction chain and the most trials one moved click may use for it.
int adaptDepth() {
    if (deepCorrections()) return std::clamp(cfg::integer("deep-adapt-depth"), 1, 8);
    return std::clamp(cfg::integer("adapt-depth"), 1, 6);
}

// Deep Count lets the player fix a moved click further.
int adaptFrames() {
    return deepCorrections() ? std::clamp(cfg::integer("deep-adapt-frames"), 2, 16) : 4;
}

// Steering in ship, wave and swing tries more timings.
int maxAdaptTrials(Session const& s) {
    bool const steer = s.activeTrial.index < s.freeFlight.size() && s.freeFlight[s.activeTrial.index];
    return (deepCorrections() ? 160 : 40) * (steer ? 2 : 1);
}

// Builds the input list of a trial.
TrialBuild buildTrial(Session& s, Trial const& trial) {
    auto const& events = s.trialBase.size() == s.source.events.size() ? s.trialBase : s.source.events;
    s.activeTrial = trial;
    s.trialNear = false;
    s.trialEndTick = (trial.endTick + s.units - 1) / s.units;
    s.currentTrial = events;
    s.currentTrial[trial.index] = shiftedEvent(events[trial.index], trial.shift, s.units);
    // The whole tap moves: its release keeps the same distance to the press.
    std::vector<size_t> moved{trial.index};
    auto const partner = moveHold() ? partnerOf(events, trial.index) : std::string::npos;
    if (partner != std::string::npos) {
        s.currentTrial[partner] = shiftedEvent(events[partner], trial.shift, s.units);
        moved.push_back(partner);
    }
    // A release with a press that does not matter: the whole tap moves.
    if (trial.withPrevious) {
        for (size_t i = trial.index; i-- > 0;) {
            if (events[i].button != events[trial.index].button || events[i].player1 != events[trial.index].player1) continue;
            s.currentTrial[i] = shiftedEvent(events[i], trial.shift, s.units);
            moved.push_back(i);
            break;
        }
    }
    auto following = [&](size_t index) {
        size_t i = index + 1;
        while (i < events.size() && std::find(moved.begin(), moved.end(), i) != moved.end()) ++i;
        return i;
    };

    s.adaptAfterTick = std::numeric_limits<int>::max();
    size_t const next = following(trial.index);
    s.adaptNext = next < events.size() ? next : std::string::npos;
    s.adaptAfterIndex = s.adaptNext;
    if (next < events.size()) {
        int const shiftTicks = shiftedEvent(events[next], trial.shift, s.units).tick - events[next].tick;
        s.adaptAfterTick = std::min(events[next].tick, events[next].tick + shiftTicks);
    }
    // The release that moved along is the first thing a player holds longer or shorter.
    if (partner != std::string::npos) {
        s.adaptAfterIndex = partner;
        s.adaptAfterTick = s.currentTrial[partner].tick;
    }
    // Ship, wave and swing: once the player had time to react, the next click may also come earlier to steer
    // around a death that happens before it.
    auto steerFrom = [&](size_t index) {
        if (index >= s.freeFlight.size() || !s.freeFlight[index]) return std::numeric_limits<int>::max();
        return s.currentTrial[index].tick + horizonTicks(s, index);
    };
    s.adaptSteerFrom = steerFrom(trial.index);
    // Deep Count: the click left out. Its trial must come back onto the path or live to the end of the run.
    if (s.deepMode && s.deepJobActive && s.deepCurrent.variant == 8) {
        for (size_t i : leftOutWith(events, trial.index)) s.currentTrial[i].tick = kLeftOutTick;
        s.trialEndTick = std::max(s.trialEndTick, s.source.endTick - kDyingTicks);
        return TrialBuild::Ok;
    }
    if (s.adaptChain.empty()) return TrialBuild::Ok;

    // Correction attempt: the clicks of the chain (with their releases) are re-timed.
    int groupEnd = std::numeric_limits<int>::min();
    size_t last = trial.index;
    for (auto& level : s.adaptChain) {
        if (level.index >= events.size()) return TrialBuild::Exhausted;
        // In ship, wave and swing a correction steers: the click moves alone, so it can undo the height the moved
        // click changed. A whole tap would keep that difference for the rest of the run.
        bool const steer = level.index < s.freeFlight.size() && s.freeFlight[level.index];
        auto const correction = steer ? steerShift(level.rejoin, frameUnits(s), level.attempt, adaptFrames())
                                      : correctionShift(level.baseShift, frameUnits(s), level.attempt, adaptFrames(), deepCorrections());
        if (!correction) return TrialBuild::LevelExhausted;
        if (steer && *correction == 0) return TrialBuild::Skip;
        level.correction = *correction;
        auto const corrected = shiftedEvent(events[level.index], *correction, s.units);
        // A click made after the moment the run died cannot have saved it.
        if (corrected.tick + s.activeOffset() > level.deathTick) return TrialBuild::Skip;
        s.currentTrial[level.index] = corrected;
        moved.push_back(level.index);
        groupEnd = std::max(groupEnd, corrected.tick);
        auto const levelPartner = moveHold() && !steer ? partnerOf(events, level.index) : std::string::npos;
        if (levelPartner != std::string::npos && std::find(moved.begin(), moved.end(), levelPartner) == moved.end()) {
            s.currentTrial[levelPartner] = shiftedEvent(events[levelPartner], *correction, s.units);
            moved.push_back(levelPartner);
            groupEnd = std::max(groupEnd, s.currentTrial[levelPartner].tick);
        }
        last = level.index;
    }
    if (!keepsButtonOrder(events, s.currentTrial)) return TrialBuild::Skip;

    // The last re-timed click must hold until the input after it and the lookahead.
    size_t const after = following(last);
    s.adaptAfterIndex = after < events.size() ? after : std::string::npos;
    s.adaptAfterTick = after < events.size() ? events[after].tick : std::numeric_limits<int>::max();
    s.adaptSteerFrom = steerFrom(last);
    int anchor = groupEnd;
    if (after < events.size()) anchor = std::max(anchor, events[after].tick);
    s.trialEndTick = std::max(s.trialEndTick, std::min(anchor + horizonTicks(s, last), s.source.endTick));
    return TrialBuild::Ok;
}

// The current trial is decided: tell the planner and forget the corrections.
void settleTrial(Session& s, bool survived) {
    if (!s.liveSim) {
        log::debug("Trial: input #{} shifted {:+.2f} frames: {} {} (tick {}, check until {}){}", s.activeTrial.index,
            static_cast<double>(s.activeTrial.shift) / (cfg::kRawTicksPerPhysicsFrame * s.units), survived ? "survived," : "died,",
            s.trialHow, survived ? s.trialEndTick : s.lastProbeDeathTick, s.trialEndTick,
            s.adaptChain.empty() ? "" : fmt::format(", input #{} re-timed {:+.2f} frames", s.adaptChain.front().index,
                static_cast<double>(s.adaptChain.front().correction) / (cfg::kRawTicksPerPhysicsFrame * s.units)));
    }
    s.trialHow = "";
    // A moved click that only survives when the next click is re-timed.
    if (survived && !s.adaptChain.empty() && !s.liveSim && s.adaptChain.front().index < s.dependent.size())
        s.dependent[s.adaptChain.front().index] = 1;
    // A death, or a survival without "Back on path", comes out the same every time.
    if (!s.liveSim && !s.deepMode && !(survived && s.trialNear))
        s.exactTrials[{s.activeTrial.index, s.activeTrial.shift}] = survived;
    if (!s.liveSim && !s.deepMode && !survived) s.trialDeathP2[{s.activeTrial.index, s.activeTrial.shift}] = s.lastDeathP2;
    s.planner.report(survived, survived && s.trialNear);
    s.adaptChain.clear();
    s.adaptTrials = 0;
    ++s.trialsFinished;
}

} // namespace

namespace {

// Passes the outcome of the current trial on: to the corrections, or to the planner.
void judgeTrial(Session& s) {
    if (s.pendingOutcome != ProbeOutcome::None) {
        bool const died = s.pendingOutcome == ProbeOutcome::Died;
        // Died only after the next click.
        bool handled = false;
        if (died && !s.liveSim && adaptClicks() && s.activeTrial.shift != 0 && s.adaptTrials < maxAdaptTrials(s)) {
            bool const later = s.adaptAfterIndex != std::string::npos &&
                (s.lastProbeDeathTick >= s.adaptAfterTick || s.lastProbeDeathTick >= s.adaptSteerFrom);
            if (s.adaptChain.empty()) {
                if (later) {
                    // A release that moved along already had the trial's own shift: its next candidate first.
                    int const first = s.adaptAfterIndex == partnerOf(s.source.events, s.activeTrial.index) && moveHold() ? 2 : 1;
                    s.adaptChain.push_back({s.adaptAfterIndex, s.activeTrial.shift, first, s.lastProbeDeathTick, 0,
                        s.activeTrial.shift});
                    handled = true;
                }
            } else {
                auto const& top = s.adaptChain.back();
                if (later && static_cast<int>(s.adaptChain.size()) < adaptDepth() && top.correction != 0) {
                    // The re-timed click worked, the one after it did not: fix that one too.
                    s.adaptChain.push_back({s.adaptAfterIndex, top.correction, 1, s.lastProbeDeathTick, 0,
                        top.correction - top.rejoin});
                } else {
                    ++s.adaptChain.back().attempt;
                }
                handled = true;
            }
            if (handled) ++s.adaptTrials;
        }
        if (!handled) settleTrial(s, !died);
        s.pendingOutcome = ProbeOutcome::None;
    }
}

// Which inputs the current trial moved: from when on it can be back on the path, and what sets it apart from others.
void noteMoves(Session& s) {
    // The trial can only come back onto the baseline path after every input it moved.
    s.trialConvergedSince = -1;
    s.trialConvergeAfter = std::numeric_limits<int>::min();
    s.trialEarliestMove = std::min(s.source.events[s.activeTrial.index].tick, s.currentTrial[s.activeTrial.index].tick);
    for (size_t i = 0; i < s.currentTrial.size(); ++i) {
        auto const& moved = s.currentTrial[i];
        auto const& original = s.source.events[i];
        if (moved.tick == kLeftOutTick) {
            s.trialConvergeAfter = std::max(s.trialConvergeAfter, original.tick);
            s.trialEarliestMove = std::min(s.trialEarliestMove, original.tick);
            continue;
        }
        if (moved.tick != original.tick || moved.frac != original.frac || moved.cbf != original.cbf) {
            s.trialConvergeAfter = std::max({s.trialConvergeAfter, moved.tick, original.tick});
            s.trialEarliestMove = std::min({s.trialEarliestMove, moved.tick, original.tick});
        }
    }
    if (s.trialConvergeAfter != std::numeric_limits<int>::min()) s.trialConvergeAfter += std::max(0, s.activeOffset());

    s.trialKey = {s.immunePlayer};
    for (size_t i = 0; i < s.currentTrial.size(); ++i) {
        auto const& moved = s.currentTrial[i];
        auto const& original = s.source.events[i];
        if (moved.tick == original.tick && moved.frac == original.frac && moved.cbf == original.cbf) continue;
        s.trialKey.insert(s.trialKey.end(), {static_cast<int>(i), moved.tick, moved.cbf ? 1 : 0,
            static_cast<int>(std::lround(moved.frac * 1e9))});
    }
}

// The same clicks were run before in this count: takes the outcome from there. The edge check repeats runs on purpose.
bool takeKnownRun(Session& s) {
    if (s.liveSim || s.verifyMode || !s.source.hits.empty()) return false;
    bool const strict = pathTolerance() <= 0.f;
    auto const known = s.knownRuns.find(s.trialKey, strict, s.trialEndTick);
    if (!known) return false;
    bool const died = known->end == RunOutcome::End::Died;
    s.pendingOutcome = died ? ProbeOutcome::Died : ProbeOutcome::Survived;
    if (died) {
        s.lastProbeDeathTick = known->tick;
        s.lastDeathP2 = known->player2;
    }
    s.trialNear = known->end == RunOutcome::End::Rejoined && !strict;
    s.trialHow = "known from an earlier run";
    ++s.runsSkipped;
    return true;
}

// Logs where the time of an input that took long went, once the count moves on from it.
void noteInputClock(Session& s, size_t next) {
    auto& c = s.inputClock;
    auto const now = std::chrono::steady_clock::now();
    if (c.index != next && c.index != std::string::npos) {
        double const seconds = std::chrono::duration<double>(now - c.started).count();
        if (seconds >= kSlowInputSeconds) {
            log::info("Slow input #{}: {:.1f} s, {} runs ({} trials, {} correction runs, {} checkpoint checks, {} back on "
                      "path), level resets {:.1f} s, game steps {:.1f} s, checkpoint {:.0f} ticks before the click on "
                      "average, {} runs from the level start, longest run {} ticks after the click",
                c.index, seconds, c.runs, s.trialsFinished - c.trials, s.correctionRuns - c.corrections,
                s.checkpointControls - c.checks, s.trialsConverged - c.converged, s.resetSeconds - c.resetSeconds,
                s.stepSeconds - c.stepSeconds, c.runs > 0 ? static_cast<double>(c.checkpointGap) / c.runs : 0.0,
                c.fromStart, c.longestHorizon);
        }
    }
    if (c.index != next) {
        c = {};
        c.index = next;
        c.started = now;
        c.trials = s.trialsFinished;
        c.corrections = s.correctionRuns;
        c.checks = s.checkpointControls;
        c.converged = s.trialsConverged;
        c.resetSeconds = s.resetSeconds;
        c.stepSeconds = s.stepSeconds;
    }
}

} // namespace

// Settles the outcome of the previous trial and prepares the next one.
void advanceProbing(PlayLayer* play, Session& s) {
    if (s.verifyingCheckpoint && s.pendingOutcome == ProbeOutcome::Survived && !s.checkpoints.empty()) {
        // The checkpoint reproduced the baseline up to the end of the control run.
        int& good = s.checkpointGoodUntil[s.checkpoints.back().tick];
        good = std::max(good, s.trialEndTick);
        s.pendingOutcome = ProbeOutcome::None;
    }
    if (s.verifyingCheckpoint) s.pendingOutcome = ProbeOutcome::None;
    s.verifyingCheckpoint = false;
    if (s.pendingOutcome != ProbeOutcome::None && !s.liveSim && s.trialEnded && !s.trialKey.empty())
        s.knownRuns.note(s.trialKey, pathTolerance() <= 0.f, *s.trialEnded);
    judgeTrial(s);

    while (true) {
        auto const trial = s.planner.next();
        if (!trial) {
            if (!s.liveSim) noteInputClock(s, std::string::npos);
            if (!s.liveSim) {
                if (s.deepMode && beginNextDeepJob(s)) continue;
                if (s.deepMode && s.verifyMode) {
                    finishEdgePhase(play, s);
                    return;
                }
            }
            s.stage = Stage::Complete;
            return;
        }
        auto const built = buildTrial(s, *trial);
        if (built == TrialBuild::Ok) {
            noteMoves(s);
            if (!takeKnownRun(s)) break;
            judgeTrial(s);
            continue;
        }
        if (built == TrialBuild::Skip && !s.adaptChain.empty()) {
            ++s.adaptChain.back().attempt;
            continue;
        }
        if (built == TrialBuild::LevelExhausted && s.adaptChain.size() > 1) {
            // Nothing at this depth works with the parent's candidate: the parent's next one.
            s.adaptChain.pop_back();
            ++s.adaptChain.back().attempt;
            continue;
        }
        // No correction saves this trial.
        s.adaptChain.clear();
        settleTrial(s, false);
    }

    // Noclip run: until the next hazard the recorded attempt touched, a moved click must not touch one either.
    s.trialHitLimit = std::numeric_limits<int>::max();
    {
        int const earliest = s.trialEarliestMove;
        s.trialHitFrom = earliest;
        s.trialVerifyUntil = earliest + std::min(0, s.activeOffset());
        auto const it = std::lower_bound(s.source.hits.begin(), s.source.hits.end(), earliest);
        if (it != s.source.hits.end()) s.trialHitLimit = *it;
    }
    std::erase_if(s.currentTrial, [](InputEvent const& e) { return e.tick == kLeftOutTick; });
    sortByTick(s.currentTrial);

    // A live simulation always starts from its single saved state.
    size_t expected = 0;
    bool trimmed = false;
    if (s.liveSim) {
        expected = s.liveArrayBase + 1;
        trimmed = trimArrayTo(play, expected, s.liveAnchor);
    } else {
        trimmed = trimCheckpoints(play, s);
        expected = s.checkpoints.empty() ? 0 : s.checkpoints.back().arrayCount;
    }
    if (!trimmed) {
        size_t const actual = play->m_checkpointArray ? play->m_checkpointArray->count() : 0;
        abortAnalysis(kOtherModCheckpoints, fmt::format(
            "The practice checkpoint list does not match: the game has {} checkpoints, expected {}.", actual, expected));
        return;
    }

    // The checkpoint must reproduce the baseline for the whole trial, not only up to the moved click.
    if (!s.liveSim && !s.checkpoints.empty() && !s.baselineTrace.empty()) {
        int const checkpoint = s.checkpoints.back().tick;
        int const needed = std::min(s.trialEndTick, s.trialHitLimit);
        auto const good = s.checkpointGoodUntil.find(checkpoint);
        if (good == s.checkpointGoodUntil.end() || good->second < needed) {
            s.verifyingCheckpoint = true;
            ++s.checkpointControls;
            s.currentTrial = s.source.events;
            sortByTick(s.currentTrial);
            s.trialEndTick = std::min(s.source.endTick, needed + kControlExtraTicks);
            s.trialVerifyUntil = s.trialEndTick;
            s.trialHitFrom = std::numeric_limits<int>::max();
            s.trialHitLimit = std::numeric_limits<int>::max();
            s.trialConvergeAfter = std::numeric_limits<int>::max();
        }
    }
    s.trialEnded.reset();
    if (!s.verifyingCheckpoint && !s.adaptChain.empty()) ++s.correctionRuns;
    if (!s.liveSim) {
        noteInputClock(s, s.activeTrial.index);
        auto& c = s.inputClock;
        ++c.runs;
        if (s.checkpoints.empty()) ++c.fromStart;
        else c.checkpointGap += std::max(0, s.trialEarliestMove - s.checkpoints.back().tick);
        c.longestHorizon = std::max(c.longestHorizon, s.trialEndTick - s.trialEarliestMove);
    }
}

// Presses the buttons the inputs before the replay cursor leave held.
void pressHeldInputs(PlayLayer* play, Session& s) {
    auto const& events = s.stage == Stage::Probing ? s.currentTrial : s.source.events;
    std::map<std::pair<int, bool>, bool> held = s.liveSim ? s.liveAnchorHeld : std::map<std::pair<int, bool>, bool>{};
    for (size_t i = 0; i < s.replayCursor; ++i) held[{events[i].button, events[i].player1}] = events[i].down;

    s.injecting = true;
    for (auto const& [key, isDown] : held) {
        if (isDown) play->handleButton(true, key.first, key.second);
    }
    s.injecting = false;
}

// Arms the replay of the current event list from the newest checkpoint and re-presses the buttons that are held
// at that point.
void beginSegment(PlayLayer* play, Session& s) {
    // A replay from the level start has no checkpoint boundary.
    bool const hasCheckpoint = !s.checkpoints.empty();
    int const startTick = hasCheckpoint ? s.checkpoints.back().tick : std::numeric_limits<int>::min();
    if (hasCheckpoint && currentTick(play) != startTick) {
        abortAnalysis(kOtherModCheckpoints, fmt::format(
            "After loading the checkpoint the level clock is at raw tick {}, expected {}.", currentTick(play), startTick));
        return;
    }
    auto const& events = s.stage == Stage::Probing ? s.currentTrial : s.source.events;

    s.replayCursor = 0;
    if (hasCheckpoint) {
        while (s.replayCursor < events.size() && injectTick(s, events[s.replayCursor]) <= startTick)
            ++s.replayCursor;
    }
    s.lastInjectedTick = -1;
    s.respawnedTo = std::max(0, startTick);
    if (s.stage == Stage::BaselineReplay) {
        // A new baseline run records a new reference trace and its own corrections.
        s.baselineTrace.clear();
        s.baselineDivergeTick = -1;
        s.source.fixes.clear();
        s.fixRun = 0;
        s.fixRunLastTick = -100;
        s.fixesGaveUp = false;
        s.fixLargest = 0.f;
    }

    pressHeldInputs(play, s);

    log::debug("Replay segment armed: {}, checkpoint tick {}, skipped {} of {} inputs, next tick {}, offset {}",
        hasCheckpoint ? "checkpoint" : "level start", hasCheckpoint ? startTick : -1,
        s.replayCursor, events.size(),
        s.replayCursor < events.size() ? events[s.replayCursor].tick : -1, s.activeOffset());
}

// Click Between Frames inputs are replayed by the mod itself.
void warnAboutCbf() {
    static bool warned = false;
    if (warned) return;
    auto* cbf = cbfMod();
    if (!cbf || cbf->getSettingValue<bool>("soft-toggle")) return;
    if (!cbf->getSettingValue<bool>("physics-bypass")) return;
    warned = true;
    log::warn("Click Between Frames Physics Bypass is on: the step count depends on real frame times, replays may desync.");
    Notification::create("Turn off CBF Physics Bypass: replays may desync", NotificationIcon::Warning)->show();
}

namespace {

constexpr int kRandomTriggerID = 1912;
constexpr int kAdvancedRandomTriggerID = 2068;

// Without the random of the attempt (a bot macro, an older recording) random triggers pick differently every time.
void warnAboutRandomTriggers(PlayLayer* play) {
    if (!play->m_objects) return;
    int count = 0;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        if (object->m_objectID == kRandomTriggerID || object->m_objectID == kAdvancedRandomTriggerID) ++count;
    }
    if (count == 0) return;
    log::warn("The level has {} random triggers", count);
    Notification::create(fmt::format("This level has {} random trigger{}: the count may fail", count, count == 1 ? "" : "s"),
        NotificationIcon::Warning)->show();
}

} // namespace

// Returns an error text, or an empty string when the analysis was started.
std::string startAnalysis(PlayLayer* play, RunRecord run, bool deep) {
    auto& s = Session::get();
    if (play->m_levelSettings && play->m_levelSettings->m_platformerMode)
        return "Platformer levels are not supported by this analyzer yet.";
    if (run.empty())
        return "No recorded attempt. Press Record in the TC menu (or turn on Always record), play an attempt, then press Count Windows.";

    if (auto const error = useRunStart(play, run.startX); !error.empty()) return error;
    if (s.levelLook == LevelLook::Usual && !s.countInUsual && worthLeavingOut(play)) {
        countReopened(play, LevelLook::Bare, std::move(run), deep);
        return {};
    }
    if (run.seeds.empty()) warnAboutRandomTriggers(play);
    warnAboutTps(run.tps);

    sortByTick(run.events);
    if (run.endTick <= 0) run.endTick = run.events.back().tick + cfg::lookaheadTicks();
    if (deep) s.resume.reset();

    s.resetProbeState();
    resetBorderSearch();
    s.layoutOff = false;
    s.layoutLeftAt = -1;
    s.source = std::move(run);
    s.baseOffset = 0;
    configureUnits(s, play, s.source.events);
    warnAboutCbf();
    s.recording.clear();
    s.recordingHits.clear();
    s.recordingRespawns.clear();
    s.recordHeld.clear();
    s.recordingDeathTick = -1;
    s.deepMode = deep;
    s.edgeCheckRan = false;
    clearHitborders(play);
    if (!s.borderMode) s.borders = {};
    if (deep) {
        // The results stay: Deep Count only adds to them, and a stopped one changes nothing.
        s.deepBase = s.windows;
    } else {
        s.deepCounted = false;
        s.hasResults = false;
        s.windows.clear();
        s.dependent.clear();
        s.edgeUncertain.clear();
        s.deep.clear();
    }
    resetDisplay(play);

    s.sourceTrace = s.source.trace;
    s.wasPracticeMode = play->m_isPracticeMode;
    freezePlayerStats(play, false);
    s.lastFailure = {};
    s.failureTip.clear();
    s.stage = Stage::BaselineReplay;
    s.startFromBeginning = true;
    std::string respawns;
    for (auto const& r : s.source.respawns) respawns += fmt::format(" {}(after {})", r.tick, r.reached);
    size_t again = 0;
    for (size_t i = 0; i < s.source.events.size(); ++i) again += pressedAgain(s.source.events, i);
    log::info("Starting baseline replay: {} inputs ({} presses while held), first raw tick {}, end raw tick {}, "
        "practice respawns:{}", s.source.events.size(), again, s.source.events.front().tick, s.source.endTick, respawns.empty() ? " none" : respawns);

    muteAudio(true);
    waitForScreen(false);
    if (!play->m_isPracticeMode) play->togglePracticeMode(true);
    play->removeAllCheckpoints();
    // Before the next frame is drawn: it would show the player and the checkpoints.
    refreshCountingScreen(play, true);
    return {};
}

// The end screen's Retry button restarts the level a moment later: then what was started on it runs.
void queuePendingAnalysis() {
    auto& s = Session::get();
    if (!s.afterRestart) return;
    Loader::get()->queueInMainThread([action = std::exchange(s.afterRestart, nullptr)] {
        if (PlayLayer::get() && !Session::get().drivesInput()) action();
    });
}

// Runs `action` now, or on the end screen once the level restarted through its Retry button.
void afterEndScreen(std::function<void()> action) {
    if (auto* end = shownEndLayer()) {
        Session::get().afterRestart = std::move(action);
        end->onReplay(nullptr);
        return;
    }
    action();
}

// Starts a count, on the end screen once the level restarted.
std::string beginCount(PlayLayer* play, RunRecord run, bool deep) {
    if (!shownEndLayer()) return startAnalysis(play, std::move(run), deep);
    afterEndScreen([run = std::move(run), deep]() mutable {
        auto& s = Session::get();
        auto const error = startAnalysis(PlayLayer::get(), std::move(run), deep);
        if (error.empty()) return;
        s.deepAfterCount = false;
        s.recountPath.reset();
        showError(error);
    });
    return {};
}

// The count before a Deep Count is done (Deep Count without results, Recount of a deep run).
void startDeepAfterCount() {
    auto& s = Session::get();
    auto* play = PlayLayer::get();
    if (!play || !resultsForLevel(play) || s.drivesInput()) {
        s.recountPath.reset();
        if (!s.drivesInput()) leaveCountingScreen(play);
        return;
    }
    if (auto const error = startAnalysis(play, RunRecord(s.source), true); !error.empty()) {
        s.recountPath.reset();
        leaveCountingScreen(play);
        afterCount([error] { showError(error); });
        return;
    }
    resumeFromPause();
}

bool startReplay(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || !s.hasResults || s.resultsKey != s.levelKey || s.source.empty()) return false;
    if (auto const error = useRunStart(play, s.source.startX); !error.empty()) {
        showError(error);
        return false;
    }

    // Keep the input alignment that the baseline replay settled on.
    auto const alignment = s.alignmentIndex;
    s.resetProbeState();
    s.alignmentIndex = alignment;
    if (play->m_isPracticeMode) play->togglePracticeMode(false);
    play->removeAllCheckpoints();
    s.checkpoints.clear();
    freezePlayerStats(play, true);
    s.stage = Stage::Replay;
    s.startFromBeginning = true;
    return true;
}

// A count that stops before its end keeps what it measured, so Count Windows can go on with it.
namespace {

std::filesystem::path progressPath(std::string const& key) {
    return saved::runsDir(key) / "count-progress.autosave";
}

} // namespace

void keepCountProgress(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || s.stage != Stage::Probing || s.deepMode || s.liveSim || s.borderMode || s.levelKey.empty()) return;
    int const index = s.planner.currentInput();
    size_t const total = s.source.events.size();
    if (index < 0 || static_cast<size_t>(index) + 1 >= total || s.planner.results().size() != total) return;
    saved::SavedRun data;
    data.run = s.source;
    saved::writeTrace(progressPath(s.levelKey), data.run);
    data.run.fixes.clear();   // the baseline replay finds them again
    data.windows.assign(total, WindowResult{});
    data.levelName = saved::levelNameOf(play);
    data.created = saved::nowUnix();
    auto json = saved::toJson(data);
    // All fields of the measured windows, the islands too.
    auto windows = matjson::Value::array();
    for (auto const& w : s.planner.results()) {
        windows.push(std::vector<matjson::Value>{w.earlyTicks, w.lateTicks, w.stepTicks, w.unitsPerTick, w.earlyCapped,
            w.lateCapped, w.valid, w.exceeded, w.earlyIslandFrom, w.earlyIslandTo, w.lateIslandFrom, w.lateIslandTo, w.shortCheck});
    }
    json["measured"] = std::move(windows);
    std::vector<matjson::Value> early, dependent;
    for (char c : s.planner.earlyAtPress()) early.push_back(static_cast<int>(c));
    for (size_t k = static_cast<size_t>(index) + 1; k < s.dependent.size(); ++k) {
        if (s.dependent[k]) dependent.push_back(static_cast<int>(k));
    }
    json["earlyAtPress"] = early;
    json["measuredDependent"] = dependent;
    json["resumeIndex"] = index;
    json["signature"] = s.planner.signature();
    auto const dir = saved::runsDir(s.levelKey);
    if (geode::utils::file::createDirectoryAll(geodePath(dir)).isErr()) return;
    if (auto result = geode::utils::file::writeStringSafe(geodePath(progressPath(s.levelKey)), json.dump(matjson::NO_INDENTATION));
        result.isErr()) {
        log::warn("Could not keep the stopped count: {}", result.unwrapErr());
        return;
    }
    log::info("Kept the stopped count: {} of {} inputs counted", total - 1 - static_cast<size_t>(index), total);
}

std::optional<StoppedCount> stoppedCount(std::string const& key) {
    auto text = geode::utils::file::readString(geodePath(progressPath(key)));
    if (text.isErr()) return std::nullopt;
    auto parsed = matjson::parse(text.unwrap());
    if (parsed.isErr()) return std::nullopt;
    auto const& root = parsed.unwrap();
    auto data = saved::fromJson(root);
    if (data.isErr()) return std::nullopt;
    StoppedCount stopped;
    stopped.run = std::move(data.unwrap().run);
    saved::readTrace(progressPath(key), stopped.run);
    size_t const total = stopped.run.events.size();
    auto& p = stopped.progress;
    p.index = root["resumeIndex"].as<int>().unwrapOr(-1);
    p.signature = root["signature"].asString().unwrapOr("");
    if (auto list = root["measured"].asArray(); list.isOk()) {
        for (auto const& item : list.unwrap()) {
            auto f = item.asArray();
            if (f.isErr() || f.unwrap().size() < 12) return std::nullopt;
            auto const& v = f.unwrap();
            auto number = [&](size_t i) { return v[i].as<int>().unwrapOr(0); };
            WindowResult w;
            w.earlyTicks = number(0);
            w.lateTicks = number(1);
            w.stepTicks = number(2);
            w.unitsPerTick = number(3);
            w.earlyCapped = v[4].asBool().unwrapOr(false);
            w.lateCapped = v[5].asBool().unwrapOr(false);
            w.valid = v[6].asBool().unwrapOr(false);
            w.exceeded = v[7].asBool().unwrapOr(false);
            w.earlyIslandFrom = number(8);
            w.earlyIslandTo = number(9);
            w.lateIslandFrom = number(10);
            w.lateIslandTo = number(11);
            w.shortCheck = v.size() > 12 && v[12].asBool().unwrapOr(false);
            p.windows.push_back(w);
        }
    }
    if (auto list = root["earlyAtPress"].asArray(); list.isOk()) {
        for (auto const& item : list.unwrap()) p.earlyAtPress.push_back(static_cast<char>(item.as<int>().unwrapOr(0)));
    }
    p.dependent.assign(total, 0);
    if (auto list = root["measuredDependent"].asArray(); list.isOk()) {
        for (auto const& item : list.unwrap()) {
            int const k = item.as<int>().unwrapOr(-1);
            if (k >= 0 && static_cast<size_t>(k) < total) p.dependent[static_cast<size_t>(k)] = 1;
        }
    }
    if (p.index < 0 || static_cast<size_t>(p.index) >= total || p.windows.size() != total || p.earlyAtPress.size() != total)
        return std::nullopt;
    return stopped;
}

void forgetStoppedCount(std::string const& key) {
    saved::removeRun(progressPath(key));
}

} // namespace tc
