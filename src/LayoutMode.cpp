// Layout mode while counting: decoration left out or hidden, visual-only triggers off. Also opens the level again in
// another look.

#include "App.hpp"
#include <unordered_map>
#include <unordered_set>

namespace tc {

namespace {

// Triggers that only change how the level looks.
bool isVisualTrigger(int id) {
    switch (id) {
    case 29: case 30: case 104: case 105: case 221: case 717: case 718: case 743: case 744:
    case 899: case 900: case 915:      // colour triggers (old and new)
    case 1006:                         // pulse
    case 1007:                         // alpha
    case 1520:                         // shake
    case 1818: case 1819:              // background effect on / off
    case 2903:                         // gradient
    case 2904: case 2905: case 2907: case 2909: case 2910: case 2911: case 2912: case 2913: case 2914:
    case 2915: case 2916: case 2917: case 2919: case 2920: case 2921: case 2922: case 2923: case 2924:   // shaders
    case 2999:                         // middleground config
    case 3009: case 3010:              // area fade and tint
    case 3029: case 3030: case 3031:   // background / ground / middleground change
    case 3608:                         // spawn particle
        return true;
    default:
        return false;
    }
}

} // namespace

bool layoutSkipsTrigger(int id) {
    return isVisualTrigger(id);
}

bool layoutBlocksTrigger(EffectGameObject* trigger) {
    auto const& s = Session::get();
    return s.layoutActive && s.isAnalyzing() && !s.liveSim && isVisualTrigger(trigger->m_objectID);
}

void hideDecoration(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || !play->m_objects || s.liveSim || s.layoutOff || s.layoutActive || !cfg::flag("layout-mode")) return;
    s.layoutHidden.clear();
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        if (!object || object->m_objectType != GameObjectType::Decoration || object->m_isTrigger) continue;
        if (typeinfo_cast<EffectGameObject*>(object)) continue;
        s.layoutHidden.push_back({object, object->m_isHide});
        object->m_isHide = true;
    }
    s.layoutActive = true;
}

namespace {

void restoreDecoration(PlayLayer* play) {
    auto& s = Session::get();
    (void)play;
    if (!s.layoutActive) return;
    for (auto& [object, hidden] : s.layoutHidden) {
        if (object) object->m_isHide = hidden;
    }
    s.layoutHidden.clear();
    s.layoutActive = false;
}

} // namespace

// A count opens the level without its decoration: the game keeps moving it even when it is hidden. What the game may still
// look up stays: the centre of a rotation, the target of a teleport and the like.

namespace {

// Fewer decoration objects than this are not worth opening the level twice.
constexpr int kWorthReopening = 300;

GJBaseGameLayer* g_building = nullptr;       // the level that is being built without decoration
std::vector<Ref<GameObject>> g_decoration;   // its decoration, not in the sections yet

// The game makes no-touch objects decoration too, but only after they are added.
bool isDecoration(GameObject* object) {
    return object && (object->m_objectType == GameObjectType::Decoration || object->m_isNoTouch) &&
        object->m_objectID != 44 &&   // practice checkpoint
        !object->m_isTrigger && !typeinfo_cast<EffectGameObject*>(object);
}

std::vector<int> groupsOf(GameObject* object) {
    std::vector<int> groups;
    for (int i = 0; object->m_groups && i < std::min<int>(object->m_groupCount, 10); ++i)
        groups.push_back(object->m_groups->at(static_cast<size_t>(i)));
    return groups;
}

template <class Groups>
CCArray* groupAt(Groups const& groups, int id) {
    return id > 0 && static_cast<size_t>(id) < groups.size() ? groups[static_cast<size_t>(id)] : nullptr;
}

// Triggers that do the same to every object of their target group: which objects are in it does not matter.
bool treatsAllAlike(int id) {
    switch (id) {
    case 901:    // move
    case 1346:   // rotate
    case 2067:   // scale
    case 1347:   // follow
    case 1814:   // follow player Y
    case 1049:   // toggle
    case 1268:   // spawn
    case 1616:   // stop
        return true;
    default:
        return isVisualTrigger(id);
    }
}

// Area triggers, and the ones that edit and stop them.
bool isAreaTrigger(int id) {
    return (id >= 3006 && id <= 3015) || id == 3024;
}

// Groups the game may read a place, a number of objects or an order from: they stay whole. `areaTargets`: also the ones
// that area triggers move.
std::unordered_set<int> wholeGroups(PlayLayer* play, bool areaTargets) {
    std::unordered_set<int> whole;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        auto* trigger = typeinfo_cast<EffectGameObject*>(object);
        if (!trigger) continue;
        whole.insert({trigger->m_centerGroupID, trigger->m_targetModCenterID, trigger->m_rotationTargetID});
        // A spawn trigger can put other groups in the place of these.
        if (auto* spawn = typeinfo_cast<SpawnTriggerGameObject*>(object)) {
            for (auto const& remap : spawn->m_remapObjects) whole.insert({remap.m_groupID, remap.m_oldGroupID, remap.m_chance});
        }
        if (treatsAllAlike(trigger->m_objectID) || (!areaTargets && isAreaTrigger(trigger->m_objectID))) continue;
        // Area triggers go through their group in order: only a group of nothing but decoration can go.
        auto* members = typeinfo_cast<EnterEffectObject*>(object) ? groupAt(play->m_groups, trigger->m_targetGroupID) : nullptr;
        bool onlyDecoration = members != nullptr;
        for (auto* member : CCArrayExt<GameObject*>(members)) onlyDecoration = onlyDecoration && isDecoration(member);
        if (!onlyDecoration) whole.insert(trigger->m_targetGroupID);
    }
    return whole;
}

