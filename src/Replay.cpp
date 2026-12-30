// The replay that counts: input injection, the baseline check, the end of a count.

#include "App.hpp"

namespace tc {

namespace {

// A baseline death this close to the recorded end counts as reaching it.
constexpr int kDeathToleranceTicks = 4;

// A replay that leaves the attempt this soon after a practice respawn left it because of the respawn.
constexpr int kRespawnBlameTicks = 8 * cfg::kRawTicksPerPhysicsFrame;


// Raw tick of the first practice respawn of the attempt after `tick`, -1 if none. Every life has its own salt.
int nextLife(RunRecord const& run, int tick) {
    for (auto const& [start, salt] : run.seeds) {
        if (start > tick) return start;
    }
    return -1;
}

// The practice respawn the replay has to make next, -1 if none.
int nextRespawn(PlayLayer* play) {
    auto const& s = Session::get();
    if (!play || !s.source.repeatRespawns || !s.drivesInput() || s.liveSim || s.startFromBeginning || s.lastInjectedTick < 0 ||
        s.pendingReset != Session::PendingReset::None || !play->m_player1 || play->m_player1->m_isDead ||
        play->m_levelEndAnimationStarted) return -1;
    return nextLife(s.source, s.respawnedTo);
}

// Describes the failed replay that followed the attempt the longest.
std::string describeDesync(Session const& s) {
    auto const& best = s.bestFailure;
    std::string nextInput = "none";
    if (best.cursor < s.source.events.size()) {
        auto const& next = s.source.events[best.cursor];
        nextInput = fmt::format("#{} at raw tick {} (button {}, {})",
            best.cursor, next.tick, next.button, next.down ? "press" : "release");
    }

    std::string offsets;
    for (size_t i = 0; i <= s.alignmentIndex; ++i) {
        if (i > 0) offsets += ", ";
        offsets += std::to_string(s.baseOffset + kAlignmentCandidates[i]);
    }

    auto message = fmt::format(
        "The replay left the recorded attempt at raw tick {} (frame {}) and died at raw tick {}. Best replay offset: "
        "{} of {} tried; replayed {}/{} inputs, next input: {}.",
        best.reach, cfg::ticksToFrames(best.reach), best.deathTick, best.offset, offsets, best.cursor,
        s.source.events.size(), nextInput);
    message += fmt::format(" Killed by {}.", best.killer);

    // A practice respawn before this place.
    for (auto it = s.source.respawns.rbegin(); it != s.source.respawns.rend(); ++it) {
        if (best.reach < it->tick) continue;
        if (best.reach - it->tick <= kRespawnBlameTicks) {
            message += fmt::format(" That is right after a practice respawn (raw tick {}): the checkpoint restored the "
                "player differently than playing straight through does.", it->tick);
            break;
        }
        if (best.reach <= it->reached) {
            message += fmt::format(" The attempt respawned at raw tick {} after a life that had already passed this "
                "place (it got to raw tick {}): practice mode may have kept an orb, pad or trigger of that life used, "
                "so the attempt went differently than playing straight through.", it->tick, it->reached);
            break;
        }
    }

    if (Loader::get()->getLoadedMod("zilko.xdbot") && !cfg::flag("state-fixes")) {
        message += " If xdBot played this attempt with 'Frame Fixes', turn on the setting 'Replay corrections': the "
            "replay then follows the positions the bot set.";
    } else if (s.fixesGaveUp) {
        message += fmt::format(" The replay needed corrections on many ticks in a row (largest {:.2f} units) and gave "
            "up: the run really went elsewhere (a missed or extra click, a random trigger), not just drifted.",
            s.fixLargest);
    }
    if (auto const between = s.betweenStepInputs(); between > 0) {
        message += fmt::format(
            " {} of {} inputs were registered between physics steps (Click Between Steps) and cannot be replayed exactly. "
            "Keep 'Force click on steps' enabled and record the attempt again.",
            between, s.source.events.size());
    }
    return message;
}

// What the player can do about a replay that left the attempt.
std::string desyncAdvice(Session& s) {
    auto const& best = s.bestFailure;
    size_t const count = s.source.events.size();
    if (s.source.fromMacro && (s.resultsEdited == 2 || findingWindow())) {
        s.failureTip = "Change it in the run editor";
        return fmt::format("With the changed clicks the icon dies near click {} of {}. Open the run in the run editor and "
            "change the clicks there.", std::min(best.cursor + 1, count), count);
    }
    auto const text = fmt::format("Your attempt could not be replayed: the replay left your path near click {} of {} "
        "and died.\n", std::min(best.cursor + 1, count), count);
    if (auto const tps = tpsMismatch(s.source.tps); !tps.empty()) {
        s.failureTip = "The TPS is not the one you played with";
        return text + tps;
    }
    if (s.betweenStepInputs() > 0) {
        s.failureTip = "Turn on Force click on steps and record again";
        return text + "Some clicks were made between physics steps (Click Between Steps). Keep <cy>Force click on steps</c> "
            "on and record the attempt again.";
    }
    if (Loader::get()->getLoadedMod("zilko.xdbot") && !cfg::flag("state-fixes")) {
        s.failureTip = "Try Replay corrections in the settings";
        return text + "If xdBot played it with <cy>Frame Fixes</c>, turn on <cy>Replay corrections</c> in the settings.";
    }
    for (auto it = s.source.respawns.rbegin(); it != s.source.respawns.rend(); ++it) {
        if (best.reach < it->tick) continue;
        if (best.reach - it->tick <= kRespawnBlameTicks || best.reach <= it->reached) {
            s.failureTip = "Record it in normal mode or from a Start Pos";
            return text + "It went off right after a practice respawn: practice checkpoints do not bring back everything. "
                "Record the attempt in normal mode or from a Start Pos.";
        }
        break;
    }
    s.failureTip = "Turn off speedhack, noclip and TPS bypass, then record again";
    if (s.fixesGaveUp)
        return text + "The replay really went elsewhere: a click missed or added, a random trigger, or a hack that "
            "changed the game while you played.";
    return text + "Usually a hack changed the game while you played (speedhack, TPS bypass, noclip, physics hacks) or "
        "the level has random triggers. Turn such hacks off, record the attempt again and count it.";
}

// Next replay alignment to try.
bool pickNextAlignment(Session& s) {
    if (s.alignmentIndex + 1 < kAlignmentCandidates.size()) {
        ++s.alignmentIndex;
        s.baselineRetry = true;
        return true;
    }
    size_t best = s.alignmentIndex;
    int bestScore = kAlignmentDied;
    for (size_t i = 0; i < s.alignmentScores.size(); ++i) {
        if (s.alignmentScores[i] > bestScore) {
            bestScore = s.alignmentScores[i];
            best = i;
        }
    }
    // Every replay died: once more, this time with the practice respawns of the attempt.
    if (bestScore < 0 && !s.source.repeatRespawns && nextLife(s.source, 0) >= 0) {
        s.source.repeatRespawns = true;
        s.alignmentIndex = 0;
        s.alignmentScores.fill(kAlignmentUntried);
        s.layoutOff = false;
        s.layoutLeftAt = -1;
        s.baselineRetry = true;
        return true;
    }
    if (bestScore < 0 || best == s.alignmentIndex) return false;
    s.alignmentIndex = best;
    s.baselineFinal = true;
    s.baselineRetry = true;
    return true;
}

} // namespace

// Game time to run now: `dt`, or less so that it ends at the next practice respawn.
float untilRespawn(PlayLayer* play, float dt) {
    int const next = nextRespawn(play);
    int const left = next < 0 ? 0 : next - currentTick(play);
    if (left <= 0) return dt;
    return std::min(dt, left / (static_cast<float>(cfg::rawTps()) * std::max(1.f, play->m_gameState.m_timeWarp)));
}

// A practice checkpoint does not bring everything back, so an attempt can go on differently after a respawn than a run
// without one. This replay goes the same way: it makes a checkpoint there and loads it.
void repeatDueRespawn(PlayLayer* play) {
    auto& s = Session::get();
    int const next = nextRespawn(play);
    if (next < 0) return;
    int const tick = currentTick(play);
    if (tick < next) return;
    s.respawnedTo = tick;
    if (tick != next) {
        log::warn("Practice respawn at raw tick {} missed, the game is already at {}", next, tick);
        return;
    }
    auto stored = [&] { return play->m_checkpointArray ? static_cast<size_t>(play->m_checkpointArray->count()) : size_t{0}; };
    bool const baseline = s.stage == Stage::BaselineReplay;
    bool const placed = baseline && !s.checkpoints.empty() && s.checkpoints.back().tick == tick;
    // Watching the replay is normal mode, and only practice mode loads checkpoints.
    bool const practice = std::exchange(play->m_isPracticeMode, true);
    size_t const before = stored();
    auto* checkpoint = placed ? s.checkpoints.back().object : play->markCheckpoint();
    size_t const after = stored();
    if (placed || (checkpoint && after > before)) {
        s.repeatingRespawn = true;
        play->resetLevel();
        s.repeatingRespawn = false;
        if (!placed && baseline) {
            s.lastCheckpointTick = tick;
            s.checkpoints.push_back({tick, checkpoint, after});
        } else if (!placed) {
            // The next step still reads what was kept for this checkpoint: it is forgotten at the next respawn.
            if (auto* old = s.respawnCheckpoint.data()) {
                s.checkpointTicks.erase(old);
                s.checkpointExtras.erase(old);
            }
            s.respawnCheckpoint = checkpoint;
            trimArrayTo(play, before);
        }
    }
    play->m_isPracticeMode = practice;
}

// A trial died: it failed, or its checkpoint did not bring the level back before the moved click.
void onTrialDeath(Session& s, int deathTick, bool player2, GameObject* killer) {
    if (s.pendingOutcome != ProbeOutcome::None) return;
    if (!s.liveSim && deathTick < s.trialVerifyUntil && !s.checkpoints.empty()) {
        rejectCheckpoint(s, deathTick, "died");
        return;
    }
    s.pendingOutcome = ProbeOutcome::Died;
    s.lastProbeDeathTick = deathTick;
    s.lastDeathP2 = player2;
    s.lastProbeKiller = reinterpret_cast<uintptr_t>(killer);
    s.trialEnded = RunOutcome{RunOutcome::End::Died, deathTick, player2, s.trialPath, s.lastProbeKiller};
    if (!s.liveSim) s.pendingReset = Session::PendingReset::Level;
}

// destroyPlayer ignores the first raw ticks after a reset; a player who really died there still ends the run.
void catchMissedDeath(PlayLayer* play) {
    auto& s = Session::get();
    if (!play) return;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    bool const p1Dead = !play->m_player1 || play->m_player1->m_isDead;
    bool const p2Dead = dual && play->m_player2->m_isDead;
    if (!p1Dead && !p2Dead) {
        s.deathWatch = true;
        return;
    }
    // Only a death since the last step: one the hooks handled, or a dead player from before a stage change, is not.
    if (!std::exchange(s.deathWatch, false) || s.pendingReset != Session::PendingReset::None) return;
    int const tick = currentTick(play);
    if (s.stage == Stage::Recording) {
        if (s.recordingDeathTick < 0) s.recordingDeathTick = tick;
    } else if (s.stage == Stage::Probing) {
        onTrialDeath(s, tick, !p1Dead);
        s.trialEnded.reset();   // it died somewhere before this tick
    } else if (s.stage == Stage::BaselineReplay && !s.liveSim) {
        onBaselineDeath(s, tick, p1Dead);
        if (s.isAnalyzing()) s.pendingReset = Session::PendingReset::Level;
    }
}

void onBaselineDeath(Session& s, int deathTick, bool player1) {
    if (fitStopsReplay(s, deathTick, false)) return;
    if (!s.source.hits.empty() && deathTick >= s.source.hits.front() - kDeathToleranceTicks) {
        abortAnalysis("This attempt was played with noclip and touched a hazard. Turn noclip on again while the frame windows are counted.");
        return;
    }
    // A macro ends where its run ends: a death after its last input is that end. For Find, one after the click it is about.
    if (s.source.openEnd && s.replayCursor >= (findingWindow() ? clickToFind() + 1 : s.source.events.size())) {
        s.source.endTick = deathTick - 1;
        s.source.endKind = RunEnd::Death;
        s.source.openEnd = false;
        s.replayDiedAtEnd = true;
        return;
    }
    auto const killer = s.baselineKiller.empty() ? std::string("something the game did not report") : s.baselineKiller;
    log::error("Baseline death: tick={}, expected end={}, injected={}/{}, player={}, offset={}, killed by {}",
        deathTick, s.source.endTick, s.replayCursor, s.source.events.size(), player1 ? "P1" : "P2", s.activeOffset(), killer);

    if (deathTick >= s.source.endTick - kDeathToleranceTicks) {
        s.replayDiedAtEnd = true;
        return;
    }

    int const reach = s.baselineDivergeTick >= 0 ? s.baselineDivergeTick : deathTick;
    // Without decoration first: the same alignment with the full level.
    if (layoutFallback(s, reach)) return;
    if (reach > s.bestFailure.reach) s.bestFailure = {reach, deathTick, s.activeOffset(), s.replayCursor, killer};
    // The replay diverged from the recorded run.
    s.alignmentScores[s.alignmentIndex] = kAlignmentDied;
    if (!s.baselineFinal && pickNextAlignment(s)) {
        log::warn("Baseline replay died at raw tick {}; retrying with replay offset {}", deathTick, s.activeOffset());
        return;
    }
    abortAnalysis(desyncAdvice(s), describeDesync(s));
}

// The replay went off this soon after an input: the input came at another time than in the attempt.
constexpr int kSlipTicks = 3 * cfg::kRawTicksPerPhysicsFrame;

// The baseline replay is off here. Counts the inputs this happens after, each one once.
void noteSlip(Session& s, int tick) {
    if (s.replayCursor == 0 || s.lastSlipCursor == s.replayCursor) return;
    if (tick - injectTick(s, s.source.events[s.replayCursor - 1]) > kSlipTicks) return;
    s.lastSlipCursor = s.replayCursor;
    ++s.slippedInputs;
}

// Another offset than 0 is a guess. When the replay goes off after many inputs the guess is wrong: corrections would
// bring it to the end all the same, but with wrong windows.
bool offsetIsWrong(Session const& s) {
    return s.activeOffset() != 0 && s.slippedInputs > 2 + s.replayCursor / 4;
}

void rejectOffset(Session& s, int tick) {
    log::warn("Replay offset {} is wrong: at raw tick {} the replay was off after {} of {} inputs", s.activeOffset(), tick,
        s.slippedInputs, s.replayCursor);
    s.alignmentScores[s.alignmentIndex] = kAlignmentDied;
    if (!s.baselineFinal && pickNextAlignment(s)) return;
    abortAnalysis(desyncAdvice(s), describeDesync(s));
}

// The baseline replay reached the end of the run.
bool acceptBaseline(Session& s) {
    // Over before the first click: every timing would work, and the count would end at once without windows.
    if (PlayLayer::get()->m_levelEndAnimationStarted && s.replayCursor == 0 && !s.source.events.empty()) {
        abortAnalysis("The replay was at the end of the level before your first click. A hack that moves the player or completes "
            "the level is probably on now or was on when you played.",
            fmt::format("The replay reached the level end at raw tick {}, the first click is at raw tick {}.",
                currentTick(PlayLayer::get()), s.source.events.front().tick));
        return false;
    }
    // The step that reaches the level end does not leave the icon at the same place every time: nothing is compared with it.
    if (PlayLayer::get()->m_levelEndAnimationStarted && !s.baselineTrace.empty())
        s.baselineTrace.resize(std::min(s.baselineTrace.size(), static_cast<size_t>(std::max(0, currentTick(PlayLayer::get())))));
    if (s.source.openEnd) {
        // A macro that completes the level: the run ends here.
        s.source.endTick = currentTick(PlayLayer::get());
        s.source.endKind = RunEnd::Completed;
        s.source.openEnd = false;
    }
    int const score = s.baselineDivergeTick < 0 ? kAlignmentMatched : s.baselineDivergeTick;
    if (score != kAlignmentMatched && layoutFallback(s, score)) return false;
    s.alignmentScores[s.alignmentIndex] = score;
    if (score != kAlignmentMatched && !s.baselineFinal && pickNextAlignment(s)) {
        log::warn("Baseline replay left the recorded attempt at raw tick {}; retrying with replay offset {}",
            score, s.activeOffset());
        return false;
    }
    s.baselineMismatchTick = s.baselineDivergeTick;
    if (s.baselineDivergeTick >= 0)
        log::warn("No replay offset follows the recorded attempt exactly; using offset {} (left it at raw tick {})",
            s.activeOffset(), s.baselineDivergeTick);
    return true;
}

namespace {

// "Frame Counting Complete" popup.
void showCountingComplete(std::string summary) {
    afterCount([summary = std::move(summary)] {
        createQuickPopup("Frame Counting Complete", summary, "Close", "Replay", [](FLAlertLayer*, bool replay) {
            if (!replay) return;
            beginReplay(PlayLayer::get());
        });
    });
}

} // namespace

void finishAnalysis(PlayLayer* play) {
    auto& s = Session::get();
    bool const deep = s.deepMode;
    bool const borders = s.borderMode;
    // Leave the Complete stage first: toggling practice mode below can reset the level.
    s.stage = Stage::Recording;
    if (deep) {
        s.windows = s.deepBase;
        if (!borders) {
            finishDeep(s);
            s.deepCounted = true;
        }
    } else {
        s.windows = s.planner.results();
        for (size_t i = 0; i < s.windows.size() && i < s.antiCbf.size(); ++i) {
            if (s.antiCbf[i] && s.precise) s.windows[i] = wholeFrames(s.windows[i]);
        }
        forgetStoppedCount(s.levelKey);
        s.edgeUncertain.assign(s.source.events.size(), 0);
        s.resultsMismatchTick = s.baselineMismatchTick;
        s.resultsName.clear();
        s.resultsVersion = saved::currentModVersion();
        s.resultsEdited = 0;
        // The recorded path ends early or is missing (a macro, an edited run): the one of the replay.
        bool const known = !s.source.events.empty() && traceAt(s.source.trace, s.source.events.back().tick);
        s.resultsPath1 = known ? std::vector<PathPoint>{} : pathOfTrace(s.baselineTrace, false);
        s.resultsPath2 = known ? std::vector<PathPoint>{} : pathOfTrace(s.baselineTrace, true);
    }
    s.dependent.resize(s.source.events.size(), 0);
    s.antiCbf.resize(s.source.events.size(), 0);
    s.edgeUncertain.resize(s.source.events.size(), 0);
    s.otherMarker.resize(s.source.events.size(), 0);
    s.deep.resize(s.source.events.size(), DeepRange{});
    s.sourceSwift = swiftLevelsOf(s.source.events);
    s.hasResults = true;
    s.resultsKey = s.levelKey;
    s.resultsSaved = false;
    s.resetDisplay();
    saveLastCount(play);
    if (cfg::flag("auto-save")) {
        saveCurrentRun(play, s.resultsName);
        // With moved clicks the saved run is not the attempt itself.
        if (fitSummary().empty()) forgetRecordedRun(s.levelKey);
    }
    computeLStar();
    s.nextCountQueued = s.queuedMacro.empty() ? !deep && s.deepAfterCount : !s.macroQueue.empty();
    endAnalysisEnvironment(play);
    s.stage = idleStage(play);
    refreshDisplay(play);

    int measured = 0;
    int shown = 0;
    int oneFrame = 0;
    int twoFrames = 0;
    for (size_t i = 0; i < s.windows.size() && i < s.source.events.size(); ++i) {
        auto const& result = s.windows[i];
        if (!result.valid) continue;
        ++measured;
        if (!overlay::isShown(s.source.events[i], result)) continue;
        ++shown;
        double const frames = shownWindow(s, i);
        if (frames <= 1.0) ++oneFrame;
        if (frames <= 2.0) ++twoFrames;
    }

    int dependent = 0;
    int ranged = 0;
    int disconnected = 0;
    int easier = 0;
    for (size_t i = 0; i < s.dependent.size(); ++i) {
        dependent += s.dependent[i] ? 1 : 0;
        if (i < s.deep.size() && s.deep[i].ranged()) ++ranged;
        if (i < s.deep.size() && s.deep[i].disconnected()) ++disconnected;
        if (hasEasierApproach(s, i)) ++easier;
    }
    int unneeded = 0;
    for (char flag : s.unneeded) unneeded += flag ? 1 : 0;
    auto summary = borders
        ? std::string("Hitborders are ready.\nPlay them now or later with TC > Hitborders.")
        : deep
        ? fmt::format("Deep Count: {} checks in {} trials.\n{} clicks depend on the previous click or the hold (~, {} with a range), "
              "{} have disconnected windows (-), {} an easier approach (^).\n{} inputs are not needed and not counted.\n"
              "The replay explains them at the top right.",
              s.deepJobsTotal, s.trialsFinished, dependent, ranged, disconnected, easier, unneeded)
        : fmt::format("Measured {} inputs in {} trials.\nShown {}: 1-frame {}, up to 2 frames {}. Marked ~: {}.",
              measured, s.trialsFinished, shown, oneFrame, twoFrames, dependent);
    int shortChecked = 0;
    for (size_t i = 0; i < s.windows.size() && i < s.source.events.size(); ++i) {
        if (s.windows[i].shortCheck && overlay::isShown(s.source.events[i], s.windows[i])) ++shortChecked;
    }
    if (!borders && shortChecked > 0)
        summary += fmt::format("\n{} clicks right before the end of the run were checked only up to its end (marked ?).", shortChecked);
    auto const antiCbf = std::count(s.antiCbf.begin(), s.antiCbf.end(), 1);
    if (!borders && antiCbf > 0)
        summary += fmt::format("\n{} anti-CBF clicks (*): they work only exactly on a frame.", antiCbf);
    if (s.source.endKind != RunEnd::Completed)
        summary += "\nThe counted run did not finish the level, so the replay stops where it ended.";
    if (!s.resultsSaved) summary += "\nKeep it: TC > Save Run in the pause menu.";
    if (s.baselineMismatchTick >= 0)
        summary += fmt::format("\nWarning: the replay left your attempt at frame {}; windows after it may be off.",
            cfg::ticksToFrames(s.baselineMismatchTick));
    log::info("{}", summary);
    if (borders) {
        afterCount([summary] {
            createQuickPopup("Hitborders", summary, "Close", "Play", [](FLAlertLayer*, bool show) {
                if (show) playHitborders(PlayLayer::get());
            });
        });
        return;
    }
    if (queuedCountFinished(play, true, {})) return;
    if (!deep && std::exchange(s.deepAfterCount, false)) {
        Loader::get()->queueInMainThread([] { startDeepAfterCount(); });
        return;
    }
    if (s.nextCountQueued) leaveCountingScreen(play);
    if (s.recountPath) finishRecount(play);
    summary += takeFitSummary();
    showCountingComplete(std::move(summary));
}

// Injects the recorded inputs that are due at the current raw tick.
void injectDueInputs(PlayLayer* play, GJBaseGameLayer* layer, Session& s) {
    int const tick = currentTick(layer);
    if (tick == s.lastInjectedTick) return;
    s.lastInjectedTick = tick;
    if (!layer->m_player1 || layer->m_player1->m_isDead || layer->m_levelEndAnimationStarted) return;

    auto const& events = s.stage == Stage::Probing ? s.currentTrial : s.source.events;
    while (s.replayCursor < events.size()) {
        auto const& event = events[s.replayCursor];
        // Click Between Frames inputs are applied inside the player update (replayCbfStep).
        if (event.cbf || s.source.cbfSteps) break;
        int const target = injectTick(s, event);
        if (target > tick) break;
        if (tick - target > kInjectLateToleranceTicks) {
            // Injecting a badly missed input late would invalidate the replay.
            log::error("Missed input #{}: recorded raw tick {}, target {}, current raw tick {}, offset {}",
                s.replayCursor, event.tick, target, tick, s.activeOffset());
            stopDriving(missedInputAdvice(), fmt::format(
                "Replay missed input #{} (recorded at raw tick {}, the game is already at raw tick {}, offset {}).",
                s.replayCursor, event.tick, tick, s.activeOffset()));
            break;
        }
        if (s.stage == Stage::BaselineReplay && s.source.fromMacro) {
            // A macro has no positions: its markers go where the replay makes the input.
            placeEvent(layer, s.source.events[s.replayCursor]);
        }
        ++s.replayCursor;
        s.injecting = true;
        play->handleButton(event.down, event.button, event.player1);
        s.injecting = false;
    }
}

void abortAnalysis(std::string const& reason, std::string const& details) {
    auto& s = Session::get();
    if (s.liveSim) {
        abortLive(details.empty() ? reason : details);
        return;
    }
    if (findingWindow()) {
        log::error("Find stopped: {}", details.empty() ? reason : details);
        leaveFind(PlayLayer::get(), reason);
        return;
    }
    keepCountProgress(PlayLayer::get());
    size_t const click = s.stage == Stage::Probing ? s.activeTrial.index
        : s.bestFailure.reach >= 0 ? s.bestFailure.cursor : s.replayCursor;
    size_t const total = s.source.events.size();
    s.lastFailure = {s.levelKey, fmt::format("Count stopped at click {} of {}", std::min(click + 1, total), total),
        s.failureTip.empty() ? "Press i to see why" : s.failureTip, "<cr>Counting stopped.</c>\n" + reason, details};
    s.stage = Stage::Idle;
    s.nextCountQueued = !s.queuedMacro.empty() && !s.macroQueue.empty();
    endAnalysisEnvironment(PlayLayer::get());
    s.deepAfterCount = false;
    s.recountPath.reset();
    log::error("Frame-window analysis stopped: {}", details.empty() ? reason : details);
    if (queuedCountFinished(PlayLayer::get(), false, reason)) return;
    afterCount([reason, details] { showError("<cr>Counting stopped.</c>\n" + reason, details); });
}

// Stops whatever drives the input: the analysis or the replay.
void stopDriving(std::string const& reason, std::string const& details) {
    auto& s = Session::get();
    if (s.isAnalyzing()) {
        abortAnalysis(reason, details);
    } else if (s.stage == Stage::Replay) {
        s.stage = Stage::Idle;
        log::warn("Replay stopped: {}", details.empty() ? reason : details);
        showError("<cr>Replay stopped.</c>\n" + reason, details);
    }
}

// A replayed input came too late: the game's clock is not the recording's.
std::string missedInputAdvice() {
    auto const tps = tpsMismatch(Session::get().source.tps);
    if (!tps.empty()) return tps;
    return "The game's clock does not match your recording: it was probably played at another TPS, or a mod changes "
        "the game speed. Turn TPS bypass and speedhack back to how they were when you played.";
}

} // namespace tc
