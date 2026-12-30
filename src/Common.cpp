// Helpers shared by the counting code: ticks, positions, planner settings, recording and live modes.

#include "App.hpp"

namespace tc {

// Raw tick of the level clock.
int currentTick(GJBaseGameLayer* layer) {
    if (!layer) return 0;
    int tick = layer->m_tickIndex;
    if (static_cast<GJBaseGameLayer*>(PlayLayer::get()) == layer) tick += Session::get().tickOffset;
    return tick;
}

// Puts the level clock back to the tick the checkpoint was created at.
void alignTickToCheckpoint(PlayLayer* play, CheckpointObject* checkpoint) {
    auto& s = Session::get();
    auto const it = s.checkpointTicks.find(checkpoint);
    // Not one the mod saw being created: the clock stays.
    if (it == s.checkpointTicks.end()) return;
    s.tickOffset = it->second - play->m_tickIndex;
}

// After any reset: level start means tick 0, a practice respawn means the tick of the last checkpoint.
void alignTickAfterReset(PlayLayer* play) {
    auto& s = Session::get();
    auto* array = play->m_checkpointArray;
    if (s.resettingFromStart || !play->m_isPracticeMode || !array || array->count() == 0) {
        s.tickOffset = 0;
        return;
    }
    alignTickToCheckpoint(play, static_cast<CheckpointObject*>(array->lastObject()));
}

// Keeps the checkpoint tick table small during long practice sessions.
void pruneCheckpointTicks(PlayLayer* play) {
    auto& s = Session::get();
    if (s.checkpointTicks.size() < 4096) return;
    std::unordered_map<CheckpointObject*, int> kept;
    auto keep = [&](CheckpointObject* object) {
        if (auto const it = s.checkpointTicks.find(object); it != s.checkpointTicks.end()) kept.insert(*it);
    };
    if (play->m_checkpointArray) {
        for (auto* object : CCArrayExt<CheckpointObject*>(play->m_checkpointArray)) keep(object);
    }
    for (auto const& snapshot : s.liveSnapshots) keep(snapshot.object.data());
    if (s.liveRestore) keep(s.liveRestore.data());
    s.checkpointTicks = std::move(kept);
    std::erase_if(s.checkpointExtras, [&](auto const& entry) { return !s.checkpointTicks.contains(entry.first); });
}

namespace {

// Orbs, pads, portals and touch triggers: the objects whose used state a checkpoint keeps.
std::vector<EnhancedGameObject*> const& usableObjects(PlayLayer* play) {
    auto& s = Session::get();
    if (s.usableObjectsFound || !play->m_objects) return s.usableObjects;
    s.usableObjectsFound = true;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        switch (object->m_objectType) {
            case GameObjectType::YellowJumpPad: case GameObjectType::PinkJumpPad: case GameObjectType::RedJumpPad:
            case GameObjectType::GravityPad: case GameObjectType::SpiderPad: case GameObjectType::YellowJumpRing:
            case GameObjectType::PinkJumpRing: case GameObjectType::RedJumpRing: case GameObjectType::GravityRing:
            case GameObjectType::GreenRing: case GameObjectType::DropRing: case GameObjectType::CustomRing:
            case GameObjectType::DashRing: case GameObjectType::GravityDashRing: case GameObjectType::SpiderOrb:
            case GameObjectType::TeleportOrb:
            case GameObjectType::InverseGravityPortal: case GameObjectType::NormalGravityPortal:
            case GameObjectType::GravityTogglePortal: case GameObjectType::TeleportPortal:
            case GameObjectType::ShipPortal: case GameObjectType::CubePortal: case GameObjectType::BallPortal:
            case GameObjectType::UfoPortal: case GameObjectType::WavePortal: case GameObjectType::RobotPortal:
            case GameObjectType::SpiderPortal: case GameObjectType::SwingPortal:
            case GameObjectType::RegularSizePortal: case GameObjectType::MiniSizePortal:
            case GameObjectType::DualPortal: case GameObjectType::SoloPortal:
            case GameObjectType::InverseMirrorPortal: case GameObjectType::NormalMirrorPortal:
                if (auto* usable = typeinfo_cast<EnhancedGameObject*>(object)) s.usableObjects.push_back(usable);
                break;
            default:
                if (auto* trigger = typeinfo_cast<EffectGameObject*>(object); trigger && trigger->m_isTouchTriggered)
                    s.usableObjects.push_back(trigger);
                break;
        }
    }
    return s.usableObjects;
}

} // namespace

