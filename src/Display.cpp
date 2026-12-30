// Results in the level: markers passed, the counter, marks, notes and L*.

#include "App.hpp"

namespace tc {

namespace {

// A marker is announced with a ding only if the player has just reached it (raw ticks).
constexpr int kDingMaxLagTicks = 8;

} // namespace

// Shows the markers of the inputs the player has just reached, announces them with the ding.
void revealPassedInputs(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.hasResults || s.isAnalyzing() || s.resultsKey != s.levelKey) return;
    if (liveMode() || !play->m_player1) return;
    // In attempts only when asked: a death still shows the click that caused it (explainDeath).
    if (s.stage != Stage::Replay && !s.training.active && !cfg::flag("show-in-attempts")) return;
    // In your own attempts only from where the run began: from another Start Pos the ticks mean other places.
    if (s.stage != Stage::Replay && !startMismatch(play, s.source.startX).empty()) return;

    int const tick = currentTick(play);
    bool changed = false;
    auto const& events = s.source.events;
    while (s.displayCursor < events.size() && s.displayCursor < s.windows.size()) {
        size_t const index = s.displayCursor;
        auto const& event = events[index];
        int const target = injectTick(s, event);
        if (target > tick) break;
        // A dead player reaches nothing new (the respawn recounts).
        if (play->m_player1->m_isDead && target > s.displaySilentUntil) break;

        auto const& result = s.windows[index];
        ++s.displayCursor;
        bool const silent = target <= s.displaySilentUntil || s.trainingFastForward();
        // The replay of the hitborders counts and dings, and shows the rings only when asked.
        bool const rings = !s.borderReplay || cfg::flag("hitborders-rings");
        if (!silent && rings && cfg::flag("show-notes")) overlay::showNote(play, clickNote(s, index));
        if (!overlay::isShown(event, result)) {
            // The last click of the level ends the attempt even when it is not shown.
            if (index < s.lstar.size() && !std::isnan(s.lstar[index])) {
                s.lastShownLStar = s.lstar[index];
                changed = true;
            }
            continue;
        }

        double const frames = shownWindow(s, index);
        bool const ranged = index < s.deep.size() && s.deep[index].ranged();
        bool const capped = result.capped() && !ranged;
        if (rings) {
            overlay::showMarkerText(play, markerEvent(s, index), frames, capped,
                cfg::windowLabel(frames, cfg::digits(result), capped) + resultMarks(s, index));
        }
        size_t const bucket = overlay::bucketOf(frames);
        ++s.visibleCounts[bucket];
        s.lastShownMs = windowMs(frames, cfg::windowFps());
        if (index < s.lstar.size() && !std::isnan(s.lstar[index])) s.lastShownLStar = s.lstar[index];
        if (!silent) {
            overlay::pulseBucket(bucket);
            overlay::flashLastClick();
            if (tick - target <= kDingMaxLagTicks) overlay::playDing(frames);
        }
        changed = true;
    }
    if (changed) overlay::updateCounterLabels();
}

namespace {

// "1 frame", "2.5 frames", below one frame as exact as it is known: "0.04 frames"
std::string framesText(double frames) {
    auto const number = rowNumber(frames < 1.0 ? std::max(frames, 0.001) : std::round(frames * 10.0) / 10.0);
    return number + (number == "1" ? " frame" : " frames");
}

// Raw tick of an input with the part of the step it was made at.
double exactTick(InputEvent const& event) {
    return event.tick + (event.cbf ? event.frac * cfg::kRawTicksPerPhysicsFrame : 0.0);
}

} // namespace

