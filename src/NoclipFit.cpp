// Count Windows for a noclip run: where the icon touched something, the clicks before it are moved to the closest timing
// that gets past (which ones: NoclipFit.hpp). Then the run is counted like any other.

#include "App.hpp"
#include "NoclipFit.hpp"

#include <set>

namespace tc {

namespace {

constexpr int kSameTouch = 24;    // raw ticks: touches this close to each other are one hazard
constexpr int kReplayedTicks = 4;   // the replay touches a hazard this close to the recorded tick

struct Fit {
    RunFit<InputEvent> run;
    std::set<int> touched;   // raw ticks where the recorded attempt touched something
    std::set<int> left;      // hazards nothing gets past: noclip has to help there
    std::set<int> seen;      // those of them the current replay touched
    // Where the current replay touched something, -1: nowhere. Its run is cut there, this is how it really ends.
    int hazard = -1;
    bool noclip = false;
    int endTick = 0;
    RunEnd endKind = RunEnd::Death;
    std::string summary;
};
Fit g_fit;

bool closeTo(std::set<int> const& ticks, int tick, int by) {
    auto const it = ticks.lower_bound(tick - by);
    return it != ticks.end() && *it <= tick + by;
}

} // namespace

// A count starts. A run that touched something with noclip gets its clicks moved first.
void beginFit(RunRecord& run) {
    // Going on with it in another look of the level.
    if (run.fitClicks) return;
    g_fit = {};
    if (run.hits.empty()) return;
    g_fit.touched.insert(run.hits.begin(), run.hits.end());
    run.hits.clear();
    run.fitClicks = true;
    bool const between = run.cbfSteps || std::any_of(run.events.begin(), run.events.end(), [](InputEvent const& e) { return e.cbf; });
    g_fit.run.begin(run.events, !between);
}

// A new replay of the run: as long as the attempt was.
void fitReplayStarts(Session& s) {
    g_fit.seen.clear();
    if (std::exchange(g_fit.hazard, -1) < 0) return;
    s.source.endTick = g_fit.endTick;
    s.source.endKind = g_fit.endKind;
}

// The replay touched something. True: the clicks before it have to move, so the replay ends here.
bool fitStopsReplay(Session& s, int tick, bool noclip) {
    if (!s.source.fitClicks || tick >= s.source.endTick - kReplayedTicks) return false;
    if (closeTo(g_fit.left, tick, kSameTouch)) {
        g_fit.left.insert(tick);
        g_fit.seen.insert(tick);
        return false;
    }
    // Still on the recorded path, and the attempt touched nothing here: the replay itself is off.
    if (traceAt(s.source.trace, tick) && !closeTo(g_fit.touched, tick, kReplayedTicks)) return false;
    g_fit.hazard = tick;
    g_fit.noclip = noclip;
    g_fit.endTick = s.source.endTick;
    g_fit.endKind = s.source.endKind;
    s.source.endTick = tick - 1;
    s.source.endKind = RunEnd::Death;
    s.replayDiedAtEnd = true;
    return true;
}

// The replay is over. False: it got through, and the run can be counted.
bool beginFitTrials(Session& s) {
    auto& f = g_fit;
    if (f.hazard >= 0) {
        s.units = kFitFrame / cfg::kRawTicksPerPhysicsFrame;
        s.stepTicks = 1;
        s.precise = true;
        f.run.failed(f.hazard, f.endTick);
        return true;
    }
    s.source.fitClicks = false;
    s.source.hits.assign(f.seen.begin(), f.seen.end());
    configureUnits(s);
    if (f.run.places() > 0) {
        f.summary = fmt::format("\nPlayed with noclip: the clicks were moved at {} place{}, by up to {} frames, to where the icon gets "
            "through.", f.run.places(), f.run.places() == 1 ? "" : "s", rowNumber(f.run.longest()));
    }
    int hazards = 0;
    int last = std::numeric_limits<int>::min() / 2;
    for (int tick : f.seen) {
        if (tick - last > kSameTouch) ++hazards;
        last = tick;
    }
    if (hazards > 0) f.summary += fmt::format("\nAt {} place{} no timing gets through: noclip was needed there.", hazards, hazards == 1 ? "" : "s");
    return false;
}

// The next move to try. False: done with this hazard.
bool nextFitTrial(Session& s) {
    auto const move = g_fit.run.next();
    if (!move) return false;
    s.activeTrial = {move->click, move->by};
    s.trialEndTick = g_fit.run.goal(g_fit.endTick);
    s.lastProbeKiller = 0;
    s.currentTrial = s.source.events;
    applyMove(s.currentTrial, *move);
    for (size_t i : {move->click, move->release}) {
        if (i != kNoInput) s.currentTrial[i].moved = move->by != 0;
    }
    return true;
}

void judgeFitTrial(Session& s) {
    if (s.pendingOutcome == ProbeOutcome::None) return;
    bool const died = s.pendingOutcome == ProbeOutcome::Died;
    g_fit.run.report({died ? s.lastProbeDeathTick : s.trialEndTick, died ? s.lastProbeKiller : 0});
    ++s.trialsFinished;
    s.pendingOutcome = ProbeOutcome::None;
}

// All moves for this hazard were tried: the run is played again with the best one.
void finishFit(PlayLayer* play) {
    auto& s = Session::get();
    auto& f = g_fit;
    int const hazard = f.hazard;
    if (!f.run.settle()) {
        if (!f.noclip) {
            float const x = s.baselineTrace.empty() ? 0.f : s.baselineTrace.back().p1.x;
            float const percent = play->m_levelLength > 0.f ? std::clamp(100.f * x / play->m_levelLength, 0.f, 100.f) : 0.f;
            s.source.fitClicks = false;
            s.failureTip = "Turn noclip on and count again";
            abortAnalysis(fmt::format("This attempt was played with noclip. At <cy>{:.2f}%</c> no timing of the clicks around it gets "
                "the icon through, up to 30 frames earlier or later.\nTurn noclip on and count again: this place is left out then.", percent),
                fmt::format("Noclip run: nothing gets past raw tick {}, {} places before it were passed.", hazard, f.run.places()));
            return;
        }
        f.left.insert(f.run.hazard());
    }

    fitReplayStarts(s);   // the whole run again
    auto run = std::move(s.source);
    run.events = f.run.events();
    if (f.run.changedFrom() != INT_MAX) {
        // From here on it goes another way than the attempt. Its clicks get their places from the replay.
        run.fromMacro = true;
        run.trace.resize(std::min(run.trace.size(), static_cast<size_t>(std::max(0, f.run.changedFrom()))));
    }
    auto const tries = s.trialsFinished;
    auto const alignment = s.alignmentIndex;
    s.resetProbeState();
    s.trialsFinished = tries;
    s.alignmentIndex = alignment;
    s.baselineFinal = true;
    s.source = std::move(run);
    s.sourceTrace = s.source.trace;
    s.stage = Stage::BaselineReplay;
    s.startFromBeginning = true;
    play->removeAllCheckpoints();
}

// Raw tick of the hazard the clicks are moved for.
int fitHazard() {
    return g_fit.hazard;
}

// Where the search is, for the counting screen.
double fitProgress() {
    return static_cast<double>(g_fit.hazard) / std::max(1, g_fit.endTick);
}

std::string fitStatus() {
    size_t const places = g_fit.run.places();
    return places == 0 ? "Moving a click past an obstacle" : fmt::format("Moving a click past an obstacle, {} done", places);
}

// What was moved, for the end of the count. Empty for a run without noclip.
std::string const& fitSummary() {
    return g_fit.summary;
}

std::string takeFitSummary() {
    return std::exchange(g_fit.summary, {});
}

} // namespace tc
