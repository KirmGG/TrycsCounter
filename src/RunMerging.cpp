// Runs of the count that repeat an earlier one: not run at all, or stopped where both met.

#include "App.hpp"

namespace tc {

namespace {

// The window itself is measured with runs that are the same but for float noise. The samples of Deep Count, which only
// say how a window changes, may be this far apart: less than a hundredth of a frame.
constexpr MergeTolerance kSameRun{0.001f, true};
constexpr MergeTolerance kNearlySameRun{0.02f, false};

constexpr unsigned kHoldFlag = 1u << 12;   // see playerTrace

// Objects that follow the player remember where he was.
constexpr int kFollowPlayerY = 1814;
constexpr int kAdvancedFollow = 3016;

MergePoint::Player mergePlayer(PlayerObject* player) {
    auto const t = playerTrace(player);
    MergePoint::Player p{t.x, t.y, static_cast<float>(t.yVel), t.rotation, t.size, t.speed, t.flags & ~kHoldFlag, 0};
    unsigned bit = 1;
    for (bool const on : {(t.flags & kHoldFlag) != 0, player->m_jumpBuffered, player->m_stateRingJump, player->m_touchedRing,
             player->m_touchedCustomRing, player->m_touchedPad}) {
        if (on) p.now |= bit;
        bit <<= 1;
    }
    return p;
}

MergePoint mergePoint(PlayLayer* play, Session const& s) {
    MergePoint point;
    if (play->m_player1) point.p1 = mergePlayer(play->m_player1);
    point.dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (point.dual) point.p2 = mergePlayer(play->m_player2);
    point.camX = play->m_gameState.m_cameraPosition.x;
    point.camY = play->m_gameState.m_cameraPosition.y;
    point.events = s.merge.events;
    point.path = s.trialPath;
    return point;
}

bool strictRun() {
    return pathTolerance() <= 0.f;
}

// The samples of Deep Count, not a window that is shown as it is.
bool sampleRun(Session const& s) {
    return s.deepMode && !strictRun();
}

} // namespace

// A trigger did something. Runs whose triggers fired at other times are never the same.
void noteLevelEvent(int kind, int id) {
    auto& s = Session::get();
    if (!s.isAnalyzing() || s.liveSim) return;
    auto const what = static_cast<uint64_t>(kind) << 32 | static_cast<uint32_t>(id);
    s.merge.events = mixHash(mixHash(s.merge.events, static_cast<uint64_t>(currentTick(PlayLayer::get()))), what);
}

void noteBaselinePoint(PlayLayer* play, Session& s, int tick) {
    if (s.lastInjectedTick < 0) s.merge.events = 0;
    if (tick < 0) return;
    auto const at = static_cast<size_t>(tick);
    if (s.merge.baselineEvents.size() <= at) s.merge.baselineEvents.resize(at + 1);
    s.merge.baselineEvents[at] = s.merge.events;
    if (tick % RunMerges::kEvery != 0) return;
    auto const index = at / RunMerges::kEvery;
    if (s.merge.baseline.size() <= index) s.merge.baseline.resize(index + 1);
    s.merge.baseline[index] = mergePoint(play, s);
}

void startMerging(PlayLayer* play, Session& s) {
    auto& m = s.merge;
    m.runs.clear();
    m.nearly.clear();
    m.index = std::string::npos;
    m.home.clear();
    for (auto const& e : s.source.events) m.home.push_back(e.tick);
    m.wholeWay = false;
    if (!play || !play->m_objects) return;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        if (object->m_objectID == kFollowPlayerY || object->m_objectID == kAdvancedFollow) m.wholeWay = true;
    }
}

// The inputs of the next run are known and in order.
void prepareMerging(Session& s) {
    auto& left = s.merge.left;
    left.assign(s.currentTrial.size() + 1, static_cast<uint64_t>(s.immunePlayer) + 1);
    for (size_t i = s.currentTrial.size(); i-- > 0;) {
        auto const& e = s.currentTrial[i];
        auto const what = static_cast<uint64_t>(e.button) << 3 | (e.down ? 4u : 0u) | (e.player1 ? 2u : 0u) | (e.cbf ? 1u : 0u);
        auto const hash = mixHash(mixHash(left[i + 1], static_cast<uint64_t>(e.tick)), what);
        left[i] = mixHash(hash, e.cbf ? static_cast<uint64_t>(std::llround(e.frac * 1e9)) : 0);
    }
}

// How a run ends that is already known; ends taken over from nearly the same runs only count for samples.
std::optional<RunOutcome> knownRun(Session const& s, KnownRuns::Key const& key, bool strict) {
    if (auto const known = s.knownRuns.find(key, strict, s.trialEndTick)) return known;
    if (!s.deepMode || strict) return std::nullopt;
    return s.merge.nearly.find(key, false, s.trialEndTick);
}

