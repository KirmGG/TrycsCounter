// The count: baseline replay, trials from checkpoints, corrections, results.

#include "App.hpp"

namespace tc {

namespace {

// A checkpoint check replays this much further than the trial needs.
constexpr int kControlExtraTicks = 480;
constexpr char const* kOtherModCheckpoints = "Another mod changed the practice checkpoints or the level clock while counting (a mod that places, loads or removes checkpoints, or replays attempts, like Attempt Playback). Turn it off and count again.";
// Timings of the last release that are tried for one shift of its press.
constexpr int kFineTrials = 80;

} // namespace

void startProbing(Session& s) {
    s.knownRuns.clear();
    s.hold.reset();
    startMerging(PlayLayer::get(), s);
    s.nearPath = std::max(0.f, cfg::real("path-tolerance"));
    s.pendingOutcome = ProbeOutcome::None;
    s.stage = Stage::Probing;
    if (findingWindow() || (s.source.fitClicks && beginFitTrials(s))) {
        s.skipVisuals = cfg::flag("fast-visuals");
        s.skipVisualsRejections = 0;
        s.checkingVisuals = false;
        if (findingWindow()) beginFindTrials(s);
        return;
    }
    if (s.deepMode) {
        s.skipVisuals = cfg::flag("fast-visuals");
        s.skipVisualsRejections = 0;
        s.checkingVisuals = false;
        s.freeFlight = freeFlightInputs(s);
        if (s.borderMode) finishBorderSearch(s);
        else buildDeepJobs(s);
        s.trialBase.clear();
        // An empty planner: the first job starts in advanceProbing.
        s.planner.begin({}, plannerConfig(s, s.source.endTick, s.source.endKind));
        return;
    }
    s.skipVisuals = cfg::flag("fast-visuals");
    s.skipVisualsRejections = 0;
    s.checkingVisuals = false;
    s.trialBase = s.source.events;
    s.dependent.assign(s.source.events.size(), 0);
    s.antiCbf.assign(s.source.events.size(), 0);
    s.deep.clear();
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

// How far a checkpoint has to follow the baseline for the current trial. A try of Find goes on after the end of the run.
int checkedTo(Session const& s) {
    return std::min({s.trialEndTick, s.trialHitLimit, s.source.endTick, static_cast<int>(s.baselineTrace.size()) - 1});
}

// Keeps the newest checkpoint that is still early enough for the current trial.
bool trimCheckpoints(PlayLayer* play, Session& s) {
    // Every input the trial moves (Deep Count also moves the previous click).
    int const earliest = s.trialEarliestMove;
    int const earliestNeeded = std::min(earliest, earliest + s.activeOffset()) - cfg::leadTicks();

    // A checkpoint whose runs leave the baseline before this trial ends is no use for it. Its check runs a little
    // further than the trial: a checkpoint that failed there would only fail the same check again, forever.
    int const checked = checkedTo(s) + kControlExtraTicks;
    int keepIndex = -1;
    for (size_t i = 0; i < s.checkpoints.size(); ++i) {
        auto const bad = s.checkpointBadFrom.find(s.checkpoints[i].tick);
        if (!findPlaysAll() && s.checkpoints[i].tick <= earliestNeeded &&
            (bad == s.checkpointBadFrom.end() || bad->second > checked))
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

enum class TrialBuild { Ok, Skip, LevelExhausted };

// Ship, wave or swing.
bool flies(Session const& s, size_t index) {
    return index < s.freeFlight.size() && s.freeFlight[index];
}

// How many corrections a trial gets. Steering in ship, wave and swing tries more timings in the first search.
CorrectionEffort correctionEffort(Session const& s) {
    bool const steer = flies(s, s.activeTrial.index);
    CorrectionEffort e;
    if (!s.deepMode) {
        e.first = steer ? 80 : 40;
        e.depth = std::clamp(cfg::integer("adapt-depth"), 1, 6);
        e.wide = steer || s.cbfCheck ? 0 : 160;
        e.parts = s.precise ? 2 : 1;
        return e;
    }
    e.first = steer ? 320 : 160;
    e.depth = e.wideDepth = std::clamp(cfg::integer("deep-adapt-depth"), 1, 8);
    e.reach = e.wideReach = std::clamp(cfg::integer("deep-adapt-frames"), 2, 16);
    e.anyMove = true;
    // Only for the window itself: the other checks of Deep Count compare many windows of the same click.
    if (s.deepJobActive && s.deepCurrent.variant == 5) e.wide = steer ? 320 : 2000;
    e.parts = s.precise ? 4 : 1;
    return e;
}

std::vector<InputEvent> const& baseEvents(Session const& s) {
    return s.trialBase.size() == s.source.events.size() ? s.trialBase : s.source.events;
}

TrialBuild buildTrial(Session& s, Trial const& trial) {
    auto const& events = baseEvents(s);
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
    auto const effort = correctionEffort(s);
    bool const wide = s.adaptStage == CorrectionStage::Wide;
    int const reach = wide ? effort.wideReach : effort.reach;
    int groupEnd = std::numeric_limits<int>::min();
    size_t last = trial.index;
    for (auto& level : s.adaptChain) {
        if (level.index >= events.size()) return TrialBuild::LevelExhausted;
        // In ship, wave and swing a correction steers: the click moves alone, so it can undo the height the moved
        // click changed. A whole tap would keep that difference for the rest of the run.
        bool const steer = level.index < s.freeFlight.size() && s.freeFlight[level.index];
        auto const correction = level.fixed ? std::optional(level.correction)
            : steer ? steerShift(level.rejoin, frameUnits(s), level.attempt, reach)
                    : correctionShift(level.baseShift, frameUnits(s), level.attempt, reach, wide || effort.anyMove,
                          wide ? effort.parts : 1);
        if (!correction) return TrialBuild::LevelExhausted;
        if (steer && !level.fixed && *correction == 0) return TrialBuild::Skip;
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
    int const horizon = lastMove(events, trial.index) ? cfg::lookaheadTicks() : horizonTicks(s, last);
    s.trialEndTick = std::max(s.trialEndTick, std::min(anchor + horizon, s.source.endTick));
    return TrialBuild::Ok;
}

// The current trial is decided: tell the planner and forget the corrections.
void settleTrial(Session& s, bool survived) {
    // A moved click that only survives when the next click is re-timed.
    if (survived && !s.adaptChain.empty() && !s.liveSim && !s.cbfCheck && s.adaptChain.front().index < s.dependent.size())
        s.dependent[s.adaptChain.front().index] = 1;
    if (survived && !s.adaptChain.empty() && !s.liveSim && !s.cbfCheck)
        keepCorrections(s.savedBy[s.activeTrial.index], s.adaptChain, std::numeric_limits<int>::max());
    if (!s.liveSim && !s.deepMode && !s.cbfCheck && !survived) s.trialDeathP2[{s.activeTrial.index, s.activeTrial.shift}] = s.lastDeathP2;
    s.planner.report(survived, survived && s.trialNear);
    s.adaptChain.clear();
    s.adaptTrials = 0;
    ++s.trialsFinished;
}

} // namespace

namespace {

enum class LastCorrection { Died, Skipped, NoneLeft };

// Builds the next try of the hold search if the planner is at such a press. False: the planner goes on.
bool nextHoldTry(Session& s) {
    auto const& events = baseEvents(s);
    int const step = std::max(1, s.stepTicks);
    int const room = cfg::maxShiftTicks() * s.units / step;
    if (!s.hold) {
        int const press = s.planner.measuring();
        if (press < 0 || s.cbfCheck || !usesBestHold(s, static_cast<size_t>(press))) return false;
        size_t const release = partnerOf(events, static_cast<size_t>(press));
        HoldSearch::Limits limits;
        limits.earliest = -s.planner.roomEarly();
        limits.latest = room;
        limits.releaseLatest = std::max(0, (s.source.endTick * s.units - 1 - eventPos(events[release], s.units)) / step);
        limits.hold = (eventPos(events[release], s.units) - eventPos(events[press], s.units) + step - 1) / step;
        limits.holdBy = room;
        limits.frame = frameUnits(s) / step;
        limits.enough = cfg::maxWindowTicks() * s.units / step + 1;
        s.hold = Session::HoldRun{static_cast<size_t>(press), release, HoldSearch(limits), {}};
    }
    auto& hold = *s.hold;
    if (auto const t = hold.search.next()) {
        s.currentTrial = events;
        s.currentTrial[hold.press] = shiftedEvent(events[hold.press], t->press * step, s.units);
        s.currentTrial[hold.release] = shiftedEvent(events[hold.release], (t->press + t->hold) * step, s.units);
        s.trialEndTick = std::min(s.currentTrial[hold.release].tick + cfg::lookaheadTicks(), s.source.endTick);
        s.activeTrial = {hold.press, t->press * step, s.trialEndTick, true};
        s.trialNear = false;
        s.adaptNext = s.adaptAfterIndex = std::string::npos;
        s.adaptAfterTick = s.adaptSteerFrom = std::numeric_limits<int>::max();
        return true;
    }

    auto const w = hold.search.window();
    if (!s.deepMode) {
        // In ship, wave and swing the release has to fit the press.
        if (w.hold != 0 && flies(s, hold.release) && hold.release < s.dependent.size()) s.dependent[hold.release] = 1;
        // Who died just outside the window, where the duals of Deep Count look for it.
        int const press = std::clamp(0, w.low, w.high);
        for (int out : {w.low - 1, w.high + 1}) {
            if (auto const it = hold.deathP2.find({out, w.hold}); it != hold.deathP2.end())
                s.trialDeathP2[{hold.press, (out - press) * step}] = it->second;
        }
    }
    bool const shortCheck = events[hold.release].tick + cfg::lookaheadTicks() > s.source.endTick &&
        s.source.endKind != RunEnd::Completed;
    s.hold.reset();
    s.planner.take(w.low, w.high, shortCheck);
    return false;
}

// The next correction for the current trial, into adaptChain. False: none is left, the moved click dies.
bool nextCorrection(Session& s, LastCorrection last) {
    auto const effort = correctionEffort(s);
    auto& chain = s.adaptChain;
    bool const died = last == LastCorrection::Died;
    // Died only after the next click, which could have saved it.
    bool const later = died && s.adaptAfterIndex != std::string::npos &&
        (s.lastProbeDeathTick >= s.adaptAfterTick || s.lastProbeDeathTick >= s.adaptSteerFrom);
    int const shift = s.activeTrial.shift;
    // Anti-CBF check of the last press of a flight: no click after its release can put right what is left, so half frames
    // are too rough. Its window comes from HoldSearch.
    auto const nextFine = [&] {
        auto const by = s.adaptTrials++ < kFineTrials ? s.fineSearch.next() : std::nullopt;
        if (!by) return false;
        chain = {s.adaptRoot};
        chain.front().correction = shift + *by;
        chain.front().fixed = true;
        return true;
    };
    if (chain.empty()) {
        if (!later) return false;
        // A release that moved along already had the trial's own shift: its next candidate first.
        int const first = s.adaptAfterIndex == partnerOf(s.source.events, s.activeTrial.index) && moveHold() ? 2 : 1;
        s.adaptRoot = {s.adaptAfterIndex, shift, first, s.lastProbeDeathTick, 0, shift};
        s.adaptStage = CorrectionStage::Known;
        s.adaptKnown = 0;
        int const reach = effort.reach * frameUnits(s);
        s.fineSearch.begin(-reach, reach, frameUnits(s), cfg::kRawTicksPerPhysicsFrame);
        if (first == 2) {
            s.fineSearch.next();
            s.fineSearch.report({s.lastProbeDeathTick, s.lastProbeKiller});
        }
    }
    if (s.adaptStage == CorrectionStage::Known) {
        auto const it = s.savedBy.find(s.activeTrial.index);
        if (!s.cbfCheck && it != s.savedBy.end() && s.adaptKnown < it->second.size()) {
            chain = it->second[s.adaptKnown++];
            chain.front().deathTick = s.adaptRoot.deathTick;
            return true;
        }
        if (flies(s, s.adaptRoot.index) && lastMove(s.source.events, s.activeTrial.index)) {
            s.adaptStage = CorrectionStage::Fine;
            s.adaptTrials = 0;
            return nextFine();
        }
        s.adaptStage = CorrectionStage::First;
        s.adaptTrials = 1;
        chain = {s.adaptRoot};
        return true;
    }
    if (s.adaptStage == CorrectionStage::Fine) {
        // A release after the death or before its press changes nothing.
        s.fineSearch.report(died ? FindTry{s.lastProbeDeathTick, s.lastProbeKiller} : FindTry{s.adaptRoot.deathTick, 0});
        return nextFine();
    }
    if (s.adaptStage == CorrectionStage::First) {
        if (!died || s.adaptTrials < effort.first) {
            if (died) ++s.adaptTrials;
            auto const& top = chain.back();
            if (later && static_cast<int>(chain.size()) < effort.depth && top.correction != 0) {
                // The re-timed click worked, the one after it did not: fix that one too.
                chain.push_back({s.adaptAfterIndex, top.correction, 1, s.lastProbeDeathTick, 0, top.correction - top.rejoin});
                return true;
            }
            // Nothing at this depth works with the parent's candidate: the parent's next one.
            if (last == LastCorrection::NoneLeft) chain.pop_back();
            if (!chain.empty()) {
                ++chain.back().attempt;
                return true;
            }
        }
        if (effort.wide <= 0) {
            return false;
        }
        s.adaptStage = CorrectionStage::Wide;
        s.adaptTrials = 0;
        s.wideSearch.clear();
        auto root = s.adaptRoot;
        --root.attempt;
        s.wideSearch.add({root});
        // The release may be fine where it moved to: the click after it.
        size_t const next = s.adaptNext;
        if (next < s.source.events.size() && next != root.index &&
            root.deathTick >= s.source.events[next].tick + std::min(0, shift / s.units))
            s.wideSearch.add({{next, shift, 0, root.deathTick, 0, shift}});
    } else {
        if (died) ++s.adaptTrials;
        if (last == LastCorrection::NoneLeft) s.wideSearch.drop();
        auto const& top = chain.back();
        if (later && static_cast<int>(chain.size()) < effort.wideDepth && top.correction != 0) {
            uint64_t const run = s.trialPath == 0 ? 0
                : (s.trialPath ^ static_cast<uint64_t>(s.lastProbeDeathTick)) * 1099511628211ull ^ s.adaptAfterIndex;
            auto longer = chain;
            longer.push_back({s.adaptAfterIndex, top.correction, 0, s.lastProbeDeathTick, 0, top.correction - top.rejoin});
            s.wideSearch.add(std::move(longer), run);
        }
        if (s.adaptTrials >= effort.wide) {
            return false;
        }
    }
    auto const* next = s.wideSearch.next();
    if (!next) return false;
    chain = *next;
    return true;
}

// Passes the outcome of the current trial on: to the corrections, or to the planner.
void judgeTrial(Session& s) {
    if (s.pendingOutcome == ProbeOutcome::None) return;
    bool const died = s.pendingOutcome == ProbeOutcome::Died;
    if (s.hold) {
        if (died) s.hold->deathP2[*s.hold->search.next()] = s.lastDeathP2;
        s.hold->search.report(!died);
        ++s.trialsFinished;
        s.pendingOutcome = ProbeOutcome::None;
        return;
    }
    bool const correct = died && !s.liveSim && adaptClicks() && s.activeTrial.shift != 0;
    if (!correct || !nextCorrection(s, LastCorrection::Died)) settleTrial(s, !died);
    s.pendingOutcome = ProbeOutcome::None;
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

    s.trialPath = 0;
    s.trialKey = {s.immunePlayer};
    for (size_t i = 0; i < s.currentTrial.size(); ++i) {
        auto const& moved = s.currentTrial[i];
        auto const& original = s.source.events[i];
        if (moved.tick == original.tick && moved.frac == original.frac && moved.cbf == original.cbf) continue;
        s.trialKey.insert(s.trialKey.end(), {static_cast<int>(i), moved.tick, moved.cbf ? 1 : 0,
            static_cast<int>(std::lround(moved.frac * 1e9))});
    }
}

} // namespace

// Settles the outcome of the previous trial and prepares the next one.
namespace {

// Units per raw tick of the anti-CBF check: a hundredth of a frame.
constexpr int kCbfCheckUnits = 50;

// Some levels move hidden objects ahead of the player and stop them with the press. In the middle of a step that comes too
// late, so every click that set off a trigger at once is tried between frames too.
bool beginCbfCheck(Session& s) {
    if (s.deepMode || s.liveSim || s.cbfCheck) return false;
    auto const& events = s.source.events;
    for (size_t k = std::min(s.reacts.size(), events.size()); k-- > static_cast<size_t>(s.planner.currentInput() + 1);) {
        if (s.reacts[k] != 1) continue;
        s.reacts[k] = 2;
        auto const& e = events[k];
        auto const& w = s.planner.results()[k];
        // A click recorded between frames passed there.
        if (!e.down || e.cbf || e.tick % cfg::kRawTicksPerPhysicsFrame != 0 || !overlay::isShown(e, w)) continue;
        s.cbfCheck = Session::CbfCheck{k, std::move(s.planner), s.units, s.stepTicks};
        s.units = kCbfCheckUnits;
        s.stepTicks = 1;
        s.strictTrials = true;
        auto config = plannerConfig(s, s.source.endTick, s.source.endKind);
        config.onlyIndex = static_cast<int>(k);
        config.fixedShifts = antiCbfShifts(w, frameUnits(s));
        s.planner = {};
        s.planner.begin(plannerInputs(events, s.units, &s.freeFlight), config);
        return true;
    }
    return false;
}

void finishCbfCheck(Session& s) {
    auto const& outcomes = s.planner.fixedOutcomes();
    bool const died = !outcomes.empty() && std::all_of(outcomes.begin(), outcomes.end(), [](int o) { return o == 0; });
    auto check = std::move(*s.cbfCheck);
    s.cbfCheck.reset();
    s.units = check.units;
    s.stepTicks = check.stepTicks;
    s.strictTrials = false;
    s.planner = std::move(check.planner);
    if (died) s.antiCbf[check.index] = 1;
}

} // namespace

// The baseline replay presses now, and the press toggled or spawned a group.
void noteReaction() {
    auto& s = Session::get();
    if (!s.injecting || s.stage != Stage::BaselineReplay || s.deepMode || s.replayCursor == 0) return;
    s.reacts.resize(s.source.events.size(), 0);
    if (s.replayCursor <= s.reacts.size()) s.reacts[s.replayCursor - 1] = 1;
}

// The next run of the count. False: everything is counted.
static bool nextTrial(Session& s) {
    while (true) {
        if (nextHoldTry(s)) {
            noteMoves(s);
            if (!takeKnownRun(s)) return true;
            judgeTrial(s);
            continue;
        }
        auto const trial = s.planner.next();
        if (!trial && s.cbfCheck) {
            finishCbfCheck(s);
            continue;
        }
        if (beginCbfCheck(s)) continue;
        if (!trial) {
            if (!s.liveSim && s.deepMode && beginNextDeepJob(s)) continue;
            return false;
        }
        auto const built = buildTrial(s, *trial);
        if (built == TrialBuild::Ok) {
            noteMoves(s);
            if (!takeKnownRun(s)) return true;
            judgeTrial(s);
            continue;
        }
        if (!s.adaptChain.empty() &&
            nextCorrection(s, built == TrialBuild::Skip ? LastCorrection::Skipped : LastCorrection::NoneLeft)) continue;
        // No correction saves this trial.
        s.adaptChain.clear();
        settleTrial(s, false);
    }
}

void advanceProbing(PlayLayer* play, Session& s) {
    if (s.verifyingCheckpoint && s.pendingOutcome == ProbeOutcome::Survived && !s.checkpoints.empty()) {
        // The checkpoint reproduced the baseline up to the end of the control run.
        int& good = s.checkpointGoodUntil[s.checkpoints.back().tick];
        good = std::max(good, s.trialEndTick);
        s.pendingOutcome = ProbeOutcome::None;
        bool const drawn = std::exchange(s.checkingVisuals, false);
        bool const allBlocks = std::exchange(s.checkingBlocks, false);
        if (drawn || allBlocks) {
            // Only what was skipped made it fail: this level is counted with it.
            s.knownRuns.clear();
            s.merge.runs.clear();
            s.merge.nearly.clear();
        }
        if (drawn) log::warn("Counting draws the level again: a checkpoint works only with it");
        if (allBlocks) {
            s.nearBlocksOnly = false;
            log::warn("Area triggers move all blocks again: a checkpoint works only with them");
        }
    }
    if (s.verifyingCheckpoint) s.pendingOutcome = ProbeOutcome::None;
    s.verifyingCheckpoint = false;
    bool const fit = s.source.fitClicks;
    bool const find = fit || findingWindow();
    if (fit) {
        judgeFitTrial(s);
    } else if (find) {
        judgeFindTrial(s);
    } else {
        if (s.pendingOutcome != ProbeOutcome::None && !s.liveSim) keepRunOutcome(s);
        judgeTrial(s);
    }
    if (!(fit ? nextFitTrial(s) : find ? nextFindTrial(s) : nextTrial(s))) {
        s.stage = Stage::Complete;
        return;
    }
    if (find) {
        noteMoves(s);
        // Back on the path of a run that dies: it has to show how far it gets.
        s.trialConvergeAfter = std::numeric_limits<int>::max();
        // A click made after the hazard: the icon can touch it before anything was moved.
        if (fit) s.trialEarliestMove = std::min(s.trialEarliestMove, fitHazard());
    }

    // Noclip run: until the next hazard the recorded attempt touched, a moved click must not touch one either.
    s.trialHitLimit = std::numeric_limits<int>::max();
    {
        int const earliest = s.trialEarliestMove;
        s.trialHitFrom = earliest;
        s.trialVerifyUntil = earliest + std::min(0, s.activeOffset());
        auto const it = std::lower_bound(s.source.hits.begin(), s.source.hits.end(), earliest);
        if (it != s.source.hits.end() && !find) s.trialHitLimit = *it;
    }
    std::erase_if(s.currentTrial, [](InputEvent const& e) { return e.tick == kLeftOutTick; });
    sortByTick(s.currentTrial);
    if (!s.liveSim && !find) prepareMerging(s);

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
        int const needed = checkedTo(s);
        auto const good = s.checkpointGoodUntil.find(checkpoint);
        if (good == s.checkpointGoodUntil.end() || good->second < needed) {
            s.verifyingCheckpoint = true;
            s.currentTrial = s.source.events;
            sortByTick(s.currentTrial);
            s.trialEndTick = std::min({s.source.endTick, needed + kControlExtraTicks, static_cast<int>(s.baselineTrace.size()) - 1});
            s.trialVerifyUntil = s.trialEndTick;
            s.trialHitFrom = std::numeric_limits<int>::max();
            s.trialHitLimit = std::numeric_limits<int>::max();
            s.trialConvergeAfter = std::numeric_limits<int>::max();
        }
    }
    s.trialEnded.reset();
    if (!s.verifyingCheckpoint && !s.adaptChain.empty()) ++s.correctionRuns;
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
        if (s.source.fitClicks) fitReplayStarts(s);
        // A new baseline run records a new reference trace and its own corrections.
        s.baselineTrace.clear();
        s.baselineDivergeTick = -1;
        s.slippedInputs = 0;
        s.lastSlipCursor = 0;
        s.source.fixes.clear();
        s.fixRun = 0;
        s.fixRunLastTick = -100;
        s.fixesGaveUp = false;
        s.fixLargest = 0.f;
        s.merge.baseline.clear();
        s.merge.baselineEvents.clear();
        s.merge.events = 0;
    }

    pressHeldInputs(play, s);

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

    if (deep && s.resultsEdited > 0)
        return "This run was changed in the run editor. Press Recount in Saved Runs first.";

    if (auto const error = runStartError(play, run.startX); !error.empty()) return error;
    if (s.levelLook == LevelLook::Usual && !s.countInUsual && worthLeavingOut(play)) {
        countReopened(play, LevelLook::Bare, std::move(run), deep);
        return {};
    }
    if (run.seeds.empty()) warnAboutRandomTriggers(play);
    warnAboutTps(run.tps);

    sortByTick(run.events);
    if (run.endTick <= 0) run.endTick = run.events.back().tick + cfg::lookaheadTicks();
    if (deep) s.resume.reset();
    else if (!findingWindow()) beginFit(run);

    s.resetProbeState();
    resetBorderSearch();
    s.layoutOff = false;
    s.layoutLeftAt = -1;
    s.source = std::move(run);
    s.baseOffset = 0;
    // Deep Count and Make Hitborders go on in the units of the results they add to.
    if (!deep) {
        configureUnits(s);
        s.reacts.clear();
    }
    warnAboutCbf();
    s.recording.clear();
    s.recordingHits.clear();
    s.recordingRespawns.clear();
    s.recordHeld.clear();
    s.recordingDeathTick = -1;
    s.deepMode = deep;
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
    if (auto const error = runStartError(play, s.source.startX); !error.empty()) {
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
    if (!play || s.stage != Stage::Probing || s.deepMode || s.liveSim || s.borderMode || findingWindow() || s.source.fitClicks || s.levelKey.empty())
        return;
    auto const& planner = s.countPlanner();
    int const index = planner.currentInput();
    size_t const total = s.source.events.size();
    if (index < 0 || static_cast<size_t>(index) + 1 >= total || planner.results().size() != total) return;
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
    for (auto const& w : planner.results()) {
        windows.push(std::vector<matjson::Value>{w.earlyTicks, w.lateTicks, w.stepTicks, w.unitsPerTick, w.earlyCapped,
            w.lateCapped, w.valid, w.exceeded, w.earlyIslandFrom, w.earlyIslandTo, w.lateIslandFrom, w.lateIslandTo, w.shortCheck});
    }
    json["measured"] = std::move(windows);
    std::vector<matjson::Value> early, dependent;
    for (char c : planner.earlyAtPress()) early.push_back(static_cast<int>(c));
    for (size_t k = static_cast<size_t>(index) + 1; k < s.dependent.size(); ++k) {
        if (s.dependent[k]) dependent.push_back(static_cast<int>(k));
    }
    json["earlyAtPress"] = early;
    json["measuredDependent"] = dependent;
    json["resumeIndex"] = index;
    json["signature"] = planner.signature();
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