void saveCheckpointExtra(PlayLayer* play, CheckpointObject* checkpoint) {
    if (!cfg::flag("exact-checkpoints") || !play->m_player1) return;
    CheckpointExtra extra;
    extra.p1 = PlayerState::of(play->m_player1);
    extra.dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (extra.dual) extra.p2 = PlayerState::of(play->m_player2);
    for (auto* object : usableObjects(play))
        extra.activations.push_back({object, {object->m_activated, object->m_activatedByPlayer1, object->m_activatedByPlayer2}});
    Session::get().checkpointExtras[checkpoint] = std::move(extra);
}

// After a reset that loaded a checkpoint: what the game did not restore.
void applyCheckpointExtra(PlayLayer* play) {
    auto& s = Session::get();
    auto* checkpoint = std::exchange(s.loadingCheckpoint, nullptr);
    if (!checkpoint || !play->m_player1 || !cfg::flag("exact-checkpoints")) return;
    auto const it = s.checkpointExtras.find(checkpoint);
    if (it == s.checkpointExtras.end()) return;
    auto const& extra = it->second;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (extra.dual != dual) return;
    if (extra.p1.sameMode(play->m_player1)) extra.p1.applyTo(play->m_player1);
    if (dual && extra.p2.sameMode(play->m_player2)) extra.p2.applyTo(play->m_player2);
    for (auto const& [object, flags] : extra.activations) {
        object->m_activated = flags[0];
        object->m_activatedByPlayer1 = flags[1];
        object->m_activatedByPlayer2 = flags[2];
    }
    s.settlingCheckpoint = checkpoint;
}

// Between steps other mods may move the player on screen: the real state is there at the next step.
void refreshCheckpoints(PlayLayer* play) {
    auto& s = Session::get();
    for (auto* checkpoint : std::exchange(s.freshCheckpoints, {})) {
        if (s.checkpointExtras.contains(checkpoint)) saveCheckpointExtra(play, checkpoint);
    }
}

// First step after a checkpoint was loaded: the players exactly as they were when it was placed.
void settleOnCheckpoint(PlayLayer* play) {
    auto& s = Session::get();
    auto* checkpoint = std::exchange(s.settlingCheckpoint, nullptr);
    if (!checkpoint || s.liveSim || !play->m_player1 || play->m_player1->m_isDead) return;
    auto const it = s.checkpointExtras.find(checkpoint);
    if (it == s.checkpointExtras.end()) return;
    auto const& extra = it->second;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (extra.dual != dual || !extra.p1.sameMode(play->m_player1)) return;
    for (size_t p = 0; p < (dual ? 2u : 1u); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        auto const& state = p == 0 ? extra.p1 : extra.p2;
        if (!state.sameMode(player)) continue;
        bool const held = holdingJump(player);
        state.applyTo(player);
        if (s.drivesInput()) continue;
        if (auto button = player->m_holdingButtons.find(1); button != player->m_holdingButtons.end())
            button->second = state.holding;
        if (held != state.holding) s.heldAfterRespawn[p] = held;
    }
}

// A button held differently than at the checkpoint is a press or release of its own, so a replay makes it too.
void pressHeldAfterRespawn(PlayLayer* play) {
    auto& s = Session::get();
    auto held = std::exchange(s.heldAfterRespawn, {});
    // Training a release: the player holds the button as the checkpoint does.
    if (s.training.active && s.training.holdFirst) held = {};
    bool const twoPlayer = play->m_levelSettings && play->m_levelSettings->m_twoPlayerMode;
    if (held[0]) play->handleButton(*held[0], 1, true);
    if (held[1] && twoPlayer) play->handleButton(*held[1], 1, false);
}