// A death in an attempt: the newest counted click or release the player made outside its window, or did not make.
void explainDeath(PlayLayer* play, int deathTick) {
    auto& s = Session::get();
    if (!s.hasResults || s.resultsKey != s.levelKey || liveMode() || !play) return;
    if (!startMismatch(play, s.source.startX).empty()) return;
    auto const& events = s.source.events;
    double const framesPerTick = static_cast<double>(cfg::windowFps()) / cfg::rawTps();
    int checked = 0;
    for (size_t k = std::min(events.size(), s.windows.size()); k-- > 0 && checked < 3;) {
        auto const& event = events[k];
        auto const& result = s.windows[k];
        if (!result.valid || !overlay::isShown(event, result)) continue;
        double const units = std::max(1, result.unitsPerTick);
        double const early = result.earlyTicks / units;
        double const late = result.lateTicks / units;
        double const step = result.stepTicks / units;
        double const at = exactTick(event);
        if (at - early > deathTick) continue;
        ++checked;

        // The player's input of the same kind closest to it.
        double const reach = early + late + cfg::lookaheadTicks();
        InputEvent const* made = nullptr;
        for (auto const& p : s.attemptInputs) {
            if (p.down != event.down || p.button != event.button || p.player1 != event.player1) continue;
            double const away = std::abs(exactTick(p) - at);
            if (away <= reach && (!made || away < std::abs(exactTick(*made) - at))) made = &p;
        }
        int const number = static_cast<int>(std::count_if(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(k) + 1,
            [](InputEvent const& e) { return e.down; }));
        std::string text = fmt::format("{} {}: ", event.down ? "Click" : "Release", number);
        if (!made) {
            // Still inside its window when the player died: another click caused it.
            if (deathTick < at + late + step) continue;
            text += event.down ? "not pressed" : "not released";
        } else {
            // Every tested position stands for one step.
            double const off = exactTick(*made) - at;
            if (off < -early - 1e-6) text += framesText((-off - early) * framesPerTick) + " early";
            else if (off >= late + step - 1e-6) text += framesText((off - late) * framesPerTick) + " late";
            else continue;
        }
        double const frames = shownWindow(s, k);
        bool const ranged = k < s.deep.size() && s.deep[k].ranged();
        bool const capped = result.capped() && !ranged;
        overlay::showMarkerText(play, markerEvent(s, k), frames, capped,
            cfg::windowLabel(frames, cfg::digits(result), capped) + resultMarks(s, k));
        overlay::showNote(play, {text});
        return;
    }
}

// The replay is watched like a video: no progress bar and no FPS, the percentage in the middle at the top.
void replayScreen(PlayLayer* play, bool on) {
    static bool active = false;
    static bool barShown = false, percentShown = false, stats = false;
    static cocos2d::CCPoint percentAt;
    static std::string percentText;
    auto* director = cocos2d::CCDirector::sharedDirector();
    if (!play || !play->m_percentageLabel || !play->m_progressBar) {
        active = false;
        return;
    }
    if (on && !active) {
        active = true;
        barShown = play->m_progressBar->isVisible();
        percentShown = play->m_percentageLabel->isVisible();
        percentAt = play->m_percentageLabel->getPosition();
        percentText = play->m_percentageLabel->getString();
        stats = director->isDisplayStats();
    }
    if (!active) return;
    if (!on) {
        active = false;
        play->m_progressBar->setVisible(barShown);
        play->m_percentageLabel->setVisible(percentShown);
        play->m_percentageLabel->setPosition(percentAt);
        if (!percentShown) play->m_percentageLabel->setString(percentText.c_str());
        director->setDisplayStats(stats);
        return;
    }
    play->m_progressBar->setVisible(false);
    play->m_percentageLabel->setVisible(true);
    play->m_percentageLabel->setPositionX(director->getWinSize().width / 2.f);
    // GD does not update a label it hides.
    if (!percentShown) play->m_percentageLabel->setString(fmt::format("{:.2f}%", play->getCurrentPercent()).c_str());
    director->setDisplayStats(false);
}

void resetDisplay(PlayLayer* play) {
    Session::get().resetDisplay();
    overlay::clearMarkers(play);
    overlay::updateCounterLabels();
}

// Swift level of every input (see swiftLevels) with the configured gap.
std::vector<int> swiftLevelsOf(std::vector<InputEvent> const& events) {
    std::vector<SwiftInput> inputs;
    inputs.reserve(events.size());
    for (auto const& e : events)
        inputs.push_back({eventPos(e, 100), e.down, e.button * 2 + (e.player1 ? 0 : 1)});
    int const gap = cfg::integer("swift-frames") * cfg::kRawTicksPerPhysicsFrame * 100;
    return swiftLevels(inputs, gap);
}

// Swift level of the newest input of a list (Live Counter: only the past is known).
int swiftLevelAt(std::vector<InputEvent> const& events, size_t index) {
    if (index >= events.size()) return 0;
    size_t const from = index > 16 ? index - 16 : 0;
    std::vector<InputEvent> slice(events.begin() + static_cast<std::ptrdiff_t>(from),
        events.begin() + static_cast<std::ptrdiff_t>(index) + 1);
    auto const levels = swiftLevelsOf(slice);
    return levels.empty() ? 0 : levels.back();
}

bool showSymbols() {
    return cfg::flag("show-symbols");
}

namespace {

// Bucket scheme of the counter: what Live Counter measures, else the results.
bool wantedHudPrecise() {
    auto const& s = Session::get();
    if (liveMode()) return cfg::isPrecise(cfg::countStep(), cfg::countUnits());
    return s.hasResults ? s.precise : false;
}

} // namespace

