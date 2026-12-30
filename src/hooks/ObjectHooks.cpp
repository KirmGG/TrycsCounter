// Hooks of players and objects, and the reaction to display settings.

#include "../App.hpp"
#include "../BlockSpread.hpp"
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/HardStreak.hpp>
#include <Geode/modify/CCMotionStreak.hpp>
#include <Geode/modify/CCParticleSystem.hpp>
#include <Geode/modify/FMODAudioEngine.hpp>
#include <Geode/modify/ArtTriggerGameObject.hpp>
#include <Geode/modify/EffectGameObject.hpp>
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/TriggerControlGameObject.hpp>

// On iOS these two have a check for their destructor that does not compile (2.2091 bindings). Only the check is off.
#pragma push_macro("GEODE_APPLY_MODIFY_FOR_FUNCTION_ERROR_UNHOOKABLE")
#undef GEODE_APPLY_MODIFY_FOR_FUNCTION_ERROR_UNHOOKABLE
#define GEODE_APPLY_MODIFY_FOR_FUNCTION_ERROR_UNHOOKABLE(...)
#include <Geode/modify/TransformTriggerGameObject.hpp>
#include <Geode/modify/TimerTriggerGameObject.hpp>
#pragma pop_macro("GEODE_APPLY_MODIFY_FOR_FUNCTION_ERROR_UNHOOKABLE")

using namespace tc;

// Ours runs innermost, so while recording it sees every sub-step CBF makes.

class $modify(TCPlayer, PlayerObject) {
    static void onModify(auto& self) {
        (void)self.setHookPriority("PlayerObject::update", Priority::VeryLate);
        (void)self.setHookPriority("PlayerObject::updateRotation", Priority::VeryLate);
    }

    // Pausing and resuming let go of the buttons without an input: a replay would miss its release and die.
    void releaseAllButtons() {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        if (s.pausing && s.drivesInput() && play && (this == play->m_player1 || this == play->m_player2)) return;
        PlayerObject::releaseAllButtons();
    }

    // Make Hitborders: a spider jump moves a copy far in one step, and that is allowed.
    void spiderTestJump(bool dynamic) {
        auto& s = Session::get();
        if (s.trajSimulating && this == s.trajSim.data()) s.trajJumped = true;
        PlayerObject::spiderTestJump(dynamic);
    }

    void update(float dt) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        bool const isP1 = play && this == play->m_player1;
        if (!play || s.cbfMidStep || (!isP1 && this != play->m_player2) || !s.stepOpen[isP1 ? 0 : 1]) {
            PlayerObject::update(dt);
            return;
        }

        // A decided trial waits for its reset: its players need not move any more.
        if (s.isAnalyzing() && !s.liveSim && s.pendingReset != Session::PendingReset::None) return;

        int const tick = currentTick(play);
        if (isP1) {
            rollCbfStep(s, tick);
            s.cbfSplitP1 = false;
            s.cbfSplitP2 = false;
            s.cbfSplitTick = std::numeric_limits<int>::min();
            if (s.drivesInput() && replayCbfStep(play, this, dt, tick)) return;
        } else if (s.drivesInput() && s.cbfSplitTick == tick) {
            // Player 2 was already stepped inside the split update of player 1, as CBF does.
            return;
        }

        float const stepDt = s.drivesInput() ? replayStepDt(s, tick, isP1, dt) : dt;
        PlayerObject::update(stepDt);
        if (isP1) s.cbfAcc1 += stepDt;
        else s.cbfAcc2 += stepDt;
    }

    // Live Counter trajectory simulation: no side effects
    void playSpiderDashEffect(CCPoint from, CCPoint to) {
        if (Session::get().trajSimulating) return;
        PlayerObject::playSpiderDashEffect(from, to);
    }

    // The explosion and the spawn rings of a trial.
    void playerDestroyed(bool noEffects) {
        PlayerObject::playerDestroyed(noEffects || Session::get().runsUnseen());
    }

    void playSpawnEffect() {
        if (Session::get().runsUnseen()) return;
        PlayerObject::playSpawnEffect();
    }

    void incrementJumps() {
        if (Session::get().trajSimulating) return;
        PlayerObject::incrementJumps();
    }

    // After a split step the game rotates the player by the last sub-step only and keeps the position from
    // before the step.
    void updateRotation(float dt) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        if (play && !s.cbfMidStep && s.drivesInput()) {
            if (this == play->m_player1 && s.cbfSplitP1) {
                PlayerObject::updateRotation(s.cbfRotDelta);
                m_lastPosition = s.cbfP1Pos;
                return;
            }
            if (this == play->m_player2 && s.cbfSplitP2) {
                PlayerObject::updateRotation(s.cbfRotDelta);
                m_lastPosition = s.cbfP2Pos;
                return;
            }
        }
        PlayerObject::updateRotation(dt);
    }
};

