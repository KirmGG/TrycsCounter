// Hooks of GJBaseGameLayer: inputs and physics steps.

#include "../App.hpp"
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/GJEffectManager.hpp>

using namespace tc;

namespace {

// J, S, D, H and F blocks: they only change how the player that touches them moves (a wave slides along blocks with D).
bool changesPlayerOnly(GameObject* object) {
    switch (object->m_objectID) {
        case 1755:   // D
        case 1813:   // J
        case 1829:   // S
        case 1859:   // H
        case 2866:   // F
            return true;
        default:
            return false;
    }
}

// A teleport whose target group has several objects picks one with a generator of its own, which cannot be seeded on
// every platform. So the group holds only the picked object while the game chooses.
struct OneTarget {
    CCArray* group = nullptr;
    unsigned count = 0;
    unsigned pick = 0;

    void choose(CCArray* objects, uint64_t random) {
        restore();
        group = objects;
        count = objects->count();
        pick = static_cast<unsigned>(random % count);
        std::swap(group->data->arr[0], group->data->arr[pick]);
        group->data->num = 1;
    }
    void restore() {
        if (!group) return;
        group->data->num = count;
        std::swap(group->data->arr[0], group->data->arr[pick]);
        group = nullptr;
    }
} g_oneTarget;

// Game time the steps of the current update were made for (other mods may change it on the way).
double g_stepTime = 0.0;

} // namespace

class $modify(TCBaseLayer, GJBaseGameLayer) {
    static void onModify(auto& self) {
        // Before Click Between Frames reads the queued real inputs.
        (void)self.setHookPriority("GJBaseGameLayer::getModifiedDelta", Priority::First);
    }

    // Area triggers with variance read random numbers the game draws once per loaded level. Always the ones of the first
    // level after the game starts: a saved run then meets the same level again.
    bool init() {
        if (!GJBaseGameLayer::init()) return false;
        uint64_t state = 0;
        for (auto& value : m_varianceValues) {
            state = state * 0x343fd + 0x269ec3;
            value = static_cast<float>(state >> 16 & 0x7fff) / 32767.f * 2.f - 1.f;
        }
        return true;
    }

    void addToSection(GameObject* object) {
        if (holdBackDecoration(this, object)) return;
        GJBaseGameLayer::addToSection(object);
    }

    // Measures the TPS the game runs at: its steps per second of the time the steps were made for.
    void update(float dt) {
        bool const play = static_cast<GJBaseGameLayer*>(PlayLayer::get()) == this;
        if (play && Session::get().training.waitHold) {
            // Training a release: the game stands still until the player holds the button. That press is not a click.
            for (auto const& command : m_queuedButtons)
                trainingInput(command.m_isPush, static_cast<int>(command.m_button), !command.m_isPlayer2);
            m_queuedButtons.clear();
            return;
        }
        g_stepTime = dt;
        int const before = m_tickIndex;
        // A trial can end in the middle of an update: its steps would read as a lower TPS.
        bool const trial = Session::get().stage == Stage::Probing;
        GJBaseGameLayer::update(dt);
        if (play && !trial) noteGameUpdate(m_tickIndex - before, static_cast<float>(g_stepTime), m_gameState.m_timeWarp);
    }

    // Trials are not seen or heard: colours, gradients, shaders and sound levels wait
    void updateLevelColors() {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateLevelColors();
    }

    void updateGradientLayers() {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateGradientLayers();
    }

    void updateShaderLayer(float dt) {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateShaderLayer(dt);
    }

    void updateGuideArt() {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateGuideArt();
    }

    void updateProximityVolumeEffects() {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateProximityVolumeEffects();
    }

    void updateAudioVisualizer() {
        if (Session::get().runsUnseen()) return;
        GJBaseGameLayer::updateAudioVisualizer();
    }

    // While the mod drives the input.
    double getModifiedDelta(float dt) {
        auto* play = PlayLayer::get();
        if (play && static_cast<GJBaseGameLayer*>(play) == this && Session::get().drivesInput())
            m_queuedButtons.clear();
        g_stepTime = GJBaseGameLayer::getModifiedDelta(dt);
        return g_stepTime;
    }

    // Live Counter trajectory simulation: no side effects on the level
    // Gravity changes of a copy turn only the copy, without the level effects.
    void flipGravity(PlayerObject* player, bool flip, bool noEffects) {
        if (Session::get().trajSimulating) {
            if (player) player->flipGravity(flip, true);
            return;
        }
        GJBaseGameLayer::flipGravity(player, flip, noEffects);
    }

    // Make Hitborders: a teleport moves a copy far in one step, and that is allowed.
    void teleportPlayer(TeleportPortalObject* object, PlayerObject* player) {
        auto& s = Session::get();
        if (s.trajSimulating && player == s.trajSim.data()) s.trajJumped = true;
        if (object && !object->m_orangePortal && object->m_targetGroupID > 0) {
            auto* group = this->getGroup(object->m_targetGroupID);
            auto const random = group && group->count() > 1 ? recordedRandom(PlayLayer::get(), 2) : std::nullopt;
            if (random) g_oneTarget.choose(group, *random);
        }
        GJBaseGameLayer::teleportPlayer(object, player);
        g_oneTarget.restore();
    }

