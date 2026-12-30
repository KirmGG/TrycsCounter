// Replay corrections: small state fixes that keep the replay on the recorded path.

#include "App.hpp"

#include <bit>

namespace tc {

namespace {

// Practice checkpoints restore the player a little differently than a continuous run gets there.

// Smaller corrections never count as the replay going elsewhere.
constexpr float kFixTiny = 0.05f;

// Larger differences are a real desync, not a drift.
constexpr float kFixMaxDistance = 8.f;

constexpr double kFixMaxVelocity = 3.0;

// The held jump button in PlayerTrace::flags (see playerTrace).
constexpr unsigned kHoldFlag = 1u << 12;
constexpr unsigned kDashFlag = 1u << 9;

// This many real corrections in a row: the replay went elsewhere.
constexpr int kFixMaxRun = 16;

void setPlayerState(PlayerObject* player, float x, float y, double vy) {
    CCPoint const point{x, y};
    player->m_position = point;
    player->setPosition(point);
    player->m_yVelocity = vy;
}

// A correction is real (not a rounding difference) and counts towards giving up.
bool noteCorrection(Session& s, int tick, float dx, float dy, double dvy) {
    bool const tiny = dx <= kFixTiny && dy <= kFixTiny && dvy <= kFixTiny;
    if (!tiny) {
        noteSlip(s, tick);
        s.fixRun = tick - s.fixRunLastTick <= cfg::kRawTicksPerPhysicsFrame ? s.fixRun + 1 : 1;
        s.fixRunLastTick = tick;
        if (s.fixRun > kFixMaxRun) {
            s.fixesGaveUp = true;
            log::warn("Replay corrections stopped at raw tick {}: {} in a row", tick, s.fixRun);
            return false;
        }
    }
    s.fixLargest = std::max({s.fixLargest, dx, dy});
    return true;
}

// A bot macro's Frame Fixes.
void fixPositions(PlayLayer* play, Session& s, int tick, TraceState const& want, bool dual) {
    for (int p = 0; p < (want.dual && dual ? 2 : 1); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        if (!player || player->m_isDead) continue;
        auto const got = playerTrace(player);
        auto const& w = p == 0 ? want.p1 : want.p2;
        float const dx = std::abs(w.x - got.x);
        float const dy = std::abs(w.y - got.y);
        if ((dx == 0.f && dy == 0.f) || dx > kFixMaxDistance || dy > kFixMaxDistance) continue;
        if (!noteCorrection(s, tick, dx, dy, 0.0)) return;
        s.source.fixes.push_back({tick, p == 1, got.x, got.y, got.yVel, w.x, w.y, got.yVel});
        setPlayerState(player, w.x, w.y, got.yVel);
    }
}

// Baseline replay: back onto the recorded path when only a little off.
void fixBaseline(PlayLayer* play, Session& s, int tick) {
    if (s.fixesGaveUp || s.sourceTrace.empty() || tick > s.source.endTick - kDyingTicks) return;
    auto const* want = traceAt(s.sourceTrace, tick);
    if (!want) return;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (want->positionsOnly) {
        fixPositions(play, s, tick, *want, dual);
        return;
    }
    if (want->dual != dual) return;
    for (int p = 0; p < (dual ? 2 : 1); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        if (!player || player->m_isDead) continue;
        auto const got = playerTrace(player);
        auto const& w = p == 0 ? want->p1 : want->p2;
        // Another mode, gravity or size is a real difference.
        if (((got.flags ^ w.flags) & ~kHoldFlag) != 0 || got.size != w.size || got.speed != w.speed) continue;
        float const dx = std::abs(w.x - got.x);
        float const dy = std::abs(w.y - got.y);
        double const dvy = std::abs(w.yVel - got.yVel);
        if (dx == 0.f && dy == 0.f && dvy == 0.0) continue;
        if (dx > kFixMaxDistance || dy > kFixMaxDistance || dvy > kFixMaxVelocity) continue;
        if (!noteCorrection(s, tick, dx, dy, dvy)) return;
        s.source.fixes.push_back({tick, p == 1, got.x, got.y, got.yVel, w.x, w.y, w.yVel});
        setPlayerState(player, w.x, w.y, w.yVel);
    }
}

// Trials and replays: the corrections the baseline made at this tick.
void applyRecordedFixes(PlayLayer* play, Session const& s, int tick) {
    auto const& fixes = s.source.fixes;
    auto it = std::lower_bound(fixes.begin(), fixes.end(), tick,
        [](StateFix const& f, int t) { return f.tick < t; });
    for (; it != fixes.end() && it->tick == tick; ++it) {
        auto* player = it->player2 ? play->m_player2 : play->m_player1;
        if (!player || player->m_isDead) continue;
        auto const pos = player->getPosition();
        if (pos.x == it->fromX && pos.y == it->fromY && player->m_yVelocity == it->fromVy) {
            setPlayerState(player, it->toX, it->toY, it->toVy);
        } else {
            setPlayerState(player, pos.x + (it->toX - it->fromX), pos.y + (it->toY - it->fromY),
                player->m_yVelocity + (it->toVy - it->fromVy));
        }
    }
}

// During a dash the game spins a picture of the cube or ball by drawn frames, not by steps, and then turns the player
// like that picture: another angle every time. Turned objects check the turned icon, so an orb can be missed by it.
// The angle of the recorded run is taken, in tries the one of the baseline.
void turnAfterDash(PlayLayer* play, Session& s, int tick) {
    auto const& path = s.stage == Stage::Probing ? s.baselineTrace : s.source.trace;
    for (int p = 0; p < 2; ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_gameState.m_isDualMode ? play->m_player2 : nullptr;
        bool const dashing = player && player->m_isDashing;
        if (!std::exchange(s.wasDashing[p], dashing) || dashing || !player || player->m_isDead) continue;
        auto const stateAt = [&](int t) { return p == 0 ? &path[static_cast<size_t>(t)].p1 : &path[static_cast<size_t>(t)].p2; };
        int const end = closestDashEnd(tick, static_cast<int>(path.size()), [&](int t) {
            auto const& state = path[static_cast<size_t>(t)];
            if (!state.valid || state.positionsOnly || (p == 1 && !state.dual)) return -1;
            return (stateAt(t)->flags & kDashFlag) != 0 ? 1 : 0;
        });
        if (end < 0) continue;
        player->setRotation(stateAt(end)->rotation);
    }
}

// The players where the run began, if its Start Pos was moved.
void placeAtRunStart(PlayLayer* play, Session const& s, int tick) {
    auto const& start = s.source.start;
    if (start.tick != tick) return;
    bool const dual = start.dual && play->m_gameState.m_isDualMode && play->m_player2;
    for (int p = 0; p < (dual ? 2 : 1); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        if (!player || player->m_isDead) continue;
        float const x = p == 0 ? start.x1 : start.x2;
        float const y = p == 0 ? start.y1 : start.y2;
        auto const pos = player->getPosition();
        if (pos.x == x && pos.y == y) continue;
        setPlayerState(player, x, y, player->m_yVelocity);
    }
}

} // namespace

void applyStateFixes(PlayLayer* play, Session& s, int tick) {
    if (!play || !play->m_player1 || s.startFromBeginning || s.pendingReset != Session::PendingReset::None) return;
    placeAtRunStart(play, s, tick);
    turnAfterDash(play, s, tick);
    if (s.stage == Stage::Probing && s.source.fixes.empty()) return;
    // A bot macro's Frame Fixes are part of the macro: always applied.
    if (!(cfg::flag("state-fixes") || s.source.fromMacro)) return;
    if (s.stage == Stage::BaselineReplay) fixBaseline(play, s, tick);
    else if (s.stage == Stage::Probing || s.stage == Stage::Replay) applyRecordedFixes(play, s, tick);
}

// Practice recording: after a respawn the game holds the buttons as the checkpoint had them, which the kept inputs
// may not say: the difference is recorded as an input.
void syncHeldButtons(PlayLayer* play, Session& s, int tick) {
    if (!s.syncHeldAfterRespawn) return;
    s.syncHeldAfterRespawn = false;
    if (!play->m_player1 || play->m_player1->m_isDead) return;
    bool const twoPlayer = play->m_gameState.m_isDualMode && play->m_player2 && play->m_levelSettings &&
        play->m_levelSettings->m_twoPlayerMode;
    for (int p = 0; p < (twoPlayer ? 2 : 1); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        bool const player1 = p == 0;
        bool const holding = holdingJump(player);
        auto& held = s.recordHeld[{1, player1}];
        if (held == holding) continue;
        held = holding;
        auto const point = playerPoint(play, player1);
        s.recording.push_back({tick, holding, 1, player1, point.x, point.y, false});
    }
}

// The practice checkpoint of the current trial did not reproduce the baseline before the moved click.
void rejectCheckpoint(Session& s, int tick, char const* what) {
    if (s.checkpoints.empty()) return;
    int const bad = s.checkpoints.back().tick;
    auto const checkAgain = [&] {
        s.checkpointGoodUntil.erase(bad);
        s.verifyingCheckpoint = false;
        s.pendingOutcome = ProbeOutcome::None;
        s.pendingReset = Session::PendingReset::Level;
    };
    if (std::exchange(s.blocksLeftOut, false) && !s.checkingBlocks) {
        // The blocks left out might be why: the same checkpoint is checked once more with all of them.
        s.checkingBlocks = true;
        return checkAgain();
    }
    s.checkingBlocks = false;
    if (s.skipVisuals && ++s.skipVisualsRejections >= 3) {
        // Skipping the drawing work might be why: the same checkpoint is checked once more with it.
        s.skipVisuals = false;
        s.checkingVisuals = true;
        return checkAgain();
    }
    if (std::exchange(s.checkingVisuals, false)) {
        // It fails with the drawing as well: that is not why.
        s.skipVisuals = true;
        s.skipVisualsRejections = 0;
    }
    auto const known = s.checkpointBadFrom.find(bad);
    s.checkpointBadFrom[bad] = known == s.checkpointBadFrom.end() ? tick : std::min(known->second, tick);
    log::warn("{} for input #{} {} at raw tick {} (checked up to raw tick {}): checkpoint at raw tick {} "
        "does not restore the level exactly, running the trial again from an earlier one",
        s.verifyingCheckpoint ? "Checkpoint check" : "Trial", s.activeTrial.index, what, tick, s.trialVerifyUntil, bad);
    s.verifyingCheckpoint = false;
    s.pendingOutcome = ProbeOutcome::None;
    s.pendingReset = Session::PendingReset::Level;
}

// Before the moved click a trial must be identical to the baseline replay.
void verifyTrialPrefix(PlayLayer* play, Session& s, int tick) {
    if (s.checkpoints.empty() || s.pendingReset != Session::PendingReset::None || s.lastInjectedTick < 0) return;
    if (tick > s.trialVerifyUntil || tick < s.checkpoints.back().tick) return;
    auto const now = sampleTrace(play);
    if (!now.valid) return;
    if (auto const* want = traceAt(s.baselineTrace, tick)) {
        if (!sameTrace(now, *want, TraceCheck::Checkpoint)) rejectCheckpoint(s, tick, "left the baseline path");
        return;
    }
    if (auto const* want = traceAt(s.sourceTrace, tick)) {
        if (!sameTrace(now, *want, TraceCheck::Recorded)) rejectCheckpoint(s, tick, "left the recorded path");
    }
}

// Two trials with the same way and the same death are the same run, whatever was pressed.
void noteTrialPath(PlayLayer* play, Session& s, int tick) {
    if (tick < s.trialEarliestMove || s.pendingOutcome != ProbeOutcome::None || s.pendingReset != Session::PendingReset::None) return;
    auto const add = [&](uint64_t value) { s.trialPath = (s.trialPath ^ value) * 1099511628211ull; };
    auto const addPlayer = [&](PlayerObject* player) {
        auto const t = playerTrace(player);
        add(std::bit_cast<uint32_t>(t.x));
        add(std::bit_cast<uint32_t>(t.y));
        add(std::bit_cast<uint64_t>(static_cast<double>(t.yVel)));
        // Not whether the button is held: a release that changes nothing is what this looks for.
        add(t.flags & ~kHoldFlag);
    };
    if (!play->m_player1) return;
    add(static_cast<uint64_t>(tick));
    addPlayer(play->m_player1);
    if (play->m_gameState.m_isDualMode && play->m_player2) addPlayer(play->m_player2);
}

// After every moved input.
void checkConvergence(PlayLayer* play, Session& s, int tick) {
    if (s.verifyingCheckpoint) return;
    if (s.pendingOutcome != ProbeOutcome::None || s.pendingReset != Session::PendingReset::None || s.lastInjectedTick < 0) return;
    if (tick <= s.trialConvergeAfter) return;
    auto const* want = traceAt(s.baselineTrace, tick);
    auto const now = sampleTrace(play);
    // Bit for bit, or within a small distance.
    auto const check = pathTolerance() > 0.f ? TraceCheck::Near : TraceCheck::Exact;
    if (check == TraceCheck::Exact && s.merge.looseTick < 0) {
        // Where a run that may come back only near the path would end.
        if (!want || !sameTrace(now, *want, TraceCheck::Near)) s.merge.looseSince = -1;
        else if (s.merge.looseSince < 0) s.merge.looseSince = tick;
        else if (tick - s.merge.looseSince >= kConvergeHoldTicks) s.merge.looseTick = tick;
    }
    if (!want || !sameTrace(now, *want, check)) {
        s.trialConvergedSince = -1;
        return;
    }
    if (s.trialConvergedSince < 0) s.trialConvergedSince = tick;
    if (tick - s.trialConvergedSince < kConvergeHoldTicks) return;
    s.trialNear = check == TraceCheck::Near;
    s.trialEnded = RunOutcome{RunOutcome::End::Rejoined, tick, false};
    s.pendingOutcome = ProbeOutcome::Survived;
    s.pendingReset = Session::PendingReset::Level;
}

} // namespace tc