// Triggers draw random numbers from GD's generator and rand(), and a checkpoint keeps neither. So every step starts both
// from the salt of the recorded life and the tick, and a replay gets the random of the attempt. Empty: nothing to repeat.
std::optional<uint64_t> recordedRandom(PlayLayer* play, uint32_t phase) {
    auto& s = Session::get();
    auto const& seeds = s.stage == Stage::Recording ? s.recordSeeds : s.source.seeds;
    if (!play || seeds.empty() || (s.stage != Stage::Recording && !s.drivesInput())) return std::nullopt;
    int const tick = currentTick(play);
    auto const it = std::upper_bound(seeds.begin(), seeds.end(), tick, [](int t, auto const& e) { return t < e.first; });
    if (it == seeds.begin()) return std::nullopt;
    // splitmix64
    uint64_t x = (static_cast<uint64_t>(std::prev(it)->second) << 32 | static_cast<uint32_t>(tick)) ^ phase;
    x += 0x9e3779b97f4a7c15ull;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
    return x ^ (x >> 31);
}

void seedRandom(PlayLayer* play, uint32_t phase) {
    auto const x = recordedRandom(play, phase);
    if (!x) return;
    GameToolbox::fast_srand(*x);
    std::srand(static_cast<unsigned>(*x >> 32));
}

// A new life of the recorded attempt from `tick` on gets its own random.
void newRecordSeed(int tick) {
    auto& seeds = Session::get().recordSeeds;
    std::erase_if(seeds, [tick](auto const& e) { return e.first >= tick; });
    seeds.push_back({tick, std::random_device{}()});
}

// Where attempts begin now: the X of the active Start Pos, -1 for the level start.
float startPosX(PlayLayer* play) {
    return play && play->m_startPosObject ? play->m_startPosObject->getPositionX() : -1.f;
}

std::string startPlace(float x) {
    return x < 0.f ? std::string("the start of the level") : fmt::format("the Start Pos at x {:.0f}", x);
}

// Empty when a run that began at `startX` can be replayed from where the level starts now.
std::string startMismatch(PlayLayer* play, float startX) {
    float const now = startPosX(play);
    if (std::abs(now - startX) < 0.5f) return {};
    return fmt::format("This run began at {}, but the level now starts at {}. Choose the same Start Pos.",
        startPlace(startX), startPlace(now));
}

// The Start Pos a run began at, or the nearest one if it was moved. Null: the start of the level.
StartPosObject* runStart(PlayLayer* play, float startX) {
    StartPosObject* best = nullptr;
    if (startX < 0.f) return best;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        auto* pos = typeinfo_cast<StartPosObject*>(object);
        if (pos && (!best || std::abs(pos->getPositionX() - startX) < std::abs(best->getPositionX() - startX))) best = pos;
    }
    return best;
}

// Empty, or why a run cannot start here.
std::string runStartError(PlayLayer* play, float startX) {
    if (startX < 0.f || runStart(play, startX)) return {};
    return fmt::format("This run began at the Start Pos at x {:.0f}, but the level has no Start Pos now.", startX);
}

void setStartPos(PlayLayer* play, StartPosObject* start) {
    if (start) start->retain();
    if (play->m_startPosObject) play->m_startPosObject->release();
    play->m_startPosObject = start;
#if GEODE_COMP_GD_VERSION < 22091
    // GD keeps the level as it was at the Start Pos and resets to that. 2.2091 keeps one for each Start Pos.
    play->m_currentCheckpoint = nullptr;
#endif
}

// The Start Pos of the run instead of the chosen one. Only right before a reset from the start: when the music starts,
// GD keeps the level as it is then as the state of the Start Pos, and every later reset loads that.
bool useRunStart(PlayLayer* play, float startX) {
    auto& s = Session::get();
    auto* const start = runStart(play, startX);
    if (play->m_startPosObject == start) return false;
    if (!s.startPosSwapped) {
        s.userStartPos = play->m_startPosObject;
        s.startPosSwapped = true;
    }
    setStartPos(play, start);
    return true;
}

// After a count or replay: the Start Pos you had chosen again.
void restoreUserStart(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.startPosSwapped || s.drivesInput()) return;
    setStartPos(play, s.userStartPos);
    s.startPosSwapped = false;
    s.userStartPos = nullptr;
}

