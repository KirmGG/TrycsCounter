// Hooks of PlayLayer: level setup, resets, deaths, completion, display.

#include "../App.hpp"
#include <Geode/modify/PlayLayer.hpp>

#include <chrono>
#include <cmath>
#include <string>

namespace tc {

namespace {

// GD emits stale destroyPlayer callbacks while a level is being reset.
constexpr int kResetDeathIgnoreRawTicks = 32;

// What killed a replay, for the log and the error report: the object, the player, and where the attempt was then.
std::string describeKiller(PlayerObject* player, GameObject* object, PlayerTrace const* recorded, int tick) {
    auto text = object ? fmt::format("object {} at ({:.1f}, {:.1f}), type {}{}{}", object->m_objectID, object->getPositionX(),
            object->getPositionY(), static_cast<int>(object->m_objectType), object->m_isNoTouch ? ", no touch" : "",
            object->m_groupCount > 0 ? ", in groups" : "")
        : std::string("no object (a block, or the edge of the level)");
    text += fmt::format(" at raw tick {}, player at ({:.2f}, {:.2f}, vy {:.3f})", tick, player->getPositionX(),
        player->getPositionY(), player->m_yVelocity);
    if (recorded) text += fmt::format(", recorded ({:.2f}, {:.2f}, vy {:.3f})", recorded->x, recorded->y, recorded->yVel);
    return text;
}

// Time left in a stage of the count, from how fast its progress moved so far. Estimated again every 5 seconds,
// counted down in between.
class StageClock {
    int m_stage = -1;
    double m_startFraction = 0.0;
    double m_elapsed = 0.0;
    double m_estimatedAt = -1.0;
    double m_estimate = 0.0;
    std::chrono::steady_clock::time_point m_last;

public:
    void reset() { m_stage = -1; }

    std::string timeLeft(int stage, double fraction) {
        auto const now = std::chrono::steady_clock::now();
        if (stage != m_stage || fraction < m_startFraction) {
            m_stage = stage;
            m_startFraction = fraction;
            m_elapsed = 0.0;
            m_estimatedAt = -1.0;
        } else {
            // A longer gap is a pause.
            m_elapsed += std::min(2.0, std::chrono::duration<double>(now - m_last).count());
        }
        m_last = now;

        double const moved = fraction - m_startFraction;
        if (m_elapsed >= 2.0 && moved > 0.0 && (m_estimatedAt < 0.0 || m_elapsed - m_estimatedAt >= 5.0)) {
            m_estimatedAt = m_elapsed;
            m_estimate = m_elapsed * (1.0 - fraction) / moved;
        }
        if (m_estimatedAt < 0.0) return "Estimated time: ...";
        auto const left = static_cast<long long>(std::ceil(std::max(0.0, m_estimate - (m_elapsed - m_estimatedAt))));
        if (left >= 3600) return fmt::format("Estimated time: {}h {:02}m", left / 3600, left / 60 % 60);
        if (left >= 60) return fmt::format("Estimated time: {}m {:02}s", left / 60, left % 60);
        return fmt::format("Estimated time: {}s", left);
    }
};

StageClock g_stageClock;

} // namespace

bool countingNow() {
    auto const& s = Session::get();
    return (s.isAnalyzing() && !s.liveSim) || s.nextCountQueued || s.trainingFastForward();
}

// The black counting screen. While counting it changes with every drawn frame, about four times a second.
void refreshCountingScreen(PlayLayer* play, bool now) {
    auto& s = Session::get();
    if (s.nextCountQueued) return;
    bool const counting = countingNow();
    static std::chrono::steady_clock::time_point shownAt;
    static bool shown = false;
    auto const time = std::chrono::steady_clock::now();
    if (!now && counting && shown && time - shownAt < std::chrono::milliseconds(200)) return;
    shown = counting;
    shownAt = time;

    std::string status;
    double fraction = 0.0;
    int stage = 0;
    if (s.stage == Stage::BaselineReplay) {
        // A macro's end is not known yet: the level progress instead.
        fraction = s.source.openEnd ? play->getCurrentPercent() / 100.0
                                    : static_cast<double>(currentTick(play)) / std::max(1, s.source.endTick);
        status = s.borderMode ? "Finding where you can be" : "Checking the replay";
    } else if (s.stage == Stage::Probing && s.deepMode) {
        size_t const done = std::min(s.deepJobsTotal - s.deepJobs.size(), s.deepJobsTotal);
        status = fmt::format("{}: {} of {}", s.borderMode ? "Hitborders" : "Deep Count", done, s.deepJobsTotal);
        fraction = static_cast<double>(done) / std::max<size_t>(1, s.deepJobsTotal);
        stage = 3;
    } else if (s.stage == Stage::Probing && findingWindow()) {
        status = findPlaysAll() ? "Playing it from the start" : "Trying the click at other timings";
        fraction = findProgress();
        stage = 6;
    } else if (s.stage == Stage::Probing && s.source.fitClicks) {
        status = fitStatus();
        fraction = fitProgress();
        stage = 7;
    } else if (s.stage == Stage::Probing) {
        size_t const done = s.countPlanner().finishedInputs();
        status = fmt::format("Click {} of {}", std::min(done + 1, s.countPlanner().inputCount()), s.countPlanner().inputCount());
        fraction = static_cast<double>(done) / std::max<size_t>(1, s.countPlanner().inputCount());
        stage = 4;
    }
    if (s.trainingFastForward()) {
        status = fmt::format("Going to click #{}", s.training.index + 1);
        fraction = static_cast<double>(currentTick(play)) / std::max(1, s.training.stopTick);
        stage = 5;
    }
    // The level still stands where you were.
    if (s.startFromBeginning) fraction = 0.0;
    fraction = std::clamp(fraction, 0.0, 1.0);
    std::string timeLeft;
    if (counting) timeLeft = g_stageClock.timeLeft(stage, fraction);
    else g_stageClock.reset();
    std::string trials;
    if (s.stage == Stage::Probing) {
        trials = s.correctionRuns > 0 ? fmt::format("{} trials, {} corrections", s.trialsFinished, s.correctionRuns)
                                      : fmt::format("{} trials", s.trialsFinished);
    }
    std::string const title = s.trainingFastForward() ? "TRAINING" : s.borderMode ? "MAKING HITBORDERS"
        : findingWindow() ? "FINDING THE WINDOW" : "COUNTING FRAME WINDOWS";
    overlay::setCountingScreen(play, counting, status, fraction, timeLeft, trials, title);
}

} // namespace tc