// Rebuilds the counter, all markers and the counts up to now without dings or animations.
void refreshDisplay(PlayLayer* play) {
    auto& s = Session::get();
    if (!play) return;
    s.hudPrecise = wantedHudPrecise();
    overlay::clearMarkers(play);
    // Only the rows the run uses (all of them with Live Counter, which does not know them yet).
    std::array<bool, kBucketCount> used{};
    used.fill(true);
    if (!cfg::flag("show-unused-counter") && s.hasResults && !liveMode()) {
        std::array<bool, kBucketCount> runUsed{};
        bool any = false;
        for (size_t i = 0; i < s.source.events.size() && i < s.windows.size(); ++i) {
            if (!overlay::isShown(s.source.events[i], s.windows[i])) continue;
            runUsed[overlay::bucketOf(shownWindow(s, i))] = true;
            any = true;
        }
        if (any) used = runUsed;
    }
    overlay::createCounterHud(play, used);
    drawHitborders(play);
    s.displaySilentUntil = currentTick(play);
}

// The shown clicks of a run as the L* model sees them; `owners` gets their input indices.
std::vector<precision::TimedWindow> lstarInputs(RunView const& run, std::vector<size_t>* owners) {
    std::vector<precision::TimedWindow> inputs;
    double const rawTps = static_cast<double>(cfg::rawTps());
    bool const releases = cfg::flag("show-releases");
    int number = 0;
    for (size_t i = 0; i < run.events.size() && i < run.windows.size(); ++i) {
        auto const& e = run.events[i];
        if (e.down || releases) ++number;
        if (!overlay::isShown(e, run.windows[i])) continue;
        double const time = exactTick(e) / rawTps;
        inputs.push_back({time, shownWindow(run, i) / cfg::windowFps(), e.key, number});
        if (owners) owners->push_back(i);
    }
    // NaN GD's attempt lasts until the last click, also when it is too easy to be shown.
    for (size_t i = run.events.size(); i-- > 0;) {
        auto const& e = run.events[i];
        if (!e.down && !releases) continue;
        double const time = exactTick(e) / rawTps;
        if (!inputs.empty() && time > inputs.back().time) {
            inputs.push_back({time, 1e9, 0, number});
            if (owners) owners->push_back(i);
        }
        break;
    }
    return inputs;
}

// L* (sigma/s) after every counted click, in the background.
void computeLStar() {
    auto& s = Session::get();
    int const generation = ++s.lstarGeneration;
    s.lstarReady = false;
    s.lstar.assign(s.source.events.size(), std::numeric_limits<double>::quiet_NaN());
    s.lstarTotal = 0.0;
    s.nervesTotal = 0.0;
    if (!s.hasResults) return;

    std::vector<size_t> owners;
    auto inputs = lstarInputs(s, &owners);
    if (inputs.empty()) {
        s.lstarReady = true;
        return;
    }
    std::thread([generation, parameters = lstarParameters(), inputs = std::move(inputs), owners = std::move(owners)]() {
        auto values = precision::prefixLStar(precision::modelInputs(inputs, parameters), parameters.target);
        double const nerves = precision::totalLStar(inputs, parameters, {.nerve = true});
        Loader::get()->queueInMainThread([generation, values = std::move(values), nerves, owners]() {
            auto& s = Session::get();
            if (generation != s.lstarGeneration) return;
            for (size_t j = 0; j < owners.size() && j < values.size(); ++j) {
                if (owners[j] < s.lstar.size()) s.lstar[owners[j]] = values[j];
            }
            s.lstarTotal = values.empty() ? 0.0 : values.back();
            s.nervesTotal = nerves;
            s.lstarReady = true;
            // The value of the clicks already passed.
            for (size_t i = std::min(s.displayCursor, s.lstar.size()); i-- > 0;) {
                if (!std::isnan(s.lstar[i])) {
                    s.lastShownLStar = s.lstar[i];
                    break;
                }
            }
        });
    }).detach();
}

// Deep Count found an approach that makes the click at least a frame wider than in this run.
bool hasEasierApproach(RunView const& run, size_t index) {
    if (index >= run.deep.size() || index >= run.windows.size()) return false;
    auto const& d = run.deep[index];
    return d.easier > 0.0 && d.easier - cfg::frames(run.windows[index]) >= 1.0 - 1e-9;
}

// Text after the window of a counted click.
std::string resultMarks(RunView const& run, size_t index) {
    if (!showSymbols()) return {};
    bool const dependent = index < run.dependent.size() && run.dependent[index];
    bool const disconnected = index < run.deep.size() && run.deep[index].disconnected();
    int const swift = index < run.swift.size() ? run.swift[index] : 0;
    bool const uncertain = (run.mismatchTick >= 0 && index < run.events.size() &&
        run.events[index].tick >= run.mismatchTick) ||
        (index < run.uncertain.size() && run.uncertain[index]) ||
        (index < run.windows.size() && run.windows[index].shortCheck);
    bool const antiCbf = index < run.antiCbf.size() && run.antiCbf[index];
    return clickMarks(dependent, swift, uncertain, disconnected, hasEasierApproach(run, index), antiCbf);
}