int currentLevelID(PlayLayer* layer) {
    if (!layer || !layer->m_level) return 0;
    return static_cast<int>(layer->m_level->m_levelID.value());
}

// Position of a player in object layer space.
CCPoint playerPoint(GJBaseGameLayer* layer, bool player1) {
    if (!layer || !layer->m_objectLayer) return CCPointZero;
    auto player = player1 ? layer->m_player1 : layer->m_player2;
    if (!player || !player->getParent()) player = layer->m_player1;
    if (!player || !player->getParent()) return CCPointZero;
    auto position = player->getPosition();
    // After a step GD draws the player moved by the mirror portal; m_position keeps where it really is.
    if (auto const flip = overlay::levelFlip(layer); flip.amount > 0.f) {
        auto const real = player->m_position;
        float const drawnX = real.x + 2.f * flip.amount * (flip.center - real.x);
        if (std::abs(drawnX - position.x) < 0.5f && std::abs(real.y - position.y) < 0.5f) position = real;
    }
    auto const world = player->getParent()->convertToWorldSpace(position);
    return layer->m_objectLayer->convertToNodeSpace(world);
}

// Where the marker of a click goes.
void placeEvent(GJBaseGameLayer* layer, InputEvent& event) {
    bool const dual = layer->m_gameState.m_isDualMode && layer->m_player2;
    bool const twoPlayer = layer->m_levelSettings && layer->m_levelSettings->m_twoPlayerMode;
    if (!dual || twoPlayer) {
        auto const point = playerPoint(layer, event.player1);
        event.x = point.x;
        event.y = point.y;
        event.dual = false;
        return;
    }
    auto const p1 = playerPoint(layer, true);
    auto const p2 = playerPoint(layer, false);
    bool const p1Lower = p1.y <= p2.y;
    auto const& lower = p1Lower ? p1 : p2;
    auto const& other = p1Lower ? p2 : p1;
    event.x = lower.x;
    event.y = lower.y;
    event.dual = true;
    event.otherP2 = p1Lower;
    event.ox = other.x;
    event.oy = other.y;
}

// The click as its marker shows it (Deep Count may move a dual's marker).
InputEvent markerEvent(RunView const& run, size_t index) {
    auto event = run.events[index];
    if (event.dual && index < run.otherMarker.size() && run.otherMarker[index]) {
        event.x = event.ox;
        event.y = event.oy;
    }
    return event;
}

// Raw tick at which a recorded input is injected.
int injectTick(Session const& s, InputEvent const& event) {
    return std::max(0, event.tick + s.activeOffset());
}

// Index of the release that belongs to the press at `index`, or npos.
size_t partnerOf(std::vector<InputEvent> const& events, size_t index) {
    if (index >= events.size() || !events[index].down) return std::string::npos;
    for (size_t i = index + 1; i < events.size(); ++i) {
        if (events[i].button == events[index].button && events[i].player1 == events[index].player1)
            return events[i].down ? std::string::npos : i;
    }
    return std::string::npos;
}

// A press while the same button is still held, by another key or the mouse.
bool pressedAgain(std::vector<InputEvent> const& events, size_t index) {
    if (index >= events.size() || !events[index].down) return false;
    for (size_t i = index; i-- > 0;) {
        if (events[i].button == events[index].button && events[i].player1 == events[index].player1) return events[i].down;
    }
    return false;
}

// Deep Count leaves out a press with its release, or a release with the next press (the button stays held).
std::vector<size_t> leftOutWith(std::vector<InputEvent> const& events, size_t index) {
    std::vector<size_t> out{index};
    if (index >= events.size()) return out;
    for (size_t i = index + 1; i < events.size(); ++i) {
        if (events[i].button != events[index].button || events[i].player1 != events[index].player1) continue;
        if (events[i].down != events[index].down) out.push_back(i);
        break;
    }
    return out;
}

bool moveHold() {
    return cfg::flag("move-release-with-press");
}

bool adaptClicks() {
    return cfg::flag("adapt-next-clicks");
}

