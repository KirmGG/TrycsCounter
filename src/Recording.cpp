// Recording of the player's inputs.

#include "App.hpp"

namespace tc {

namespace {

// A key and a press further apart than this are not the same click.
constexpr auto kKeyMatch = std::chrono::milliseconds(100);

template <class Queue>
void dropOld(Queue& queue, std::chrono::steady_clock::time_point now) {
    while (!queue.empty() && now - queue.front().second > kKeyMatch) queue.pop_front();
}

} // namespace

// A key went down. The game may see it a frame before or after this, so keys and presses meet in queues.
void notePressedKey(int key) {
    auto& s = Session::get();
    if (s.stage != Stage::Recording) return;
    auto const now = std::chrono::steady_clock::now();
    dropOld(s.keylessPresses, now);
    if (!s.keylessPresses.empty()) {
        auto const index = s.keylessPresses.front().first;
        s.keylessPresses.pop_front();
        if (index < s.recording.size()) s.recording[index].key = key;
        return;
    }
    dropOld(s.pressedKeys, now);
    s.pressedKeys.push_back({key, now});
}

// Keeps an input of the current attempt, recorded or not, with its part of the step: a death is explained with it.
void noteAttemptInput(GJBaseGameLayer* layer, bool down, int button, bool player1) {
    auto& s = Session::get();
    InputEvent input;
    input.tick = currentTick(layer);
    input.down = down;
    input.button = button;
    input.player1 = player1 || !(layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode);
    if (!down) {
        // The game also lets go of buttons nobody holds.
        auto const last = std::find_if(s.attemptInputs.rbegin(), s.attemptInputs.rend(),
            [&](InputEvent const& e) { return e.button == input.button && e.player1 == input.player1; });
        if (last == s.attemptInputs.rend() || !last->down) return;
    }
    if (cbfSplitsSteps()) {
        rollCbfStep(s, input.tick);
        float const done = std::max(s.cbfAcc1, s.cbfAcc2);
        if (done > 0.f && s.simStepDt > 0.f) {
            input.cbf = true;
            input.frac = std::clamp(static_cast<double>(done) / s.simStepDt, 0.0, 0.999999);
        }
    }
    s.attemptInputs.push_back(input);
}

// Records an input. A press while the button is held counts too: with a second key or the mouse the game takes it as
// a new click, so it can use another orb.
void recordInput(GJBaseGameLayer* layer, bool down, int button, bool player1) {
    auto& s = Session::get();
    if (!layer->m_player1 || layer->m_player1->m_isDead || layer->m_levelEndAnimationStarted) return;
    // Left and right do nothing outside platformer levels.
    if (button != 1 && !(layer->m_levelSettings && layer->m_levelSettings->m_platformerMode)) return;
    // Without 2-player mode the game steers player 1 with the second player's buttons too (practice respawns send them).
    if (!player1 && !(layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode)) player1 = true;

    auto& held = s.recordHeld[{button, player1}];
    int const tick = currentTick(layer);
    // After a practice respawn the game presses a held button again: that is no click.
    bool const respawned = !s.recordingRespawns.empty() && tick - s.recordingRespawns.back().tick <= 4;
    if (held == down && (!down || respawned)) return;
    held = down;

    // Right after a practice respawn the game can press and let go in the same tick: together that is no input.
    if (!s.recording.empty() && respawned) {
        auto const& last = s.recording.back();
        if (last.tick == tick && last.button == button && last.player1 == player1 && last.down != down) {
            s.recording.pop_back();
            size_t const size = s.recording.size();
            std::erase_if(s.keylessPresses, [size](auto const& e) { return e.first >= size; });
            std::erase_if(s.cbfPending, [size](auto const& e) { return e.first >= size; });
            while (!s.liveJobs.empty() && s.liveJobs.back().index >= size) s.liveJobs.pop_back();
            return;
        }
    }
    InputEvent event{tick, down, button, player1, 0.f, 0.f, layer->m_isBetweenSteps};
    placeEvent(layer, event);
    if (down) {
        auto const now = std::chrono::steady_clock::now();
        dropOld(s.pressedKeys, now);
        if (!s.pressedKeys.empty()) {
            event.key = s.pressedKeys.front().first;
            s.pressedKeys.pop_front();
        } else {
            s.keylessPresses.push_back({s.recording.size(), now});
        }
    } else {
        for (auto it = s.recording.rbegin(); it != s.recording.rend(); ++it) {
            if (it->down && it->button == button && it->player1 == player1) {
                event.key = it->key;
                break;
            }
        }
    }
    if (cbfSplitsSteps()) {
        rollCbfStep(s, tick);
        // Only an input that arrives after part of the step was simulated is a between-steps input.
        float const done = std::max(s.cbfAcc1, s.cbfAcc2);
        if (done > 0.f) {
            event.cbf = true;
            s.cbfPending.push_back({s.recording.size(), static_cast<double>(done)});
        }
    }
    s.recording.push_back(event);

    // Live Counter: the window of this input is simulated once enough gameplay follows it.
    if (liveMode() && (down || cfg::flag("show-releases"))) {
        if (trajectoryLive()) s.liveStartQueue.push_back(s.recording.size() - 1);
        else if (layer->m_isPracticeMode) s.liveJobs.push_back({s.recording.size() - 1, tick + cfg::liveVerdictDelayTicks()});
    }
}

// The attempt recorded so far, ending at `endTick` with `kind`.
RunRecord recordedRun(PlayLayer* play, int endTick, RunEnd kind) {
    auto const& s = Session::get();
    RunRecord run;
    run.events = s.recording;
    run.endTick = endTick;
    run.endKind = kind;
    run.hits = s.recordingHits;
    run.trace = s.trace;
    run.stepDts = s.stepDts;
    run.respawns = s.recordingRespawns;
    run.startX = startPosX(play);
    for (size_t t = 0; t < run.trace.size(); ++t) {
        auto const& state = run.trace[t];
        if (!state.valid || state.positionsOnly) continue;
        run.start = {static_cast<int>(t), state.p1.x, state.p1.y, state.p2.x, state.p2.y, state.dual};
        break;
    }
    run.seeds = s.recordSeeds;
    run.tps = measuredTps();
    run.cbfSteps = cbfSplitsSteps();
    return run;
}

// The run an analysis should start from.
RunRecord selectRun(PlayLayer* play) {
    auto& s = Session::get();
    noteStepDt(s);
    finalizeCbfStep(s);
    if (!s.recording.empty()) {
        bool const died = s.recordingDeathTick > 0;
        return recordedRun(play, died ? s.recordingDeathTick - 1 : currentTick(play), died ? RunEnd::Death : RunEnd::Paused);
    }
    if (!s.previousCompletion.empty()) return s.previousCompletion;
    return s.previousRun;
}

namespace {

// The recorded attempt of a level that was left before it was counted.
std::filesystem::path keptRunPath(std::string const& key) {
    return saved::runsDir(key) / "recorded.autosave";
}

int64_t launchNumber() {
    return Mod::get()->getSavedValue<int64_t>("launch", 0);
}

} // namespace

// Leaving the level (or the game): what was recorded stays for this and the next launch of the game.
void keepRecordedRun(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || s.drivesInput() || s.training.active || s.levelKey.empty()) return;
    auto run = selectRun(play);
    // The best attempt (Always record) when it got further.
    if (!s.bestRun.empty() && (run.empty() || runEndX(s.bestRun) > runEndX(run))) run = s.bestRun;
    if (run.empty()) return;
    saved::SavedRun data;
    data.run = std::move(run);
    saved::writeTrace(keptRunPath(s.levelKey), data.run);
    data.windows.assign(data.run.events.size(), WindowResult{});
    data.levelName = saved::levelNameOf(play);
    data.created = saved::nowUnix();
    auto json = saved::toJson(data);
    json["launch"] = launchNumber();
    json["levelHash"] = fmt::format("{:016x}", s.levelHash);
    if (geode::utils::file::createDirectoryAll(geodePath(saved::runsDir(s.levelKey))).isErr()) return;
    if (auto result = geode::utils::file::writeStringSafe(geodePath(keptRunPath(s.levelKey)), json.dump(matjson::NO_INDENTATION)); result.isErr())
        log::warn("Could not keep the recorded attempt: {}", result.unwrapErr());
}