    // Make Hitborders: copies cannot click while an options trigger locked the controls.
    void processOptionsTrigger(GameOptionsTrigger* trigger) {
        GJBaseGameLayer::processOptionsTrigger(trigger);
        if (trigger && Session::get().borderMode)
            noteOptionsTrigger(trigger->m_disableP1Controls, trigger->m_disableP2Controls, currentTick(this));
    }

    // A copy never fires the level's event triggers.
    void gameEventTriggered(GJGameEvent event, int material, int playerID) {
        // The teleport's own event may run triggers that need its whole target group.
        g_oneTarget.restore();
        if (Session::get().trajSimulating) return;
        GJBaseGameLayer::gameEventTriggered(event, material, playerID);
    }

    // A press that toggles or spawns a group at once: maybe an anti-CBF click.
    void toggleGroupTriggered(int group, bool activate, GdVector<int> const& remapKeys, int triggerID, int controlID) {
        noteReaction();
        noteLevelEvent(activate ? 1 : 2, group);
        GJBaseGameLayer::toggleGroupTriggered(group, activate, remapKeys, triggerID, controlID);
    }

    void spawnGroup(int group, bool ordered, double delay, GdVector<int> const& remapKeys, int triggerID, int controlID) {
        noteReaction();
        noteLevelEvent(3, group);
        GJBaseGameLayer::spawnGroup(group, ordered, delay, remapKeys, triggerID, controlID);
    }

    void updateCounters(int itemID, int value) {
        noteLevelEvent(4, itemID);
        noteLevelEvent(5, value);
        GJBaseGameLayer::updateCounters(itemID, value);
    }

    void processAreaActions(float dt, bool visibleFrame) {
        NearBlocks const blocks(this);
        GJBaseGameLayer::processAreaActions(dt, visibleFrame);
    }

    int checkCollisions(PlayerObject* player, float dt, bool ignoreDamage) {
        // Without damage: CBF between the parts of a split step, which goes on.
        if (!ignoreDamage && player && (player == m_player1 || player == m_player2))
            Session::get().stepOpen[player == m_player1 ? 0 : 1] = false;
        return GJBaseGameLayer::checkCollisions(player, dt, ignoreDamage);
    }

    // Copies collide with blocks, hazards, slopes, orbs (dash orbs too), pads, gravity portals and letter blocks.
    void collisionCheckObjects(PlayerObject* player, GdVector<GameObject*>* objects, int count, float dt) {
        auto& s = Session::get();
        if (!s.trajSimulating || !objects) {
            GJBaseGameLayer::collisionCheckObjects(player, objects, count, dt);
            return;
        }
        GdVector<GameObject*> kept;
        kept.reserve(static_cast<size_t>(std::max(count, 0)));
        for (int i = 0; i < count && static_cast<size_t>(i) < objects->size(); ++i) {
            auto* object = objects->at(static_cast<size_t>(i));
            if (!object) continue;
            if (changesPlayerOnly(object)) {
                kept.push_back(object);
                continue;
            }
            bool interactive = false;
            switch (object->m_objectType) {
                case GameObjectType::Solid:
                case GameObjectType::Hazard:
                case GameObjectType::AnimatedHazard:
                case GameObjectType::Slope:
                    break;
                case GameObjectType::YellowJumpPad:
                case GameObjectType::PinkJumpPad:
                case GameObjectType::RedJumpPad:
                case GameObjectType::GravityPad:
                case GameObjectType::YellowJumpRing:
                case GameObjectType::PinkJumpRing:
                case GameObjectType::RedJumpRing:
                case GameObjectType::GravityRing:
                case GameObjectType::GreenRing:
                case GameObjectType::DropRing:
                case GameObjectType::CustomRing:
                case GameObjectType::DashRing:
                case GameObjectType::GravityDashRing:
                case GameObjectType::InverseGravityPortal:
                case GameObjectType::NormalGravityPortal:
                case GameObjectType::GravityTogglePortal:
                    interactive = true;
                    break;
                // Make Hitborders only: these can leave effects on the level, which the counting screen covers.
                case GameObjectType::SpiderOrb:
                case GameObjectType::SpiderPad:
                case GameObjectType::TeleportOrb:
                case GameObjectType::TeleportPortal:
                    if (!s.borderMode) continue;
                    interactive = true;
                    break;
                default:
                    continue;
            }
            if (interactive) {
                auto* enhanced = typeinfo_cast<EnhancedGameObject*>(object);
                if (!enhanced) continue;
                if (!s.simSavedFlags.contains(enhanced)) {
                    s.simSavedFlags[enhanced] = {enhanced->m_activated, enhanced->m_activatedByPlayer1, enhanced->m_activatedByPlayer2};
                    ActivationFlags flags{false, false, false};
                    if (s.simRunFlags) {
                        if (auto const it = s.simRunFlags->find(enhanced); it != s.simRunFlags->end()) flags = it->second;
                    }
                    enhanced->m_activated = flags[0];
                    enhanced->m_activatedByPlayer1 = flags[1];
                    enhanced->m_activatedByPlayer2 = flags[2];
                }
            }
            kept.push_back(object);
        }
        GJBaseGameLayer::collisionCheckObjects(player, &kept, static_cast<int>(kept.size()), dt);
    }