// Keeps the order of the rest.
void removeAll(CCArray* array, std::unordered_set<CCObject*> const& objects) {
    if (!array) return;
    auto* data = array->data;
    unsigned kept = 0;
    for (unsigned i = 0; i < data->num; ++i) {
        auto* object = data->arr[i];
        if (objects.contains(object)) object->release();
        else data->arr[kept++] = object;
    }
    data->num = kept;
}

} // namespace

// Groups the game may read the place of an object from.
std::unordered_set<int> placeGroups(PlayLayer* play) {
    return wholeGroups(play, false);
}

bool worthLeavingOut(PlayLayer* play) {
    if (!cfg::flag("layout-mode") || !play->m_objects) return false;
    int count = 0;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) count += isDecoration(object);
    return count >= kWorthReopening;
}

// The decoration of a level built for a count waits until it is known which of it is needed.
bool holdBackDecoration(GJBaseGameLayer* layer, GameObject* object) {
    // The game makes the end portal itself, as decoration, and moves it at every reset.
    if (layer != g_building || !isDecoration(object) || object == layer->m_endPortal) return false;
    object->m_outerSectionIndex = -1;   // the game's mark for "in no section"; 0 would be the first one
    g_decoration.push_back(object);
    return true;
}

// All objects are there, and the game has not prepared their groups yet.
void leaveOutDecoration(PlayLayer* play) {
    if (play != g_building) return;
    g_building = nullptr;
    auto const decoration = std::exchange(g_decoration, {});
    auto const whole = wholeGroups(play, true);
    std::unordered_set<CCObject*> out;
    for (auto const& object : decoration) {
        bool needed = false;
        for (int id : groupsOf(object)) {
            auto* members = groupAt(play->m_groups, id);
            needed = needed || !members || members->count() == 1 || whole.contains(id) ||
                (play->m_parentGroupsDict && play->m_parentGroupsDict->objectForKey(id) == object.data());
        }
        if (!needed) out.insert(object.data());
    }
    // The only object of a group is its centre: a group that had several must not end up with one.
    std::unordered_map<int, int> leaving;
    for (bool again = true; again;) {
        again = false;
        leaving.clear();
        for (auto* object : out) {
            for (int id : groupsOf(static_cast<GameObject*>(object))) ++leaving[id];
        }
        for (auto const& [id, count] : leaving) {
            auto* members = groupAt(play->m_groups, id);
            if (static_cast<int>(members->count()) - count != 1) continue;
            for (auto* member : CCArrayExt<CCObject*>(members)) {
                if (out.erase(member) == 0) continue;
                again = true;
                break;
            }
        }
    }

    auto* leftOut = CCArray::create();   // stays alive as long as the level
    for (auto const& object : decoration) {
        if (out.contains(object.data())) leftOut->addObject(object);
        else play->addToSection(object);
    }
    play->setUserObject("left-out"_spr, leftOut);
    removeAll(play->m_objects, out);
    for (auto const& [id, count] : leaving) {
        removeAll(groupAt(play->m_groups, id), out);
        removeAll(groupAt(play->m_staticGroups, id), out);
        removeAll(groupAt(play->m_optimizedGroups, id), out);
    }
}

// Opening the level again