// Entering a level: the attempt recorded there last time, if it is from this or the last launch.
void restoreRecordedRun(std::string const& key, uint64_t levelHash) {
    auto text = geode::utils::file::readString(geodePath(keptRunPath(key)));
    if (text.isErr()) return;
    auto parsed = matjson::parse(text.unwrap());
    // Kept before the level was edited: dropped too.
    auto const keptHash = parsed ? parsed.unwrap()["levelHash"].asString().unwrapOr("") : std::string();
    if (parsed.isErr() || parsed.unwrap()["launch"].as<int64_t>().unwrapOr(0) < launchNumber() - 1
        || (!keptHash.empty() && keptHash != fmt::format("{:016x}", levelHash))) {
        forgetRecordedRun(key);
        return;
    }
    auto data = saved::fromJson(parsed.unwrap());
    if (data.isErr()) {
        forgetRecordedRun(key);
        return;
    }
    saved::readTrace(keptRunPath(key), data.unwrap().run);
    Session::get().previousRun = std::move(data.unwrap().run);
    noteBestRun(Session::get().previousRun);
}

void forgetRecordedRun(std::string const& key) {
    saved::removeRun(keptRunPath(key));
}

$on_mod(Loaded) {
    Mod::get()->setSavedValue<int64_t>("launch", launchNumber() + 1);
}

} // namespace tc