namespace {

// Raw ticks a free-flight click must keep the player alive after the next click.
int reactionTicks() {
    return cfg::framesToTicks(cfg::integer("free-flight-reaction"));
}

} // namespace

// Nothing is pressed after this input but its own release.
bool lastMove(std::vector<InputEvent> const& events, size_t index) {
    size_t const release = partnerOf(events, index);
    for (size_t i = index + 1; i < events.size(); ++i) {
        if (i != release) return false;
    }
    return true;
}

// The last press of a run. How long the button is held can decide how early or late the press can come, so its window is
// measured with the best hold, not with the one the player made (HoldSearch).
bool usesBestHold(Session const& s, size_t press) {
    return !s.liveSim && moveHold() && adaptClicks() && partnerOf(s.source.events, press) != std::string::npos &&
        lastMove(s.source.events, press);
}

// Survival horizon after the input `index` of the run: short in free flight.
int horizonTicks(Session const& s, size_t index) {
    if (index < s.freeFlight.size() && s.freeFlight[index]) return reactionTicks();
    return cfg::lookaheadTicks();
}

std::vector<PlannerInput> plannerInputs(std::vector<InputEvent> const& events, int units,
    std::vector<char> const* freeFlight) {
    std::vector<PlannerInput> inputs;
    inputs.reserve(events.size());
    bool const carry = moveHold();
    int const reaction = reactionTicks() * units;
    for (size_t i = 0; i < events.size(); ++i) {
        auto const& e = events[i];
        PlannerInput input{eventPos(e, units), e.button, e.player1, true,
            carry && partnerOf(events, i) != std::string::npos};
        input.again = pressedAgain(events, i);
        input.down = e.down;
        // After the last click nothing steers any more.
        if (freeFlight && i < freeFlight->size() && (*freeFlight)[i] && !lastMove(events, i)) input.lookahead = reaction;
        inputs.push_back(input);
    }
    return inputs;
}

PlannerConfig plannerConfig(Session const& s, int endTick, RunEnd endKind) {
    PlannerConfig config;
    config.step = s.stepTicks;
    config.maxShift = cfg::maxShiftTicks() * s.units;
    config.lookahead = cfg::lookaheadTicks() * s.units;
    config.maxWindowTicks = cfg::maxWindowTicks() * s.units;
    config.endTick = endTick * s.units;
    config.endKind = endKind;
    config.unitsPerTick = s.units;
    config.relaxNeighbors = true;
    config.verifyNear = !s.liveSim;
    config.checkToEnd = !s.liveSim;
    // Every physics frame of each side is tested outwards from the click.
    int const frameSteps = std::max(1, cfg::kRawTicksPerPhysicsFrame * s.units / std::max(1, s.stepTicks));
    config.coarseSteps = frameSteps;
    config.gallop = cfg::flag("fast-search");
    config.firstCandidate = frameSteps;
    return config;
}

// Recording is on after Record in the TC menu, with Always record, or in Live Counter mode.
bool recordingWanted() {
    return Session::get().recordingEnabled || overlay::liveCounterOn() || cfg::flag("always-record");
}

// Where an attempt got to: the x of player 1 at its end.
float runEndX(RunRecord const& run) {
    for (auto it = run.trace.rbegin(); it != run.trace.rend(); ++it) {
        if (it->valid) return it->p1.x;
    }
    return run.events.empty() ? 0.f : run.events.back().x;
}

// Keeps the attempt that got furthest on this level.
void noteBestRun(RunRecord const& run) {
    auto& s = Session::get();
    // Training tries start at a checkpoint in the level: no whole attempt.
    if (run.empty() || run.fromMacro || s.training.active) return;
    if (s.bestRun.empty() || run.endKind == RunEnd::Completed || runEndX(run) > runEndX(s.bestRun)) {
        if (s.bestRun.endKind == RunEnd::Completed && run.endKind != RunEnd::Completed) return;
        s.bestRun = run;
    }
}

// Live Counter simulates in practice mode only.
bool liveMode() {
    return overlay::liveCounterOn() && !Session::get().liveDisabled;
}

// Live Counter simulates copies of the player unless the exact mode that reloads practice checkpoints is
// selected.
bool trajectoryLive() {
    return cfg::text("live-mode") != "Exact";
}

