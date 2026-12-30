// Find in the run editor: opens the level, tries one click at other timings (WindowFinder.hpp) and comes back with the click
// in the middle of its window.

#include "App.hpp"
#include "RunEdit.hpp"
#include "WindowFinder.hpp"

#include <memory>

namespace tc {

namespace {

constexpr int kFindFrames = 30;   // to both sides of the click
constexpr int kUnits = 1000;      // of a frame, as exact as the run editor
constexpr float kNearX = 240.f;   // a run that gets only this much further may still die on the same obstacle

struct Find {
    EditRequest request;
    WindowFinder finder;
    bool started = false;
    size_t release = std::string::npos;   // moves along with the click until one is found that passes
    // Then the click moves alone, from `centre` on. In the air a release works only on whole steps: moved along, it jumps
    // to the step before and cuts the window off.
    bool alone = false;
    bool ownLives = false;                // the click of the player passes everything
    int centre = 0;
    std::optional<WindowFinder::Window> together;   // what was found with both moved
    int low = 0;
    int limit = 0;                        // raw tick: a try that gets here lived
    uintptr_t killer = 0;                 // of the current try
    float endX = 0.f;                     // where it died
    float ownEndX = 0.f;                  // where the click of the player ends

    // Once found: the run is played from its start with the click there.
    std::optional<WindowFinder::Window> window;
    int shift = 0;
    bool checked = false;
    FindTry check;
    bool died = false;
    bool beaten = false;   // it reached the end of the level
    std::vector<TraceState> trace;