namespace {

constexpr int kSetupScreenTag = 0x7F39;

// Black while the level is left and opened again.
void showSetupScreen(char const* text) {
    auto* overlay = OverlayManager::get();
    overlay->removeChildByTag(kSetupScreenTag, true);
    if (!text) return;
    auto const size = CCDirector::sharedDirector()->getWinSize();
    auto* screen = CCLayerColor::create({0, 0, 0, 255}, size.width, size.height);
    screen->setTag(kSetupScreenTag);
    if (auto* label = CCLabelBMFont::create(text, "bigFont.fnt")) {
        label->setScale(0.6f);
        label->setPosition(size / 2.f);
        screen->addChild(label);
    }
    // Never stays if the level does not open again.
    screen->runAction(CCSequence::create(CCDelayTime::create(10.f), CCRemoveSelf::create(), nullptr));
    overlay->addChild(screen);
}

// Opens the level again once GD has left it, with the Play button of the screen it went back to.
class Reopen : public CCObject {
public:
    Ref<GJGameLevel> level;
    std::function<void()> then;   // instead of opening the level
    int tries = 0;

    void run(float) {
        auto* director = CCDirector::sharedDirector();
        auto* scene = director->getRunningScene();
        if (!scene || typeinfo_cast<CCTransitionScene*>(scene)) return;
        if (++tries < 3) return;   // the screen settles first
        director->getScheduler()->unscheduleSelector(schedule_selector(Reopen::run), this);
        if (then) return std::exchange(then, nullptr)();
        if (auto* info = scene->getChildByType<LevelInfoLayer>(0)) return info->onPlay(nullptr);
        if (auto* edit = scene->getChildByType<EditLevelLayer>(0)) return edit->onPlay(nullptr);
        director->pushScene(CCTransitionFade::create(0.5f, levelScene(level)));
    }
};

// Out through the pause menu, the way the game leaves a level.
void quitLevel(PlayLayer* play) {
    if (!pauseMenuOpen(play)) play->pauseGame(false);
    auto* scene = CCDirector::sharedDirector()->getRunningScene();
    if (auto* pause = scene ? scene->getChildByType<PauseLayer>(0) : nullptr) pause->onQuit(nullptr);
    else play->onQuit();
}

// Practice mode and the Start Pos the player had chosen before the level was opened for a count.
void restoreChoices(PlayLayer* play) {
    auto& s = Session::get();
    if (auto* const start = runStart(play, s.startBefore); start != play->m_startPosObject) {
        setStartPos(play, start);
        play->resetLevelFromStart();
    }
    s.startPosSwapped = false;
    s.userStartPos = nullptr;
    if (std::exchange(s.practiceBefore, false) && !play->m_isPracticeMode) play->togglePracticeMode(true);
}

} // namespace

// Leaves the level and opens it again in another look, then calls `then`.
void reopenLevel(PlayLayer* play, LevelLook look, std::function<void(PlayLayer*)> then) {
    auto& s = Session::get();
    s.nextLook = look;
    s.afterReopen = std::move(then);
    if (s.reopening != Session::Reopening::No) return;   // it is being left already
    s.reopening = Session::Reopening::Leaving;
    if (look == LevelLook::Layout) showSetupScreen("Setting up layout mode");
    else if (look == LevelLook::Bare) showSetupScreen("Setting up the count");
    else if (s.levelLook == LevelLook::Bare) showSetupScreen("Back to the level");
    Ref<GJGameLevel> level = play->m_level;
    Loader::get()->queueInMainThread([level] {
        auto* play = PlayLayer::get();
        if (!play) return;
        quitLevel(play);
        onceSceneIsBack(level);
    });
}

// Once the screen behind a level or the run editor is there again: `then`, or the level opens.
void onceSceneIsBack(GJGameLevel* level, std::function<void()> then) {
    auto* reopen = new Reopen();
    reopen->autorelease();
    reopen->level = level;
    reopen->then = std::move(then);
    CCDirector::sharedDirector()->getScheduler()->scheduleSelector(
        schedule_selector(Reopen::run), reopen, 0.1f, kCCRepeatForever, 0.f, false);
}

void leaveLevelThen(PlayLayer*, std::function<void()> then) {
    Loader::get()->queueInMainThread([then = std::move(then)]() mutable {
        auto* play = PlayLayer::get();
        if (!play) return;
        quitLevel(play);
        onceSceneIsBack(nullptr, std::move(then));
    });
}

// Before a level is built.
void levelOpens(PlayLayer* play, GJGameLevel* level) {
    auto& s = Session::get();
    if (s.reopening == Session::Reopening::Leaving && saved::levelKeyOf(level) == s.levelKey) {
        s.reopening = Session::Reopening::Opened;
    } else {
        // Another level: what waited for this one is over.
        s.reopening = Session::Reopening::No;
        s.nextLook = LevelLook::Usual;
        s.afterReopen = nullptr;
        s.showWhenBack = nullptr;
        s.countInUsual = false;
    }
    s.levelLook = std::exchange(s.nextLook, LevelLook::Usual);
    g_decoration.clear();
    g_building = s.levelLook == LevelLook::Bare ? play : nullptr;
}