using namespace tc;

class $modify(TCPlayLayer, PlayLayer) {
    struct Fields {
        CCLabelBMFont* recorderHud = nullptr;
    };

    static void onModify(auto& self) {
        // First, so deaths of the trajectory copies never reach other mods.
        (void)self.setHookPriority("PlayLayer::destroyPlayer", Priority::First - 500);
        (void)self.setHookPriority("PlayLayer::playEndAnimationToPos", Priority::First - 500);
    }

#if GEODE_COMP_GD_VERSION >= 22091
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        levelOpens(this, level);
        return PlayLayer::init(level, dontCreateObjects);
    }
#else
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        levelOpens(this, level);
        return PlayLayer::init(level, useReplay, dontCreateObjects);
    }
#endif

    // GD keeps at most 50 practice checkpoints and drops the oldest when it stores another one.
    void storeCheckpoint(CheckpointObject* checkpoint) {
        auto* array = m_checkpointArray;
        if (!Session::get().isAnalyzing() || !array || array->count() < 50) {
            PlayLayer::storeCheckpoint(checkpoint);
            return;
        }
        // Not createWithArray: it copies every object, and checkpoints cannot be copied.
        Ref<CCArray> older = CCArray::create();
        older->addObjectsFromArray(array);
        array->removeAllObjects();
        PlayLayer::storeCheckpoint(checkpoint);
        for (unsigned i = 0; i < older->count(); ++i) array->insertObject(older->objectAtIndex(i), i);
    }

    // The analysis resets by itself right after a death (much faster than the respawn delay).
    void delayedResetLevel() {
        auto& s = Session::get();
        if (s.isAnalyzing() && !s.liveSim) return;
        PlayLayer::delayedResetLevel();
    }

    // Counting: the level is not drawn, so its per-frame visibility work is skipped.
    void updateVisibility(float dt) {
        if (Session::get().runsUnseen()) return;
        PlayLayer::updateVisibility(dt);
    }

    void updateProgressbar() {
        if (Session::get().runsUnseen()) return;
        PlayLayer::updateProgressbar();
    }

    void updateInfoLabel() {
        if (Session::get().runsUnseen()) return;
        PlayLayer::updateInfoLabel();
    }

    void playEndAnimationToPos(CCPoint position) {
        auto& s = Session::get();
        if (s.trajSimulating) return;
        // A replay or a try of the count ends here. Without the animation: it moves the player, and the practice
        // checkpoints the tries start from are gone after it.
        if (s.isAnalyzing() && !s.liveSim) {
            m_levelEndAnimationStarted = true;
            return;
        }
        PlayLayer::playEndAnimationToPos(position);
    }

    void setupHasCompleted() {
        // The game resets the level inside setupHasCompleted.
        Session::get().resetHudPointers();
        leaveOutDecoration(this);
        PlayLayer::setupHasCompleted();
        auto& s = Session::get();
        s.layoutHidden.clear();
        s.layoutActive = false;
        s.resetProbeState();
        s.recording.clear();
        s.recordingHits.clear();
        s.recordingRespawns.clear();
        s.recordHeld.clear();
        s.recordingDeathTick = -1;
        s.resetHudPointers();
        if (s.reopening == Session::Reopening::No) s.recordingEnabled = false;
        s.userStartPos = nullptr;
        s.startPosSwapped = false;
        s.checkpointTicks.clear();
        s.checkpointExtras.clear();
        s.respawnCheckpoint = nullptr;
        s.freshCheckpoints.clear();
        s.loadingCheckpoint = nullptr;
        s.settlingCheckpoint = nullptr;
        s.usableObjects.clear();
        s.usableObjectsFound = false;
        s.training = {};
        s.tickOffset = 0;
        s.resetCbfStep();
        s.resetTrajectory();
        s.afterRestart = nullptr;
        s.resetLive();
        muteAudio(s.levelLook == LevelLook::Bare);   // the count starts in a moment

        int const id = currentLevelID(this);
        std::string const key = saved::levelKeyOf(this);
        uint64_t const hash = m_level ? saved::fnv1a(std::string(m_level->m_levelString)) : 0;
        // The same level after an edit: its attempts were played on other objects and cannot be replayed.
        if (key == s.levelKey && id == s.levelID && hash != s.levelHash && !s.previousRun.empty()) {
            log::info("The level changed since the recorded attempt; it is dropped");
            Notification::create("The level changed: play a new attempt to count it", NotificationIcon::Info)->show();
        }
        if (key != s.levelKey || id != s.levelID || hash != s.levelHash) {
            s.previousRun = {};
            s.previousCompletion = {};
            s.bestRun = {};
            s.source = {};
            s.windows.clear();
            s.hasResults = false;
            s.resultsKey.clear();
            s.levelID = id;
            s.levelKey = key;
            s.levelHash = hash;
        }
        if (s.previousRun.empty() && s.previousCompletion.empty()) restoreRecordedRun(key, hash);
        // A saved run shows only when asked for, an unsaved count from the first attempt on.
        if (s.resultsSaved && s.reopening == Session::Reopening::No) s.hasResults = false;
        if (!s.hasResults) loadLevelResults(this);

        s.stage = idleStage(this);
        if (overlay::liveCounterOn() && !trajectoryLive() && !m_isPracticeMode)
            Notification::create("Live Counter measures clicks in practice mode", NotificationIcon::Warning)->show();
        // GD 2.2081 emits stale destroyPlayer callbacks during startup cleanup.
        s.deathIgnoreUntilTick = currentTick(this) + kResetDeathIgnoreRawTicks;
        forceClickOnSteps(this);

        // Recording status in the bottom corner away from the counter.
        if (auto* label = CCLabelBMFont::create("", "bigFont.fnt")) {
            label->setScale(0.28f);
            bool const right = cfg::hudRight();
            label->setAnchorPoint({right ? 0.f : 1.f, 0.f});
            label->setOpacity(190);
            auto const size = CCDirector::sharedDirector()->getWinSize();
            label->setPosition({right ? 5.f : size.width - 5.f, 4.f});
            label->setZOrder(1000);
            if (m_uiLayer) m_uiLayer->addChild(label); else this->addChild(label);
            m_fields->recorderHud = label;
        }

        refreshDisplay(this);
    }

    void resetLevel() {
        auto& s = Session::get();
        s.replayBeaten = false;
        int const tickBeforeReset = currentTick(this);
        noteStepDt(s);
        finalizeCbfStep(s);
        s.resetCbfStep();
        // The first reset of the player's own after a replay.
        if (!s.drivesInput() && !s.liveSim) restorePlayerStats(this);
        s.freshCheckpoints.clear();
        s.settlingCheckpoint = nullptr;
        s.heldAfterRespawn = {};
        s.wasDashing = {};

        // Loading the saved real attempt after a live simulation: nothing else may change.
        if (s.liveRestoring) {
            PlayLayer::resetLevel();
            applyCheckpointExtra(this);
            s.settlingCheckpoint = nullptr;   // restoreLive presses the buttons itself
            alignTickAfterReset(this);
            s.deathIgnoreUntilTick = currentTick(this) + kResetDeathIgnoreRawTicks;
            forceClickOnSteps(this);
            return;
        }

        // The replay repeats a practice respawn: the segment goes on.
        if (s.repeatingRespawn) {
            PlayLayer::resetLevel();
            applyCheckpointExtra(this);
            alignTickAfterReset(this);
            s.deathIgnoreUntilTick = currentTick(this) + kResetDeathIgnoreRawTicks;
            forceClickOnSteps(this);
            pressHeldInputs(this, s);
            return;
        }

        if (s.stage == Stage::Recording && !s.recording.empty()) {
            bool const died = s.recordingDeathTick > 0;
            s.previousRun = recordedRun(this, died ? s.recordingDeathTick - 1 : tickBeforeReset,
                died ? RunEnd::Death : RunEnd::Paused);
            noteBestRun(s.previousRun);
        }
        bool const wasRecording = s.stage == Stage::Recording;

        if (s.stage == Stage::BaselineReplay && s.replayDiedAtEnd) {
            s.replayDiedAtEnd = false;
            if (acceptBaseline(s)) startProbing(s);
        }
        if (s.stage == Stage::BaselineReplay && s.baselineRetry) {
            s.baselineRetry = false;
            this->removeAllCheckpoints();
            s.checkpoints.clear();
            s.lastCheckpointTick = 0;
        }
        if (s.stage == Stage::Probing) advanceProbing(this, s);

        PlayLayer::resetLevel();
        applyCheckpointExtra(this);
        alignTickAfterReset(this);
        s.deathIgnoreUntilTick = currentTick(this) + kResetDeathIgnoreRawTicks;
        s.recordHeld.clear();
        s.baselineKiller.clear();
        forceClickOnSteps(this);
        // The level is at its start and has no checkpoints yet: switch off the decoration.
        if (s.stage == Stage::BaselineReplay && s.checkpoints.empty()) hideDecoration(this);
        // A live simulation must not wipe the markers and counters of the real attempt.
        if (!s.isAnalyzing() && !s.liveSim) {
            resetDisplay(this);
            // A practice respawn: clicks before the checkpoint are counted again, silently.
            s.displaySilentUntil = currentTick(this);
            int const now = currentTick(this);
            std::erase_if(s.attemptInputs, [now](InputEvent const& e) { return e.tick > now; });
        }

        if (s.stage == Stage::Idle || s.stage == Stage::Recording) {
            if (m_isPracticeMode && s.stage == Stage::Recording) {
                // A practice respawn rewinds the attempt: keep the inputs before the checkpoint.
                int const tick = currentTick(this);
                std::erase_if(s.recording, [tick](InputEvent const& e) { return e.tick > tick; });
                std::erase_if(s.recordingHits, [tick](int hit) { return hit > tick; });
                std::erase_if(s.recordingRespawns, [tick](Respawn const& r) { return r.tick >= tick; });
                int const reached = s.recordingDeathTick > 0 ? s.recordingDeathTick : tickBeforeReset;
                if (!s.recording.empty()) s.recordingRespawns.push_back({tick, reached});
                std::erase_if(s.stepDts, [tick](StepDt const& e) { return e.tick > tick; });
                if (s.trace.size() > static_cast<size_t>(std::max(tick, 0))) s.trace.resize(static_cast<size_t>(std::max(tick, 0)));
                // The buttons as the kept inputs leave them.
                s.recordHeld.clear();
                for (auto const& e : s.recording) s.recordHeld[{e.button, e.player1}] = e.down;
                s.syncHeldAfterRespawn = !s.recording.empty();
                if (s.training.active) trainingRespawned();
                while (!s.liveJobs.empty() && s.liveJobs.back().index >= s.recording.size()) s.liveJobs.pop_back();
                while (!s.liveSnapshots.empty() && s.liveSnapshots.back().tick > tick) s.liveSnapshots.pop_back();
                s.dropTrajSnapshotsAfter(tick);
                dropLiveMeasures();
            } else {
                s.recording.clear();
                s.recordingHits.clear();
                s.recordingRespawns.clear();
                s.trace.clear();
                s.stepDts.clear();
                s.liveJobs.clear();
                s.liveSnapshots.clear();
                s.dropTrajSnapshotsAfter(std::numeric_limits<int>::min());
                dropLiveMeasures();
            }
            s.recordingDeathTick = -1;
            s.stage = idleStage(this);
            // Always record starts with an attempt from the start of the level, not at a practice checkpoint.
            if (s.stage == Stage::Recording && !wasRecording && m_isPracticeMode && currentTick(this) > 0 && !s.recordingEnabled &&
                !overlay::liveCounterOn())
                s.stage = Stage::Idle;
            if (s.stage == Stage::Recording) newRecordSeed(currentTick(this));
            queuePendingAnalysis();
            return;
        }

        if (s.stage == Stage::BaselineReplay || s.stage == Stage::Probing || s.stage == Stage::Replay)
            beginSegment(this, s);
        if (s.stage == Stage::Complete) {
            if (s.liveSim) finishLive();
            else if (findingWindow()) finishFind(this);
            else if (s.source.fitClicks) finishFit(this);
            else finishAnalysis(this);
        }
    }

    // Every checkpoint is created here: remember the level tick it belongs to.
    CheckpointObject* createCheckpoint() {
        auto* checkpoint = PlayLayer::createCheckpoint();
        if (checkpoint) {
            Session::get().checkpointTicks[checkpoint] = currentTick(this);
            saveCheckpointExtra(this, checkpoint);
            Session::get().freshCheckpoints.push_back(checkpoint);
            pruneCheckpointTicks(this);
        }
        return checkpoint;
    }

    void loadFromCheckpoint(CheckpointObject* checkpoint) {
        PlayLayer::loadFromCheckpoint(checkpoint);
        auto& s = Session::get();
        if (s.resettingFromStart) return;
        alignTickToCheckpoint(this, checkpoint);
        // Applied once the reset is done: it changes some of the state afterwards.
        s.loadingCheckpoint = checkpoint;
    }

    void resetLevelFromStart() {
        auto& s = Session::get();
        // Also when another mod or the pause menu switched the Start Pos in the middle of a run.
        bool const switched = s.drivesInput() && !s.liveSim && useRunStart(this, s.source.startX);
        s.resettingFromStart = true;
        PlayLayer::resetLevelFromStart();
        s.resettingFromStart = false;
        s.tickOffset = 0;
        if (switched && s.stage == Stage::Replay) this->startMusic();   // as the game does after a switch
        queuePendingAnalysis();
    }

    void destroyPlayer(PlayerObject* player, GameObject* object) {
        // Capture identity and time BEFORE the game's handler: it may replace the active player pointers.
        auto& s = Session::get();
        // A trajectory copy hit a hazard: only the simulation needs to know.
        if (s.trajSimulating && player == s.trajSim.data() && object != m_anticheatSpike) {
            s.trajDead = true;
            return;
        }
        // Deep Count, duals: the other player is being measured alone.
        if (s.immunePlayer && s.stage == Stage::Probing && player == (s.immunePlayer == 1 ? m_player1 : m_player2)) return;
        int const deathTick = currentTick(this);
        bool const wasPlayer1 = player && player == m_player1;
        bool const wasPlayer2 = player && player == m_player2;
        bool const wasCurrentPlayer = wasPlayer1 || wasPlayer2;
        bool const wasAnticheatSpike = object == m_anticheatSpike;
        std::string killer;
        if (s.stage == Stage::BaselineReplay && !s.liveSim && wasCurrentPlayer && !player->m_isDead) {
            auto const* recorded = traceAt(s.sourceTrace, deathTick);
            killer = describeKiller(player, object, !recorded ? nullptr : wasPlayer1 ? &recorded->p1 : &recorded->p2, deathTick);
        }

        PlayLayer::destroyPlayer(player, object);
        // The calls right after a reset do not always kill.
        if (!killer.empty() && player->m_isDead) s.baselineKiller = std::move(killer);

        if (wasAnticheatSpike) return;
        // Calls right after a reset, and late ones from an old PlayerObject, are no deaths.
        if (deathTick < s.deathIgnoreUntilTick || !wasCurrentPlayer) return;
        // The trial is already decided.
        if (s.isAnalyzing() && s.pendingReset != Session::PendingReset::None) return;
        if (s.stage == Stage::Probing && s.pendingOutcome == ProbeOutcome::None) noteFindDeath(player, object);
        // Noclip (another mod) kept the player alive: a hit, not a death.
        bool const hit = player && !player->m_isDead;
        if (hit) {
            if (s.stage == Stage::Recording) {
                if (s.recordingHits.empty() || s.recordingHits.back() != deathTick) s.recordingHits.push_back(deathTick);
            } else if (s.stage == Stage::Probing && s.pendingOutcome == ProbeOutcome::None &&
                deathTick >= s.trialHitFrom && deathTick < s.trialHitLimit) {
                s.pendingOutcome = ProbeOutcome::Died;
                s.lastProbeDeathTick = deathTick;
                s.lastProbeKiller = reinterpret_cast<uintptr_t>(object);
                s.lastDeathP2 = wasPlayer2;
                s.pendingReset = Session::PendingReset::Level;   // noclip: the game does not reset by itself
            } else if (s.stage == Stage::BaselineReplay && !s.liveSim && fitStopsReplay(s, deathTick, true)) {
                s.pendingReset = Session::PendingReset::Level;
            }
            return;
        }
        if ((s.stage == Stage::Recording || s.stage == Stage::Idle) && !s.liveSim) explainDeath(this, deathTick);
        if (s.stage == Stage::Recording) {
            // The first death ends the attempt; later callbacks belong to the dying player.
            if (s.recordingDeathTick < 0) s.recordingDeathTick = deathTick;
        } else if (s.stage == Stage::BaselineReplay) {
            onBaselineDeath(s, deathTick, wasPlayer1);
            // No waiting for the respawn: the next run starts at once.
            if (s.isAnalyzing() && !s.liveSim) s.pendingReset = Session::PendingReset::Level;
        } else if (s.stage == Stage::Probing) {
            onTrialDeath(s, deathTick, wasPlayer2, object);
        } else if (s.stage == Stage::Replay) {
            if (s.resultsEdited == 2) {
                stopDriving("With the clicks as they are now the icon dies here: one of them is out of its window. Open the run "
                    "in the run editor and move that click, or press Find there.",
                    fmt::format("The replayed run died at raw tick {}.", deathTick));
                return;
            }
            auto tps = tpsMismatch(s.source.tps);
            if (tps.empty()) tps = "A hack that changes the game (speedhack, TPS bypass, noclip, physics hacks) is probably on "
                "now or was on when you played.";
            stopDriving("The replay died where your attempt did not. " + tps,
                fmt::format("The replayed run died at raw tick {}.", deathTick));
        }
    }

    void levelComplete() {
        auto& s = Session::get();
        replayScreen(this, false);
        // The replay of the hitborders was beaten: the game calls this again until the level opens anew.
        if (s.replayBeaten && s.levelLook == LevelLook::Layout && !s.isAnalyzing()) return;
        noteStepDt(s);
        finalizeCbfStep(s);
        if (s.stage == Stage::Recording) {
            s.previousCompletion = recordedRun(this, currentTick(this), RunEnd::Completed);
            noteBestRun(s.previousCompletion);
            s.stage = Stage::Idle;
            if (s.recordingEnabled && !s.training.active) {
                s.recordingEnabled = false;
                s.recording.clear();
                Notification::create("Level beaten: recording stopped, count it any time", NotificationIcon::Success)->show();
            }
        } else if (s.isAnalyzing()) {
            if (s.stage == Stage::BaselineReplay) {
                if (acceptBaseline(s)) startProbing(s);
            } else if (s.pendingOutcome == ProbeOutcome::None) {
                s.trialEnded = RunOutcome{RunOutcome::End::Lived, std::numeric_limits<int>::max(), false};
                s.pendingOutcome = ProbeOutcome::Survived;
            }
            // Resetting from inside levelComplete does not load the checkpoint: reset between frames.
            s.pendingReset = Session::PendingReset::Level;
            return;
        } else if (s.stage == Stage::Replay) {
            s.stage = Stage::Idle;
            s.replayBeaten = true;
            // The replay of the hitborders ends without the end screen: the level opens again without layout mode.
            if (s.borderReplay && s.levelLook == LevelLook::Layout) return;
        }
        PlayLayer::levelComplete();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        auto& s = Session::get();
        if (s.runsUnseen()) return;
        restoreUserStart(this);
        startPendingReplay(this);
        startPendingFind(this);
        runAfterReopen(this);

        // Checkpoints only once the replay segment runs.
        if (s.stage == Stage::BaselineReplay && !s.startFromBeginning && s.lastInjectedTick >= 0 &&
            m_player1 && !m_player1->m_isDead) {
            int const tick = currentTick(this);
            if (tick > 0 && tick - s.lastCheckpointTick >= cfg::checkpointTicks()) {
                size_t const before = m_checkpointArray ? m_checkpointArray->count() : 0;
                auto* checkpoint = this->markCheckpoint();
                size_t const after = m_checkpointArray ? m_checkpointArray->count() : 0;
                if (checkpoint && after > before) {
                    s.lastCheckpointTick = tick;
                    s.checkpoints.push_back({tick, checkpoint, after});
                } else {
                    log::warn("markCheckpoint did not add a checkpoint (list size {} -> {})", before, after);
                }
            }
        }

        // The counter: during the replay, in Live Counter mode.
        bool const hud = !s.isAnalyzing() && (s.stage == Stage::Replay || s.replayBeaten || overlay::liveCounterOn() ||
            (cfg::flag("show-in-attempts") && resultsForLevel(this)));
        overlay::setHudVisible(this, hud);
        if (hud) overlay::updateHudStats(this);
        overlay::orientMarkers(this);
        updateHitborders(this);
        if (!countingNow()) refreshCountingScreen(this);
        revealPassedInputs(this);
        replayScreen(this, s.stage == Stage::Replay);
        captureLiveSnapshot(this);
        trainingStep(this);

        if (auto* hud = m_fields->recorderHud) {
            std::string value;
            switch (s.stage) {
                case Stage::Recording:
                    // Always record works unseen; Record shows what it has.
                    if (liveMode()) value = "LIVE";
                    else if (s.recordingEnabled) value = fmt::format("REC {} inputs", s.recording.size());
                    break;
                default:
                    break;
            }
            if (std::string(hud->getString()) != value) hud->setString(value.c_str());
        }
        overlay::placeCounterTitle(this);
    }

    void pauseGame(bool unfocused) {
        auto& s = Session::get();
        s.pausing = true;
        PlayLayer::pauseGame(unfocused);
        s.pausing = false;
    }

    void resume() {
        auto& s = Session::get();
        s.pausing = true;
        PlayLayer::resume();
        s.pausing = false;
    }

    void onQuit() {
        auto& s = Session::get();
        replayScreen(this, false);
        keepRecordedRun(this);
        keepCountProgress(this);
        if (s.reopening == Session::Reopening::No) findLeft();
        s.resume.reset();
        resetBorderSearch();
        restorePlayerStats(this);
        s.layoutHidden.clear();
        s.layoutActive = false;
        s.resetProbeState();
        s.stage = Stage::Idle;
        s.resetLive();
        s.resetCbfStep();
        s.resetTrajectory();
        s.afterRestart = nullptr;
        s.deepAfterCount = false;
        s.recountPath.reset();
        if (s.reopening == Session::Reopening::No) s.countInUsual = false;
        s.checkpointTicks.clear();
        s.checkpointExtras.clear();
        s.respawnCheckpoint = nullptr;
        s.freshCheckpoints.clear();
        s.loadingCheckpoint = nullptr;
        s.settlingCheckpoint = nullptr;
        s.usableObjects.clear();
        s.usableObjectsFound = false;
        s.training = {};
        s.tickOffset = 0;
        s.deathIgnoreUntilTick = 0;
        s.resetHudPointers();
        muteAudio(false);
        waitForScreen(true);
        PlayLayer::onQuit();
    }
};