// Recording works in normal mode and in practice mode.
Stage idleStage(PlayLayer* play) {
    if (!play) return Stage::Idle;
    return recordingWanted() ? Stage::Recording : Stage::Idle;
}

void sortByTick(std::vector<InputEvent>& events) {
    std::stable_sort(events.begin(), events.end(), [](InputEvent const& a, InputEvent const& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return a.frac < b.frac;
    });
}

void forceClickOnSteps(GJBaseGameLayer* layer) {
    if (!layer || !cfg::flag("force-click-on-steps")) return;
    layer->m_clickBetweenSteps = false;
}

void muteAudio(bool mute) {
    auto& s = Session::get();
    auto* engine = FMODAudioEngine::sharedEngine();
    if (!engine) return;
    if (mute) {
        if (s.audioMuted || !cfg::flag("mute-during-count")) return;
        s.savedMusicVolume = engine->m_musicVolume;
        s.savedSfxVolume = engine->m_sfxVolume;
        engine->setBackgroundMusicVolume(0.f);
        engine->setEffectsVolume(0.f);
        s.audioMuted = true;
    } else if (s.audioMuted) {
        engine->setBackgroundMusicVolume(s.savedMusicVolume);
        engine->setEffectsVolume(s.savedSfxVolume);
        s.audioMuted = false;
    }
}

// With vertical sync every drawn frame waits for the screen; a count uses that time.
void waitForScreen(bool wait) {
#ifdef GEODE_IS_WINDOWS
    static int before = -1;   // what to go back to, -1 when nothing was changed
    if (wait == (before < 0)) return;
    auto* gl = GetModuleHandleA("opengl32.dll");
    auto const find = gl ? reinterpret_cast<PROC(WINAPI*)(LPCSTR)>(GetProcAddress(gl, "wglGetProcAddress")) : nullptr;
    if (!find) return;
    auto const get = reinterpret_cast<int(WINAPI*)()>(find("wglGetSwapIntervalEXT"));
    auto const set = reinterpret_cast<BOOL(WINAPI*)(int)>(find("wglSwapIntervalEXT"));
    if (!get || !set) return;
    if (wait) {
        set(std::exchange(before, -1));
    } else if (int const now = get(); now > 0) {
        before = now;
        set(0);
    }
#endif
}

// GameStatsManager keys: "1" jumps, "2" attempts.
void freezePlayerStats(PlayLayer* play, bool testRun) {
    auto& s = Session::get();
    if (!play || s.frozenStats) return;
    auto* stats = GameStatsManager::sharedState();
    Session::PlayerStats saved;
    saved.attempts = play->m_attempts;
    saved.jumps = play->m_jumps;
    saved.clicks = play->m_clicks;
    saved.attemptTime = play->m_attemptTime;
    if (auto* level = play->m_level) {
        saved.levelAttempts = level->m_attempts;
        saved.levelJumps = level->m_jumps;
        saved.levelClicks = level->m_clicks;
        saved.levelAttemptTime = level->m_attemptTime;
    }
    saved.totalJumps = stats->getStat("1");
    saved.totalAttempts = stats->getStat("2");
    saved.testMode = play->m_isTestMode;
    s.frozenStats = saved;
    if (testRun) play->m_isTestMode = true;
}

void restorePlayerStats(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.frozenStats) return;
    auto const saved = *s.frozenStats;
    s.frozenStats.reset();
    if (!play) return;
    play->m_attempts = saved.attempts;
    play->m_jumps = saved.jumps;
    play->m_clicks = saved.clicks;
    play->m_attemptTime = saved.attemptTime;
    if (auto* level = play->m_level) {
        level->m_attempts = saved.levelAttempts;
        level->m_jumps = saved.levelJumps;
        level->m_clicks = saved.levelClicks;
        level->m_attemptTime = saved.levelAttemptTime;
    }
    auto* stats = GameStatsManager::sharedState();
    stats->setStat("1", saved.totalJumps);
    stats->setStat("2", saved.totalAttempts);
    play->m_isTestMode = saved.testMode;
}

} // namespace tc