    void handleButton(bool down, int button, bool isPlayer1) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        bool const isPlayLayer = play && static_cast<GJBaseGameLayer*>(play) == this;

        if (isPlayLayer && s.drivesInput()) {
            // Real input is blocked, only the recorded one may pass.
            if (!s.injecting) return;
            return GJBaseGameLayer::handleButton(down, button, isPlayer1);
        }

        if (isPlayLayer && !trainingInput(down, button, isPlayer1)) return;
        if (isPlayLayer && s.stage == Stage::Recording) recordInput(this, down, button, isPlayer1);
        if (isPlayLayer && !s.drivesInput() && !s.liveSim) noteAttemptInput(this, down, button, isPlayer1);
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }

    void processCommands(float dt, bool isHalfTick, bool isLastTick) {
        auto& s = Session::get();
        auto* play = PlayLayer::get();
        bool const isPlayLayer = play && static_cast<GJBaseGameLayer*>(play) == this;
        bool const driving = isPlayLayer && s.drivesInput();
        if (isPlayLayer) s.stepOpen = {true, true};

        // Resets wait for the end of the rendered frame (performPendingReset).
        if (driving && s.startFromBeginning) {
            s.startFromBeginning = false;
            s.pendingReset = Session::PendingReset::FromStart;
        }
        if (driving && s.pendingReset != Session::PendingReset::None) {
            GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);
            return;
        }

        if (isPlayLayer) {
            seedRandom(play);
            refreshCheckpoints(play);
            settleOnCheckpoint(play);
        }
        if (isPlayLayer && s.stage == Stage::Recording) {
            int const now = currentTick(this);
            rollCbfStep(s, now);
            syncHeldButtons(play, s, now);
            liveStep(play, now);
        }
        if (driving && !s.liveSim) applyStateFixes(play, s, currentTick(this));
        if (isPlayLayer) {
            int const now = currentTick(this);
            if (s.stage == Stage::Recording) {
                tracePlayer(play, s.trace, now);
            } else if (s.stage == Stage::BaselineReplay) {
                noteBaselinePoint(play, s, now);
                traceBaseline(play, s, now);
                if (s.borderMode) {
                    recordBorderBaseline(play, s, now);
                    stepBorderSearch(play, now);
                }
            } else if (s.stage == Stage::Probing && !s.liveSim) {
                noteTrialPath(play, s, now);
                noteFindStep(play, now);
                verifyTrialPrefix(play, s, now);
                checkConvergence(play, s, now);
                mergeRuns(play, s, now);
            }
        }

        if (driving) injectDueInputs(play, this, s);
        else if (isPlayLayer) pressHeldAfterRespawn(play);

        GJBaseGameLayer::processCommands(dt, isHalfTick, isLastTick);

        if (!driving) return;
        int const tick = currentTick(this);
        bool const alive = m_player1 && !m_player1->m_isDead;
        // Reaching the end portal counts as reaching the end of the run.
        bool const atEnd = m_levelEndAnimationStarted;

        if (s.stage == Stage::BaselineReplay) {
            if (alive && (tick >= s.source.endTick || atEnd)) {
                if (acceptBaseline(s)) startProbing(s);
                s.pendingReset = Session::PendingReset::Level;
            } else if (alive && !s.liveSim && offsetIsWrong(s)) {
                rejectOffset(s, tick);
                if (s.isAnalyzing()) s.pendingReset = Session::PendingReset::Level;
            }
        } else if (s.stage == Stage::Probing) {
            // Not when its checkpoint was just rejected: the try did not run yet.
            if (alive && s.pendingOutcome == ProbeOutcome::None && s.pendingReset == Session::PendingReset::None &&
                (tick >= s.trialEndTick || tick >= s.trialHitLimit || atEnd)) {
                s.trialEnded = RunOutcome{RunOutcome::End::Lived, atEnd ? std::numeric_limits<int>::max() : tick, false};
                s.pendingOutcome = ProbeOutcome::Survived;
                s.pendingReset = Session::PendingReset::Level;
            }
        } else if (s.stage == Stage::Replay) {
            if (s.source.endKind != RunEnd::Completed && tick >= s.source.endTick) {
                s.stage = Stage::Idle;
                Notification::create("Replay finished", NotificationIcon::Success)->show();
            }
        }
    }
};

// Delayed spawn triggers run at the start of a step, before its commands: their random comes first.
class $modify(TCEffectManager, GJEffectManager) {
    void updateSpawnTriggers(float dt) {
        if (auto* play = PlayLayer::get(); play && play->m_effectManager == this) seedRandom(play, 1);
        GJEffectManager::updateSpawnTriggers(dt);
    }
};