// Once the level opened again runs.
void runAfterReopen(PlayLayer* play) {
    auto& s = Session::get();
    if (s.reopening != Session::Reopening::Opened ||
        CCDirector::sharedDirector()->getRunningScene() != play->getParent()) return;
    s.reopening = Session::Reopening::No;
    Loader::get()->queueInMainThread([then = std::exchange(s.afterReopen, nullptr)] {
        if (auto* play = PlayLayer::get(); play && then) then(play);
        showSetupScreen(nullptr);
    });
}

// Opens the level in another look and counts the run there. Leaving the level forgets what belongs to the count, so
// that comes along.
void countReopened(PlayLayer* play, LevelLook look, RunRecord run, bool deep) {
    auto& s = Session::get();
    if (look == LevelLook::Bare) {
        auto* start = s.startPosSwapped ? s.userStartPos : play->m_startPosObject;
        s.startBefore = start ? start->getPositionX() : -1.f;
        s.practiceBefore = play->m_isPracticeMode;
    }
    reopenLevel(play, look, [look, deep, run = std::move(run), borders = s.borderMode, deepAfter = s.deepAfterCount,
        recount = s.recountPath, resume = s.resume](PlayLayer* play) {
        auto& s = Session::get();
        if (look == LevelLook::Usual) restoreChoices(play);
        s.borderMode = borders;
        s.deepAfterCount = deepAfter;
        s.recountPath = recount;
        s.resume = resume;
        auto const error = startAnalysis(play, run, deep);
        if (error.empty()) return;
        if (findingWindow()) return leaveFind(play, error);
        s.borderMode = false;
        s.deepAfterCount = false;
        s.recountPath.reset();
        s.resume.reset();
        leaveCountingScreen(play);
        afterCount([error] { showError(error); });
    });
}

// The baseline replay did not follow the attempt with the decoration switched off.
bool layoutFallback(Session& s, int leftAt) {
    if (s.levelLook == LevelLook::Bare) {
        log::warn("The replay did not follow the attempt without the decoration (raw tick {}); counting in the usual level",
            leftAt);
        s.countInUsual = true;
        if (s.source.fitClicks) fitReplayStarts(s);
        s.stage = Stage::Idle;   // nothing runs until the level is open again
        countReopened(PlayLayer::get(), LevelLook::Usual, s.source, s.deepMode);
        return true;
    }
    if (s.layoutLeftAt >= 0) {
        // The full level leaves the attempt at the same place: the decoration is not why.
        if (leftAt == s.layoutLeftAt) s.layoutOff = false;
        return false;
    }
    if (!s.layoutActive) return false;
    restoreDecoration(PlayLayer::get());
    s.layoutLeftAt = leftAt;
    s.layoutOff = true;
    s.baselineRetry = true;
    log::warn("Layout mode: the replay did not follow the attempt without decoration; counting with the full level");
    return true;
}

// Shows the level again, with its sound.
void leaveCountingScreen(PlayLayer* play) {
    auto& s = Session::get();
    s.nextCountQueued = false;
    overlay::setCountingScreen(play, false);
    muteAudio(false);
    waitForScreen(true);
    s.countInUsual = false;
    if (!play || s.levelLook != LevelLook::Bare) return;
    reopenLevel(play, LevelLook::Usual, [](PlayLayer* play) {
        restoreChoices(play);
        pauseLevel(play);
        if (auto const show = std::exchange(Session::get().showWhenBack, nullptr)) show();
    });
}

// Shows something once a count is over: on the paused level, as it usually looks.
void afterCount(std::function<void()> show) {
    auto& s = Session::get();
    if (s.reopening != Session::Reopening::No) {
        s.showWhenBack = std::move(show);
        return;
    }
    Loader::get()->queueInMainThread([show = std::move(show)] {
        auto* play = PlayLayer::get();
        if (!play) return;
        pauseLevel(play);
        show();
    });
}

// Undo everything the analysis changed in the game.
void endAnalysisEnvironment(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.nextCountQueued) leaveCountingScreen(play);
    s.injecting = false;
    s.pendingOutcome = ProbeOutcome::None;
    s.deepMode = false;
    s.immunePlayer = 0;
    s.borderMode = false;
    s.deepJobs.clear();
    s.deepJobActive = false;
    s.strictTrials = false;
    s.approach.clear();
    s.deepRebase.clear();
    resetBorderSearch();
    restoreDecoration(play);
    if (play && !s.wasPracticeMode && play->m_isPracticeMode) play->togglePracticeMode(false);
    restorePlayerStats(play);
}

} // namespace tc
