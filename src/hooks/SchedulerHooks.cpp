// Hooks of the scheduler: counting faster than real time.

#include "../App.hpp"
#include <Geode/modify/CCScheduler.hpp>

namespace tc {

namespace {

// Wall-clock budget of one render frame while the analysis runs sped up: four drawn frames a second, the rest of
// the time goes to the count.
constexpr std::chrono::milliseconds kSpeedUpFrameBudget{250};

// Largest slice of game time given to one scheduler update while counting.
constexpr double kSpeedUpChunkSeconds = 0.05;

// Live Counter: game time per scheduler update inside the synchronous simulation.
constexpr float kLiveChunkSeconds = 0.1f;

// Live Counter: the simulation is abandoned if it takes longer than this.
constexpr std::chrono::milliseconds kLiveMaxWall{3000};

} // namespace

// Death Tracker saves every death as a run of the player. A count has thousands of them: the file of the level grows
// until each pause hangs.
void syncDeathTracker() {
    static bool muted = false;
    auto const& s = Session::get();
    bool const mute = s.drivesInput() || s.liveSim || s.liveRestorePending;
    if (mute == muted) return;
    muted = mute;
    auto* mod = Loader::get()->getLoadedMod("elohmrow.death_tracker");
    if (!mod) return;
    for (auto* hook : mod->getHooks()) {
        auto const name = hook->getDisplayName();
        if (name != "PlayLayer::resetLevel" && name != "PlayLayer::destroyPlayer" && name != "PlayLayer::levelComplete" &&
            name != "PlayLayer::postUpdate") continue;
        if ((mute ? hook->disable() : hook->enable()).isErr())
            log::warn("Death Tracker: {} could not be switched {}", name, mute ? "off" : "on");
    }
}

} // namespace tc

using namespace tc;

// Runs a reset the analysis asked for, outside of any physics step.
void performPendingReset() {
    auto& s = Session::get();
    if (s.pendingReset == Session::PendingReset::None) return;
    auto const kind = s.pendingReset;
    s.pendingReset = Session::PendingReset::None;
    auto* play = PlayLayer::get();
    if (!play || !s.drivesInput()) return;
    if (kind == Session::PendingReset::FromStart) play->resetLevelFromStart();
    else play->resetLevel();
    if (s.stage == Stage::BaselineReplay && s.checkpoints.empty()) hideDecoration(play);
}

class $modify(TCScheduler, CCScheduler) {
    // Runs the live simulation to the end inside this single frame.
    void runLiveSim() {
        auto& s = Session::get();
        auto const started = std::chrono::steady_clock::now();
        while (s.liveSim && s.isAnalyzing()) {
            performPendingReset();
            CCScheduler::update(kLiveChunkSeconds);
            if (std::chrono::steady_clock::now() - started > kLiveMaxWall) {
                abortLive("the simulation took too long");
                break;
            }
        }
        if (s.liveSim) abortLive("the simulation stopped unexpectedly");
    }

    void update(float dt) {
        auto& s = Session::get();

        catchMissedDeath(PlayLayer::get());
        performPendingReset();
        if (s.stage == Stage::Recording && liveMode()) tryStartLive();
        syncDeathTracker();
        if (s.liveSim) {
            this->runLiveSim();
            restoreLive(PlayLayer::get());
            syncDeathTracker();
            CCScheduler::update(dt);
            return;
        }
        if (s.liveRestorePending) restoreLive(PlayLayer::get());

        using Clock = std::chrono::steady_clock;
        static Clock::time_point lastFrame;
        auto const frameStart = Clock::now();
        bool const training = s.trainingFastForward();
        auto* level = PlayLayer::get();
        // Paused: the count waits and the game runs at its normal frame rate.
        if ((!s.isAnalyzing() && !training) || pauseMenuOpen(level)) {
            lastFrame = frameStart;
            if (float const part = untilRespawn(level, dt); part < dt) {
                CCScheduler::update(part);
                repeatDueRespawn(PlayLayer::get());
                dt -= part;
            }
            CCScheduler::update(dt);
            return;
        }

        // The game time of this rendered frame is its real length times the speed.
        auto const deadline = frameStart + kSpeedUpFrameBudget;
        double const real = std::min(1.0, std::max(std::chrono::duration<double>(frameStart - lastFrame).count(), static_cast<double>(dt)));
        lastFrame = frameStart;

        double const speed = std::clamp(static_cast<double>(cfg::real("count-speed")), 1.0, 100000.0);
        double total = real * speed;
        if (training) {
            // Up to the hand-over and no further: the player takes it from there.
            auto* play = PlayLayer::get();
            double const left = play ? static_cast<double>(s.training.stopTick - currentTick(play)) / cfg::rawTps() : 0.0;
            total = std::clamp(left, 1.0 / cfg::rawTps(), total);
        }
        int const chunks = std::max(1, static_cast<int>(std::ceil(total / kSpeedUpChunkSeconds)));
        float const chunkDt = static_cast<float>(total / static_cast<double>(chunks));

        for (int i = 0; i < chunks; ++i) {
            catchMissedDeath(PlayLayer::get());
            performPendingReset();
            repeatDueRespawn(PlayLayer::get());
            s.extraChunk = i > 0;
            CCScheduler::update(untilRespawn(PlayLayer::get(), chunkDt));
            s.extraChunk = false;
            if (!(s.isAnalyzing() || s.trainingFastForward()) || Clock::now() >= deadline) break;
        }
        // Not while paused: the time estimate stands still then.
        if (auto* play = PlayLayer::get(); play && !pauseMenuOpen(play)) refreshCountingScreen(play);
    }
};
