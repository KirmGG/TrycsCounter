// Training of a click, or of a section of clicks in a row or one by one.

#include "App.hpp"

namespace tc {

namespace {

constexpr int kTrainingLabelTag = 0x7F37;

// The checkpoint is placed this long before the first click, and the player is sent back this long after the last.
constexpr double kLeadSeconds = 2.0;
constexpr double kAfterSeconds = 1.0;
// A player's input further than this from a click (past its window) is not meant for it.
constexpr double kMatchSeconds = 0.5;

CCLabelBMFont* trainingLabel(PlayLayer* play) {
    if (!play->m_uiLayer) return nullptr;
    if (auto* label = typeinfo_cast<CCLabelBMFont*>(play->m_uiLayer->getChildByTag(kTrainingLabelTag))) return label;
    auto* label = CCLabelBMFont::create("", "bigFont.fnt");
    label->setTag(kTrainingLabelTag);
    label->setScale(0.4f);
    auto const size = CCDirector::sharedDirector()->getWinSize();
    label->setPosition({size.width / 2.f, size.height - 52.f});
    play->m_uiLayer->addChild(label, 100002);
    return label;
}

void showTraining(PlayLayer* play, std::string const& text, ccColor3B color = {255, 255, 255}) {
    if (auto* label = trainingLabel(play)) {
        label->setString(text.c_str());
        label->setColor(color);
        label->limitLabelWidth(CCDirector::sharedDirector()->getWinSize().width - 20.f, 0.4f, 0.1f);
    }
}

// Frames (at the window frame rate) of a distance in measurement units.
double unitsToFrames(int units, int perTick) {
    return static_cast<double>(units) / (static_cast<double>(cfg::rawTps()) * perTick) * cfg::windowFps();
}

std::string clickName(size_t index) {
    auto const& event = Session::get().source.events[index];
    return fmt::format("{} #{}", event.down ? "Click" : "Release", index + 1);
}

// The clicks of the current try.
std::vector<size_t> tryClicks(Session::Training const& t) {
    if (t.oneByOne) return {t.clicks[t.current]};
    return t.clicks;
}

// Whether a button is held just before raw tick `tick` in the counted run.
bool heldBefore(std::vector<InputEvent> const& events, int tick, int button, bool player1) {
    bool held = false;
    for (auto const& e : events) {
        if (e.tick >= tick) break;
        if (e.button == button && e.player1 == player1) held = e.down;
    }
    return held;
}

bool samePlayer(PlayLayer* play, InputEvent const& a, InputEvent const& b) {
    bool const twoPlayer = play->m_levelSettings && play->m_levelSettings->m_twoPlayerMode;
    return a.button == b.button && a.down == b.down && (a.player1 == b.player1 || !twoPlayer);
}

// Judges the try: every click against the player's input of the same kind closest to it.
void report(PlayLayer* play) {
    auto& s = Session::get();
    auto& t = s.training;
    auto const clicks = tryClicks(t);
    int const reach = static_cast<int>(kMatchSeconds * cfg::rawTps());
    std::vector<char> used(s.recording.size(), 0);
    int inside = 0;
    std::string worst;
    double worstFrames = -1.0;
    std::string single;
    for (size_t index : clicks) {
        auto const& target = s.source.events[index];
        auto const& window = s.windows[index];
        int const units = std::max(1, window.unitsPerTick);
        size_t best = std::string::npos;
        for (size_t i = 0; i < s.recording.size(); ++i) {
            auto const& e = s.recording[i];
            if (used[i] || !samePlayer(play, e, target) || std::abs(e.tick - target.tick) > reach) continue;
            if (best == std::string::npos || std::abs(e.tick - target.tick) < std::abs(s.recording[best].tick - target.tick)) best = i;
        }
        std::string side;
        bool in = false;
        double off = 0.0;
        if (best == std::string::npos) {
            side = target.down ? "not pressed" : "not released";
            off = 99.0;
        } else {
            used[best] = 1;
            int const offset = eventPos(s.recording[best], units) - eventPos(target, units);
            in = offset >= -window.earlyTicks && offset < window.lateTicks + window.stepTicks;
            double const frames = unitsToFrames(offset, units);
            side = offset == 0 ? "on time" : fmt::format("{:.2f} frames {}", std::abs(frames), offset < 0 ? "early" : "late");
            // How far outside the window.
            if (!in) off = offset < 0 ? unitsToFrames(-window.earlyTicks - offset, units)
                                      : unitsToFrames(offset - window.lateTicks - window.stepTicks, units);
            if (clicks.size() == 1) {
                single = fmt::format("{}: {}, {} (window -{:.2f} .. +{:.2f})", clickName(index), side, in ? "inside" : "outside",
                    unitsToFrames(window.earlyTicks, units), unitsToFrames(window.lateTicks + window.stepTicks, units));
            }
        }
        if (in) ++inside;
        else if (off > worstFrames) {
            worstFrames = off;
            worst = clickName(index) + " " + side;
        }
        if (clicks.size() == 1 && single.empty()) single = clickName(index) + ": " + side;
    }
    ++t.tries;
    bool const clean = inside == static_cast<int>(clicks.size());
    if (clean) ++t.inside;
    t.lastClean = clean;
    std::string text = clicks.size() == 1 ? single
        : fmt::format("{} to {}: {} of {} inside{}", clickName(clicks.front()), clickName(clicks.back()), inside, clicks.size(),
              worst.empty() ? "" : ", worst " + worst);
    if (t.oneByOne && t.clicks.size() > 1) text += fmt::format("   [{} of {}]", t.current + 1, t.clicks.size());
    text += fmt::format("   ({} of {} clean)", t.inside, t.tries);
    showTraining(play, text, clean ? ccColor3B{90, 255, 120} : ccColor3B{255, 90, 90});
}

// Sets the checkpoint place for the current try and lets the bot play up to it.
std::string beginTry(PlayLayer* play) {
    auto& s = Session::get();
    auto& t = s.training;
    auto const clicks = tryClicks(t);
    auto const& first = s.source.events[clicks.front()];
    int const rawTps = cfg::rawTps();
    int stop = std::max(cfg::kRawTicksPerPhysicsFrame, first.tick - static_cast<int>(kLeadSeconds * rawTps));
    // After the input before it.
    if (clicks.front() > 0) stop = std::max(stop, s.source.events[clicks.front() - 1].tick + cfg::kRawTicksPerPhysicsFrame);
    if (stop >= first.tick) return "The click comes right after the previous input: there is no time to place a checkpoint.";
    if (!startReplay(play)) return "The counted run cannot be replayed here.";
    t.index = clicks.front();
    t.stopTick = stop;
    t.endTick = s.source.events[clicks.back()].tick + static_cast<int>(kAfterSeconds * rawTps);
    t.holdFirst = heldBefore(s.source.events, stop + 1, first.button, first.player1);
    t.judged = false;
    t.respawning = false;
    t.waitHold = false;
    muteAudio(true);
    log::info("Training {} to {}: the bot plays up to raw tick {}{}", clickName(clicks.front()), clickName(clicks.back()), stop,
        t.holdFirst ? ", the button is held there" : "");
    return {};
}

void respawn() {
    Loader::get()->queueInMainThread([] {
        if (auto* play = PlayLayer::get(); play && Session::get().training.active) play->resetLevel();
    });
}

} // namespace

std::string startTraining(std::vector<size_t> clicks, bool oneByOne) {
    auto* play = PlayLayer::get();
    auto& s = Session::get();
    if (!resultsForLevel(play)) return "Count the run first.";
    std::erase_if(clicks, [&](size_t i) { return i >= s.source.events.size() || i >= s.windows.size() || !s.windows[i].valid; });
    if (clicks.empty()) return "These clicks have no counted window.";
    std::sort(clicks.begin(), clicks.end());
    s.training = {};
    s.training.active = true;
    s.training.clicks = std::move(clicks);
    s.training.oneByOne = oneByOne;
    if (auto const error = beginTry(play); !error.empty()) {
        s.training = {};
        return error;
    }
    return {};
}

std::string startTraining(size_t index) {
    return startTraining(std::vector<size_t>{index}, false);
}

void stopTraining() {
    auto& s = Session::get();
    if (!s.training.active) return;
    bool const fastForward = s.trainingFastForward();
    s.training = {};
    if (fastForward) muteAudio(false);
    s.recordingEnabled = false;
    s.recording.clear();
    s.recordHeld.clear();
    if (auto* play = PlayLayer::get()) {
        if (play->m_uiLayer) play->m_uiLayer->removeChildByTag(kTrainingLabelTag, true);
        s.stage = idleStage(play);
    }
}

// Every frame while training.
void trainingStep(PlayLayer* play) {
    auto& s = Session::get();
    auto& t = s.training;
    if (!t.active || !play->m_player1) return;
    int const tick = currentTick(play);
    auto const clicks = tryClicks(t);

    if (s.stage == Stage::Replay) {
        if (tick < t.stopTick || play->m_player1->m_isDead) return;
        // The bot hands over: practice from a checkpoint here.
        s.stage = Stage::Idle;
        muteAudio(false);
        overlay::setCountingScreen(play, false);
        if (!play->m_isPracticeMode) play->togglePracticeMode(true);
        play->markCheckpoint();
        s.recording.clear();
        s.recordHeld.clear();
        s.recordingEnabled = true;
        s.stage = Stage::Recording;
        if (t.holdFirst) {
            // The button is held here: the try starts from the checkpoint once the player holds it too.
            t.respawning = true;
            respawn();
            return;
        }
        showTraining(play, fmt::format("{}: your turn", clickName(clicks.front())));
        return;
    }
    if (s.stage != Stage::Recording) {
        stopTraining();
        return;
    }
    if (t.waitHold || t.respawning) return;

    auto const& last = s.source.events[clicks.back()];
    // A single click is judged once its step is over.
    if (!t.judged && clicks.size() == 1) {
        for (auto const& event : s.recording) {
            if (samePlayer(play, event, last) && std::abs(event.tick - last.tick) <= kMatchSeconds * cfg::rawTps() &&
                tick > event.tick + cfg::kRawTicksPerPhysicsFrame) {
                t.judged = true;
                report(play);
                break;
            }
        }
    }
    if (tick > t.endTick || play->m_player1->m_isDead) {
        if (!t.judged) {
            t.judged = true;
            report(play);
        }
        t.respawning = true;
        // One by one: a clean try goes on to the next click.
        if (t.oneByOne && t.lastClean) {
            if (t.current + 1 >= t.clicks.size()) {
                stopTraining();
                Notification::create("Section trained: every click hit", NotificationIcon::Success)->show();
                return;
            }
            ++t.current;
            t.inside = 0;
            t.tries = 0;
            Loader::get()->queueInMainThread([] {
                auto* play = PlayLayer::get();
                if (!play || !Session::get().training.active) return;
                if (auto const error = beginTry(play); !error.empty()) {
                    stopTraining();
                    showError(error);
                }
            });
            return;
        }
        if (!play->m_player1->m_isDead) respawn();
    }
}

// A respawn at the training checkpoint: the next try.
void trainingRespawned() {
    auto& s = Session::get();
    auto& t = s.training;
    t.judged = false;
    t.respawning = false;
    if (!t.holdFirst) return;
    // The checkpoint holds the button: the game waits until the player holds it too.
    auto const& first = s.source.events[tryClicks(t).front()];
    s.recording.clear();
    s.syncHeldAfterRespawn = false;
    s.recordHeld[{first.button, first.player1}] = true;
    t.waitHold = !t.physicalHeld;
    if (auto* play = PlayLayer::get()) {
        showTraining(play, t.waitHold ? fmt::format("Hold the button, then let go for {}", clickName(tryClicks(t).front()))
                                      : fmt::format("{}: your turn", clickName(tryClicks(t).front())));
    }
}

// Real input while training. False: the game must not see it.
bool trainingInput(bool down, int button, bool player1) {
    auto& s = Session::get();
    auto& t = s.training;
    if (!t.active || !t.holdFirst || t.clicks.empty()) return true;
    auto const& first = s.source.events[tryClicks(t).front()];
    if (button != first.button) return true;
    t.physicalHeld = down;
    if (!t.waitHold || !down) return true;
    // The checkpoint already holds the button: this press only starts the try.
    t.waitHold = false;
    if (auto* play = PlayLayer::get()) showTraining(play, fmt::format("Let go for {}", clickName(tryClicks(t).front())));
    (void)player1;
    return false;
}

} // namespace tc