// The window shown for a counted click.
double shownWindow(RunView const& run, size_t index) {
    auto const& result = run.windows[index];
    double const frames = cfg::frames(result);
    if (index >= run.deep.size() || !run.deep[index].ranged() || run.deep[index].typical <= 0.0) return frames;
    double const typical = run.deep[index].typical;
    double const scale = std::pow(10.0, cfg::digits(result));
    return std::round(typical * scale) / scale;
}

namespace {

std::string noteValue(double frames, int digits) {
    return "(" + cfg::windowLabel(frames, digits, false) + ")";
}

constexpr char const* kClickOrHold = "depending on the previous click or the hold";

// What Deep Count changed to get other windows for this input.
std::string dependsOn(std::vector<InputEvent> const& events, size_t index) {
    if (!events[index].down) return "depending on when you press";
    bool const first = std::none_of(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(index), [](InputEvent const& e) { return e.down; });
    return first ? "depending on how long you hold it" : kClickOrHold;
}

// NaN GD style lines about everything set in `d`.
std::vector<std::string> notesOf(DeepRange const& d, std::string const& reason, bool antiCbf, double average, int digits) {
    std::vector<std::string> lines;
    if (antiCbf) lines.push_back("Anti-CBF: works only exactly on a frame");
    if (d.ranged()) {
        lines.push_back("Can be from " + noteValue(d.lo, digits) + " to " + noteValue(d.hi, digits));
        lines.push_back(reason);
        lines.push_back("On average " + noteValue(average, digits));
    }
    if (d.broken) {
        lines.push_back("With the previous click timed differently");
        lines.push_back("this one needs its own timing");
    }
    if (d.easier > 0.0) {
        lines.push_back("With an easier approach " + noteValue(d.easier, digits));
        if (!d.easierHow.empty()) lines.push_back(d.easierHow);
    }
    if (d.disconnected()) {
        auto const& spans = d.spans;
        lines.push_back(fmt::format("There are {} disconnected windows", spans.size()));
        std::string pieces;
        std::string gaps;
        for (size_t i = 0; i < spans.size(); ++i) {
            if (i > 0) {
                pieces += i + 1 == spans.size() ? " and " : ", ";
                if (!gaps.empty()) gaps += " and ";
                gaps += frameLabel(std::max(0.0, spans[i].from - spans[i - 1].to - d.step), digits, false);
            }
            pieces += noteValue(spans[i].width(d.step), digits);
        }
        lines.push_back(pieces + " separated by " + gaps);
        lines.push_back(spansLabel(spans, d.step, digits));
    }
    return lines;
}

} // namespace

// The note of a shown click by itself: anti-CBF, and from Deep Count ranges, re-timing and disconnected windows.
std::vector<std::string> countNote(RunView const& run, size_t index) {
    if (index >= run.deep.size() || index >= run.windows.size()) return {};
    auto const& result = run.windows[index];
    if (!overlay::isShown(run.events[index], result)) return {};
    auto d = run.deep[index];
    // The range and the own timing only matter for hard clicks: at most a quarter of the display limit.
    double const hard = cfg::maxDisplayFrames() / 4.0 + 1e-9;
    if (d.lo > hard) d.hi = d.lo;
    if (cfg::frames(result) > hard) d.broken = false;
    if (!hasEasierApproach(run, index)) d.easier = 0.0;
    return notesOf(d, dependsOn(run.events, index), index < run.antiCbf.size() && run.antiCbf[index], shownWindow(run, index),
        cfg::digits(result));
}

// The note written in the run editor, or else the one of the count.
std::vector<std::string> clickNote(RunView const& run, size_t index) {
    auto const& own = run.events[index].note;
    return own.empty() ? countNote(run, index) : noteLines(own);
}

// The same notes for a window of `frames`, to be changed in the run editor.
std::vector<NoteTemplate> noteTemplates(double frames, int digits) {
    double const step = std::pow(10.0, -digits);
    DeepRange range, timing, easier, windows;
    range.lo = frames;
    range.hi = frames + 1.0;
    timing.broken = true;
    easier.easier = frames + 1.0;
    easier.easierHow = "the release before 1 earlier";
    // Two windows with a frame between them.
    windows.step = step;
    windows.spans = {{0.0, frames - step}, {frames + 1.0, 2.0 * frames + 1.0 - step}};
    auto const text = [&](DeepRange const& d) { return notesOf(d, kClickOrHold, false, frames, digits); };
    return {{"Range", text(range)}, {"Own timing", text(timing)}, {"Easier", text(easier)}, {"Two windows", text(windows)},
        {"Anti-CBF", notesOf({}, "", true, frames, digits)}};
}

} // namespace tc