class $modify(TCHardStreak, HardStreak) {
    void addPoint(CCPoint point) {
        if (Session::get().trajSimulating || Session::get().runsUnseen()) return;
        HardStreak::addPoint(point);
    }

    void updateStroke(float dt) {
        if (Session::get().runsUnseen()) return;
        HardStreak::updateStroke(dt);
    }
};

class $modify(TCMotionStreak, CCMotionStreak) {
    void update(float dt) {
        if (Session::get().runsUnseen()) return;
        CCMotionStreak::update(dt);
    }
};

class $modify(TCParticles, CCParticleSystem) {
    void update(float dt) {
        if (Session::get().runsUnseen()) return;
        CCParticleSystem::update(dt);
    }
};

class $modify(TCAudio, FMODAudioEngine) {
    // Every trial starts with a checkpoint, and the game then looks for its place in the song again.
    void loadAudioState(FMODAudioState& state) {
        if (Session::get().runsUnseen()) return;
        FMODAudioEngine::loadAudioState(state);
    }

    // Once per drawn frame is enough.
    void update(float dt) {
        if (Session::get().extraChunk && Session::get().runsUnseen()) return;
        FMODAudioEngine::update(dt);
    }
};

// The default frame window limit was 17 before 0.4.1, and Geode keeps it like a choice: an untouched 17 becomes 12.
$on_mod(Loaded) {
    auto* mod = Mod::get();
    if (mod->getSavedValue<bool>("limit-12", false)) return;
    mod->setSavedValue("limit-12", true);
    if (mod->getSettingValue<int64_t>("max-display-window") == 17) mod->setSettingValue<int64_t>("max-display-window", 12);
}

// Display settings changed in the middle of a level: the counter and the markers are built again.
$on_mod(Loaded) {
    auto redraw = [] {
        Loader::get()->queueInMainThread([] {
            auto* play = PlayLayer::get();
            auto& s = Session::get();
            if (!play || s.isAnalyzing()) return;
            refreshDisplay(play);
        });
    };
    listenForSettingChanges<std::string>("hud-side", [redraw](std::string) { redraw(); });
    for (auto const* key : {"three-digits-below", "two-digits-below", "one-digit-below"})
        listenForSettingChanges<double>(key, [redraw](double) { redraw(); });
}

class $modify(TCEffectObject, EffectGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, GdVector<int> const* remapKeys) {
        if (Session::get().trajSimulating) return;
        if (layoutBlocksTrigger(this)) return;
        noteLevelEvent(0, m_uniqueID);
        EffectGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};

// Background, ground and middleground changes load pictures and have a function of their own.
class $modify(TCArtTrigger, ArtTriggerGameObject) {
    void triggerObject(GJBaseGameLayer* layer, int uniqueID, GdVector<int> const* remapKeys) {
        if (layoutBlocksTrigger(this)) return;
        ArtTriggerGameObject::triggerObject(layer, uniqueID, remapKeys);
    }
};

// Triggers with a function of their own that change the level without toggling or spawning a group.
#define TC_NOTE_TRIGGER(Trigger)                                                                    \
    class $modify(Trigger) {                                                                        \
        void triggerObject(GJBaseGameLayer* layer, int uniqueID, GdVector<int> const* remapKeys) {  \
            noteLevelEvent(0, m_uniqueID);                                                          \
            Trigger::triggerObject(layer, uniqueID, remapKeys);                                     \
        }                                                                                           \
    };
TC_NOTE_TRIGGER(TransformTriggerGameObject)
TC_NOTE_TRIGGER(TriggerControlGameObject)
TC_NOTE_TRIGGER(TimerTriggerGameObject)
#undef TC_NOTE_TRIGGER

class $modify(TCGameObject, GameObject) {
    void playShineEffect() {
        if (Session::get().trajSimulating) return;
        GameObject::playShineEffect();
    }

    // Every attempt, replay and trial meets the blocks of an area trigger with variance at the same places.
    void resetObject() {
        GameObject::resetObject();
        m_varianceIndex = blockSpread(m_objectID, m_startPosition.x, m_startPosition.y);
    }
};