// The current run is over: the next ones like it need not run.
void keepRunOutcome(Session& s) {
    if (!s.trialEnded || s.trialKey.empty()) return;
    auto& m = s.merge;
    bool const strict = strictRun();
    bool const sample = sampleRun(s);
    // A strict run also tells how it ends when near the path is enough.
    std::optional<RunOutcome> loose;
    if (strict) {
        if (m.looseTick >= 0) loose = RunOutcome{RunOutcome::End::Rejoined, m.looseTick};
        else loose = m.met ? m.loose : s.trialEnded;
    }
    auto const keep = [&](KnownRuns& runs, KnownRuns::Key const& key) {
        runs.note(key, strict, *s.trialEnded);
        if (loose) runs.note(key, false, *loose);
    };
    keep(sample && m.met ? m.nearly : s.knownRuns, s.trialKey);
    if (!m.twin.empty()) keep(sample ? m.nearly : s.knownRuns, m.twin);
}

// The same clicks were run before in this count: takes the outcome from there.
bool takeKnownRun(Session& s) {
    if (s.liveSim || !s.source.hits.empty()) return false;
    auto& m = s.merge;
    if (m.index != s.activeTrial.index) {
        m.runs.clear();
        m.nearly.clear();
        m.index = s.activeTrial.index;
    }
    m.twin.clear();
    m.met = false;
    m.looseSince = m.looseTick = -1;
    m.loose.reset();
    bool const strict = strictRun();
    auto known = knownRun(s, s.trialKey, strict);
    if (!known) {
        auto twin = m.runs.twin(s.trialKey, m.home, !sampleRun(s));
        if (twin.key == s.trialKey) return false;
        m.twin = std::move(twin.key);
        known = knownRun(s, m.twin, strict);
        if (!known) return false;
        for (auto const path : twin.paths) {
            if (path != 0) known->path = mixHash(path, known->path);
        }
    }
    bool const died = known->end == RunOutcome::End::Died;
    s.pendingOutcome = died ? ProbeOutcome::Died : ProbeOutcome::Survived;
    if (died) {
        s.lastProbeDeathTick = known->tick;
        s.lastDeathP2 = known->player2;
        s.lastProbeKiller = known->killer;
        s.trialPath = known->path;
    }
    s.trialNear = known->end == RunOutcome::End::Rejoined && !strict;
    return true;
}

// Stops the current run once an earlier one was in the same state with the same clicks left.
void mergeRuns(PlayLayer* play, Session& s, int tick) {
    if (s.verifyingCheckpoint || !s.source.hits.empty() || s.pendingOutcome != ProbeOutcome::None ||
        s.pendingReset != Session::PendingReset::None) return;
    auto& m = s.merge;
    if (s.lastInjectedTick < 0) {
        // The run begins here, still as the baseline replay was.
        auto const at = static_cast<size_t>(std::max(0, tick));
        m.events = at < m.baselineEvents.size() ? m.baselineEvents[at] : 0;
        m.held = 0;
        m.heldAt = 0;
        m.runs.begin(s.trialKey);
    }
    if (tick % RunMerges::kEvery != 0 || s.replayCursor >= m.left.size()) return;
    for (; m.heldAt < s.replayCursor; ++m.heldAt) {
        auto const& e = s.currentTrial[m.heldAt];
        unsigned const bit = 1u << ((e.button & 7) * 2 + (e.player1 ? 1 : 0));
        m.held = e.down ? m.held | bit : m.held & ~bit;
    }
    auto const now = mergePoint(play, s);
    uint64_t const rest = mixHash(m.left[s.replayCursor], m.held);
    bool const strict = strictRun();
    bool const sample = sampleRun(s);

    std::optional<RunOutcome> known;
    auto const met = m.runs.meet(tick, rest, now, sample ? kNearlySameRun : kSameRun, m.baseline, m.wholeWay,
        [&](KnownRuns::Key const& key) { return (known = knownRun(s, key, strict)).has_value(); });
    if (!met.key) {
        m.runs.add(tick, rest, now);
        return;
    }
    // The clicks after a correction are looked for once per way: a different way stays a different one.
    bool const sameWay = met.path == now.path;
    if (!sameWay) known->path = mixHash(now.path, known->path);
    m.met = true;
    if (strict) m.loose = s.knownRuns.find(*met.key, false, s.trialEndTick);
    m.runs.same(tick - s.activeOffset(), s.trialKey, *met.key, m.home, sameWay ? 0 : now.path, !sample);

    bool const died = known->end == RunOutcome::End::Died;
    s.trialEnded = known;
    s.trialNear = known->end == RunOutcome::End::Rejoined && !strict;
    if (died) {
        s.lastProbeDeathTick = known->tick;
        s.lastDeathP2 = known->player2;
        s.lastProbeKiller = known->killer;
        s.trialPath = known->path;
    }
    s.pendingOutcome = died ? ProbeOutcome::Died : ProbeOutcome::Survived;
    s.pendingReset = Session::PendingReset::Level;
}

} // namespace tc