    FindRequest& asked() { return *request.find; }
};
std::unique_ptr<Find> g_find;

int unitsOf(InputEvent const& e) {
    return static_cast<int>(std::llround(runedit::stepOf(e) * kUnits));
}

// "12.34%", empty when the end of the level is not known.
std::string percentAt(PlayLayer* play, float x) {
    if (!play || play->m_levelLength <= 0.f || x <= 0.f) return {};
    return fmt::format("{:.2f}%", std::clamp(100.f * x / play->m_levelLength, 0.f, 100.f));
}

std::string framesText(int units) {
    return rowNumber(units / static_cast<double>(kUnits));
}

// What the search found, for the player.
std::string describe(PlayLayer* play, Find& f) {
    auto const died = percentAt(play, f.ownEndX);
    if (!f.window) {
        return fmt::format("No timing from {} frames before your click to {} after it gets further{}.\n"
            "The window is narrower than 0.001 frames, or the click cannot be passed like this. Check the clicks before it and "
            "how long it is held.", framesText(-f.finder.low()), framesText(f.finder.high()),
            died.empty() ? "" : " than " + died);
    }
    auto const& w = *f.window;
    auto const& window = f.asked().window;
    auto text = fmt::format("Window: <cg>{}{} frames</c> ({:.3f} ms)\n", window.capped() ? "at least " : "",
        rowNumber(cfg::frames(window)), 1000.0 * (w.high - w.low + 1) / kUnits / cfg::tps());
    auto const reached = f.beaten ? std::string("the end of the level") : percentAt(play, f.endX);
    if (w.own) {
        text += "Your click is in it already, no other timing gets further.\n";
        if (!reached.empty()) text += fmt::format("The icon gets to {}.", reached);
    } else {
        text += fmt::format("Your click was <cy>{} frames {}</c>. Now it is in the middle of the window.\n",
            framesText(std::abs(f.shift)), f.shift > 0 ? "early" : "late");
        if (!reached.empty() && !died.empty()) text += fmt::format("The icon gets to {}, with your click it died at {}.", reached, died);
    }
    // The first whole frame from the start of the window on.
    int const base = unitsOf(f.asked().run.run.events[f.asked().click]);
    int const from = base + w.low;
    if ((from + kUnits - 1) / kUnits * kUnits > base + w.high) text += "\nOnly with Click Between Frames: no whole frame is in it.";
    if (f.died && (w.own || f.endX - f.ownEndX < kNearX))
        text += "\nIf it still dies on the obstacle of this click, the click cannot be passed like this.";
    // Only the way up to there was checked.
    if (f.died) text += "\n<cy>Not final</c>: find the clicks after it, then this one again. The window can get smaller.";
    if (f.check.reach < w.level) text += "\n<cr>Played from the start of the run it died earlier</c>, so the window may be wrong.";
    return text;
}

} // namespace

// The run editor was closed for it: the level opens.
void findWindow(EditRequest request) {
    auto level = request.level;
    g_find = std::make_unique<Find>();
    g_find->request = std::move(request);
    onceSceneIsBack(level);
}

bool findingWindow() {
    return g_find && g_find->started;
}

// The input the search is about, as an index of the run.
size_t clickToFind() {
    return g_find->asked().click;
}

// The level is open.
void startPendingFind(PlayLayer* play) {
    if (!g_find || g_find->started || CCDirector::sharedDirector()->getRunningScene() != play->getParent()) return;
    auto& s = Session::get();
    if (g_find->request.key != s.levelKey) {
        g_find.reset();
        return;
    }
    if (s.drivesInput()) return;
    auto& f = *g_find;
    f.started = true;
    RunRecord run = f.asked().run.run;
    int const tick = run.events[f.asked().click].tick;
    f.limit = tick + kFindFrames * cfg::kRawTicksPerPhysicsFrame + 2 * cfg::rawTps();
    if (f.asked().run.edited == 2 || run.openEnd) {
        // Nobody knows where it ends.
        run.fromMacro = true;
        run.openEnd = true;
        run.endKind = RunEnd::Completed;
        run.endTick = f.limit;
    } else if (run.endTick > f.limit) {
        run.endTick = f.limit;
        run.endKind = RunEnd::Paused;
    }
    // Played with noclip: what the click touched is the end of the run.
    if (auto const hit = std::lower_bound(run.hits.begin(), run.hits.end(), tick); hit != run.hits.end()) {
        run.endTick = std::min(run.endTick, *hit - 1);
        run.endKind = RunEnd::Death;
        run.hits.erase(hit, run.hits.end());
    }
    if (auto const error = beginCount(play, std::move(run)); !error.empty()) leaveFind(play, error);
}

// The replay followed the run: how far the click can move, at most up to the inputs of its button around it.
void beginFindTrials(Session& s) {
    auto& f = *g_find;
    auto const& events = s.source.events;
    size_t const click = f.asked().click;
    s.units = kUnits / cfg::kRawTicksPerPhysicsFrame;
    s.stepTicks = 1;
    s.precise = true;
    f.release = events[click].down && f.asked().withRelease ? partnerOf(events, click) : std::string::npos;
    size_t const last = f.release != std::string::npos ? f.release : click;
    auto same = [&](size_t i) { return events[i].button == events[click].button && events[i].player1 == events[click].player1; };
    int low = std::max(-kFindFrames * kUnits, -unitsOf(events[click]));
    int high = kFindFrames * kUnits;
    for (size_t i = 0; i < click; ++i) {
        if (same(i)) low = std::max(low, unitsOf(events[i]) + 1 - unitsOf(events[click]));
    }
    for (size_t i = last + 1; i < events.size(); ++i) {
        if (!same(i)) continue;
        high = std::min(high, unitsOf(events[i]) - 1 - unitsOf(events[last]));
        break;
    }
    f.low = low;
    f.finder.begin(low, high, kUnits, cfg::kRawTicksPerPhysicsFrame);
}

namespace {

void searchAlone(Find& f, std::vector<InputEvent> const& events, int centre) {
    int const hold = unitsOf(events[f.release]) - unitsOf(events[f.asked().click]);
    f.alone = true;
    f.centre = centre;
    f.finder.begin(f.low - centre, std::min(kFindFrames * kUnits - centre, hold - 1), kUnits, cfg::kRawTicksPerPhysicsFrame, true);
}

} // namespace

// The next timing to try, then the found one from the start of the run. False: done.
bool nextFindTrial(Session& s) {
    auto& f = *g_find;
    if (!f.window) {
        auto next = f.finder.next();
        if (f.release != std::string::npos && !f.alone && (!next || f.ownLives)) {
            f.together = f.finder.found();
            if (!f.together && !f.ownLives) return false;
            searchAlone(f, s.source.events, f.ownLives || f.together->own ? 0 : f.together->middle());
            next = f.finder.next();
        }
        if (next) {
            f.shift = f.centre + *next;
        } else {
            f.window = f.finder.found();
            if (f.window) {
                f.window->low += f.centre;
                f.window->high += f.centre;
                f.window->own = f.window->own && f.centre == 0;
            } else {
                f.window = f.together;
            }
            if (!f.window) return false;
            f.shift = f.window->own ? 0 : f.window->middle();
        }
    } else if (f.checked) {
        return false;
    }
    f.killer = 0;
    f.endX = 0.f;
    f.trace.clear();
    size_t const click = f.asked().click;
    s.activeTrial = {click, f.shift};
    s.trialEndTick = f.window ? f.limit + 8 * cfg::rawTps() : f.limit;
    s.currentTrial = s.source.events;
    auto const move = [&](size_t i, int by) {
        runedit::setStep(s.currentTrial[i], (unitsOf(s.source.events[i]) + by) / static_cast<double>(kUnits));
        s.currentTrial[i].moved = by != 0;
    };
    move(click, f.shift);
    if (f.release != std::string::npos) move(f.release, f.alone ? f.centre : f.shift);
    return true;
}

// The found click is played from the start of the run.
bool findPlaysAll() {
    return findingWindow() && g_find->window.has_value();
}

void judgeFindTrial(Session& s) {
    if (s.pendingOutcome == ProbeOutcome::None) return;
    auto& f = *g_find;
    bool const died = s.pendingOutcome == ProbeOutcome::Died;
    FindTry const end{died ? s.lastProbeDeathTick : s.trialEndTick, died ? f.killer : 0};
    if (f.window) {
        f.checked = true;
        f.check = end;
        f.died = died;
        f.beaten = !died && PlayLayer::get()->m_levelEndAnimationStarted;
    } else {
        if (f.shift == 0 && f.centre == 0) {
            f.ownEndX = f.endX;
            f.ownLives = !died;
        }
        f.finder.report(end);
    }
    ++s.trialsFinished;
    s.pendingOutcome = ProbeOutcome::None;
}

void noteFindDeath(PlayerObject* player, GameObject* object) {
    if (!findingWindow() || !player) return;
    g_find->killer = reinterpret_cast<uintptr_t>(object);
    g_find->endX = player->getPositionX();
}

void noteFindStep(PlayLayer* play, int tick) {
    if (findPlaysAll()) tracePlayer(play, g_find->trace, tick);
}

double findProgress() {
    auto const& f = *g_find;
    if (f.window) return 1.0;
    double const part = f.finder.progress();
    return f.release == std::string::npos ? part : f.alone ? 0.5 + 0.5 * part : 0.5 * part;
}

void finishFind(PlayLayer* play) {
    auto& f = *g_find;
    auto& asked = f.asked();
    if (f.window) {
        auto const& w = *f.window;
        asked.found = true;
        asked.by = f.shift / static_cast<double>(kUnits);
        asked.releaseBy = f.centre / static_cast<double>(kUnits);
        asked.window = {};
        asked.window.valid = true;
        asked.window.unitsPerTick = kUnits / cfg::kRawTicksPerPhysicsFrame;
        asked.window.stepTicks = 1;
        asked.window.earlyTicks = f.shift - w.low;
        asked.window.lateTicks = w.high - f.shift;
        asked.window.earlyCapped = w.low == -kFindFrames * kUnits;
        asked.window.lateCapped = w.high == kFindFrames * kUnits;
        asked.endTick = f.died ? f.check.reach - 1 : static_cast<int>(f.trace.size()) - 1;
        if (!f.died && !f.trace.empty()) f.endX = f.trace.back().p1.x;
        // The last steps are sampled while the icon dies.
        if (f.died) f.trace.resize(std::min(f.trace.size(), static_cast<size_t>(std::max(0, f.check.reach))));
        asked.path1 = pathOfTrace(f.trace, false);
        asked.path2 = pathOfTrace(f.trace, true);
    }
    leaveFind(play, describe(play, f));
}

// Out of the level and back to the run editor, which shows `note`.
void leaveFind(PlayLayer* play, std::string note) {
    auto find = std::exchange(g_find, nullptr);
    if (!find) return;
    find->asked().note = std::move(note);
    auto& s = Session::get();
    s.stage = Stage::Idle;
    s.nextCountQueued = true;   // the counting screen stays until the level is left
    endAnalysisEnvironment(play);
    s.stage = Stage::Idle;
    leaveLevelThen(play, [request = std::move(find->request)] { openRunEditor(request); });
}

// The player left the level himself.
void findLeft() {
    if (!findingWindow()) return;
    auto find = std::exchange(g_find, nullptr);
    onceSceneIsBack(nullptr, [request = std::move(find->request)] { openRunEditor(request); });
}

} // namespace tc
