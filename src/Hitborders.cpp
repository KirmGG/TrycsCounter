// Hitborders: drawing where the players can be, and the replay that shows it in layout mode.

#include "App.hpp"
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <limits>
#include <map>

namespace tc {

namespace {

// Points closer than this to the previous one are not drawn.
constexpr float kMinStep = 1.f;

constexpr float kBorderWidth = 1.5f;
constexpr float kTrailRadius = 0.5f;
// A longer step of the trail is a teleport or a respawn.
constexpr float kTrailMaxStep = 60.f;
constexpr int kTrailTag = 1;

constexpr ccColor4F kMask{1.f, 1.f, 1.f, 1.f};
constexpr ccColor4F kBandFill{1.f, 0.5f, 0.f, 0.25f};
constexpr ccColor4F kBandBorder{1.f, 0.5f, 0.f, 1.f};
constexpr ccColor4F kTrail{1.f, 1.f, 1.f, 0.9f};

// Stencil passes: the bands of all clicks become one shape, filled once and outlined only along its edge.
constexpr GLint kStencilFree = 0x80;   // not drawn on yet
constexpr GLint kStencilUnion = 0x01;  // inside the bands

// Sets GL state when visited, between the draw nodes of the passes.
class GLStateNode : public CCNode {
    std::function<void()> m_apply;

public:
    static GLStateNode* create(std::function<void()> apply) {
        auto* node = new GLStateNode();
        node->m_apply = std::move(apply);
        node->init();
        node->autorelease();
        return node;
    }

    void draw() override { m_apply(); }
};

void beginUnionPass() {
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glClearStencil(kStencilFree);
    glClear(GL_STENCIL_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(kStencilUnion);
    glStencilFunc(GL_ALWAYS, kStencilUnion, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
}

// Every pixel inside the bands once.
void beginFillPass() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(kStencilFree);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilUnion, kStencilFree | kStencilUnion);
    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
}

// The half of the edge lines that is outside of the bands: edges between two bands are not seen.
void beginBorderPass() {
    glStencilFunc(GL_EQUAL, kStencilFree, kStencilFree | kStencilUnion);
}

void endPasses() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0xFF);
    glStencilFunc(GL_ALWAYS, 0, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glDisable(GL_STENCIL_TEST);
}

CCDrawNode* blendedDrawNode() {
    auto* node = CCDrawNode::create();
    node->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
    node->m_bUseArea = false;
    return node;
}

PathPoint pointOf(PlayLayer* play, bool player1, int tick) {
    auto const p = playerPoint(play, player1);
    return {tick, p.x, p.y};
}

} // namespace

// Baseline replay of the pass: the run's own path.
void recordBorderBaseline(PlayLayer* play, Session& s, int tick) {
    auto& b = s.borders;
    if (!b.path1.empty() && tick <= b.path1.back().tick) {
        // Another alignment starts the replay again.
        b.path1.clear();
        b.path2.clear();
    }
    if (!play->m_player1) return;
    b.path1.push_back(pointOf(play, true, tick));
    if (play->m_gameState.m_isDualMode && play->m_player2) b.path2.push_back(pointOf(play, false, tick));
}

void clearHitborders(PlayLayer* play) {
    if (auto* container = overlay::markerContainer(play)) container->removeChildByTag(overlay::kBorderTag, true);
}

namespace {

// The players are see-through in the replay of the hitborders.
constexpr GLubyte kPlayerOpacity = 110;

void setPlayersOpacity(PlayLayer* play, GLubyte opacity) {
    for (auto* player : {play->m_player1, play->m_player2}) {
        if (player && player->getOpacity() != opacity) player->setOpacity(opacity);
    }
}

bool bordersShown(Session const& s) {
    return s.borderReplay && s.stage == Stage::Replay && !s.borders.empty();
}

// Triangles by where they are in the level, so that only those on the screen are drawn.
constexpr float kChunkWidth = 200.f;
using Chunks = std::map<int, std::vector<ccVertex2F>>;

int chunkOf(float x) {
    return static_cast<int>(std::floor(x / kChunkWidth));
}

// Triangles in one colour, drawn as they are.
class Triangles : public CCNode {
    std::shared_ptr<Chunks> m_chunks;
    ccColor4F m_color{};

public:
    static Triangles* create(std::shared_ptr<Chunks> chunks, ccColor4F color) {
        auto* node = new Triangles();
        node->m_chunks = std::move(chunks);
        node->m_color = color;
        node->init();
        node->autorelease();
        return node;
    }

    void draw() override {
        auto const size = CCDirector::sharedDirector()->getWinSize();
        float left = std::numeric_limits<float>::max();
        float right = std::numeric_limits<float>::lowest();
        for (auto const& corner : {CCPoint{0.f, 0.f}, CCPoint{size.width, 0.f}, CCPoint{0.f, size.height}, CCPoint{size.width, size.height}}) {
            float const x = convertToNodeSpace(corner).x;
            left = std::min(left, x);
            right = std::max(right, x);
        }
        auto const begin = m_chunks->lower_bound(chunkOf(left) - 1);
        auto const end = m_chunks->upper_bound(chunkOf(right) + 1);
        if (begin == end) return;
        auto* shader = CCShaderCache::sharedShaderCache()->programForKey(kCCShader_Position_uColor);
        shader->use();
        shader->setUniformsForBuiltins();
        GLfloat color[4] = {m_color.r, m_color.g, m_color.b, m_color.a};
        shader->setUniformLocationWith4fv(glGetUniformLocation(shader->getProgram(), "u_color"), color, 1);
        ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        // The vertices are read from memory.
#if CC_TEXTURE_ATLAS_USE_VAO
        ccGLBindVAO(0);
#endif
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
        for (auto it = begin; it != end; ++it) {
            glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, it->second.data());
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(it->second.size()));
        }
    }
};

void addQuad(Chunks& chunks, CCPoint a, CCPoint b, CCPoint c, CCPoint d) {
    auto& v = chunks[chunkOf(a.x)];
    for (auto const& p : {a, b, c, a, c, d}) v.push_back({p.x, p.y});
}

// A line twice as wide as the border, a little longer at both ends so the joints close.
void addLine(Chunks& chunks, CCPoint from, CCPoint to) {
    auto const d = to - from;
    float const length = d.getLength();
    if (length < 1e-3f) return;
    auto const along = d * (kBorderWidth / 2.f / length);
    CCPoint const across{-along.y * 2.f, along.x * 2.f};
    auto const a = from - along;
    auto const b = to + along;
    addQuad(chunks, a + across, b + across, b - across, a - across);
}

} // namespace

// Draws the hitborders under the markers while their replay runs, or removes them.
void drawHitborders(PlayLayer* play) {
    auto& s = Session::get();
    auto* container = overlay::markerContainer(play);
    if (!container) return;
    container->removeChildByTag(overlay::kBorderTag, true);
    s.trailTick = -1;
    s.trailLast = {};
    if (!bordersShown(s)) return;
    auto const& b = s.borders;

    auto shape = std::make_shared<Chunks>();
    auto edges = std::make_shared<Chunks>();

    // The run's own path: seen only where there is no band.
    for (auto const* path : {&b.path1, &b.path2}) {
        PathPoint const* last = nullptr;
        for (auto const& p : *path) {
            if (last && std::abs(p.x - last->x) + std::abs(p.y - last->y) < kMinStep) continue;
            if (last && p.tick - last->tick < 40) addLine(*edges, {last->x, last->y}, {p.x, p.y});
            last = &p;
        }
    }

    // Where the players can be.
    for (auto const& band : b.bands) {
        auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
        auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
        if (band.empty()) continue;
        addLine(*edges, low(0), high(0));
        addLine(*edges, low(band.size() - 1), high(band.size() - 1));
        for (size_t i = 1; i < band.size(); ++i) {
            addQuad(*shape, low(i - 1), low(i), high(i), high(i - 1));
            addLine(*edges, low(i - 1), low(i));
            addLine(*edges, high(i - 1), high(i));
        }
    }

    auto* root = CCNode::create();
    root->setTag(overlay::kBorderTag);
    container->addChild(root, -1);
    int z = 0;
    auto state = [&](void (*apply)()) { root->addChild(GLStateNode::create(apply), z++); };
    auto add = [&](std::shared_ptr<Chunks> const& chunks, ccColor4F color) { root->addChild(Triangles::create(chunks, color), z++); };

    // Without a stencil buffer the bands are only filled, not merged.
    GLint stencilBits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    if (stencilBits > 0) {
        state(beginUnionPass);
        add(shape, kMask);
        state(beginFillPass);
        add(shape, kBandFill);
        state(beginBorderPass);
        add(edges, kBandBorder);
        state(endPasses);
    } else {
        add(shape, kBandFill);
    }

    auto* trail = blendedDrawNode();
    trail->setTag(kTrailTag);
    root->addChild(trail, z++);
}

namespace {
void reopenLevel(PlayLayer* play, bool layout);
} // namespace

// Every frame: the hitborders come and go with their replay, and the trail grows behind the players.
void updateHitborders(PlayLayer* play) {
    auto& s = Session::get();
    if (s.borderReplay && s.stage == Stage::Replay) {
        s.borderReplayRan = true;
    } else if (s.borderReplayRan) {
        // The replay is over: the counter, markers and players as usual again, and the level without layout mode.
        s.borderReplay = false;
        s.borderReplayRan = false;
        setPlayersOpacity(play, 255);
        refreshDisplay(play);
        if (s.layoutLoad) reopenLevel(play, false);
    }
    auto* container = overlay::markerContainer(play);
    if (!container) return;
    auto* root = container->getChildByTag(overlay::kBorderTag);
    bool const shown = bordersShown(s);
    if (shown) setPlayersOpacity(play, kPlayerOpacity);
    if (shown != (root != nullptr)) {
        drawHitborders(play);
        root = container->getChildByTag(overlay::kBorderTag);
    }
    auto* trail = root ? static_cast<CCDrawNode*>(root->getChildByTag(kTrailTag)) : nullptr;
    if (!trail) return;
    int const tick = currentTick(play);
    if (tick < s.trailTick) {
        trail->clear();
        s.trailLast = {};
    }
    s.trailTick = tick;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    for (size_t p = 0; p < (dual ? 2u : 1u); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        auto& last = s.trailLast[p];
        if (!player || player->m_isDead) {
            last.reset();
            continue;
        }
        auto const now = playerPoint(play, p == 0);
        if (last && now.getDistance(*last) < 1.f) continue;
        if (last && now.getDistance(*last) < kTrailMaxStep) trail->drawSegment(*last, now, kTrailRadius, kTrail);
        last = now;
    }
}

namespace {

// Opens the level again once GD has left it, with the Play button of the screen it went back to.
class Reopen : public CCObject {
public:
    Ref<GJGameLevel> level;
    int tries = 0;

    void run(float) {
        auto* director = CCDirector::sharedDirector();
        auto* scene = director->getRunningScene();
        if (!scene || typeinfo_cast<CCTransitionScene*>(scene)) return;
        if (++tries < 3) return;   // the screen settles first
        director->getScheduler()->unscheduleSelector(schedule_selector(Reopen::run), this);
        if (auto* info = scene ? scene->getChildByType<LevelInfoLayer>(0) : nullptr) return info->onPlay(nullptr);
        if (auto* edit = scene ? scene->getChildByType<EditLevelLayer>(0) : nullptr) return edit->onPlay(nullptr);
        director->pushScene(CCTransitionFade::create(0.5f, levelScene(level)));
    }
};

} // namespace

// The replay of the hitborders runs in layout mode.
namespace {

constexpr int kSetupScreenTag = 0x7F39;

// Black while the level is left and opened again in layout mode.
void showSetupScreen(bool visible) {
    auto* overlay = OverlayManager::get();
    overlay->removeChildByTag(kSetupScreenTag, true);
    if (!visible) return;
    auto const size = CCDirector::sharedDirector()->getWinSize();
    auto* screen = CCLayerColor::create({0, 0, 0, 255}, size.width, size.height);
    screen->setTag(kSetupScreenTag);
    if (auto* label = CCLabelBMFont::create("Setting up layout mode", "bigFont.fnt")) {
        label->setScale(0.6f);
        label->setPosition(size / 2.f);
        screen->addChild(label);
    }
    // Never stays if the level does not open again.
    screen->runAction(CCSequence::create(CCDelayTime::create(10.f), CCRemoveSelf::create(), nullptr));
    overlay->addChild(screen);
}

void startBorderReplay(PlayLayer* play) {
    auto& s = Session::get();
    showSetupScreen(false);
    if (!resultsForLevel(play) || s.borders.empty() || s.drivesInput()) return;
    s.borderReplay = true;
    s.borderReplayRan = false;
    refreshDisplay(play);
    if (!play->m_isPaused) play->pauseGame(false);
    beginReplay(play);
}

// Leaves the level and opens it again: in layout mode for the replay of the hitborders, or as usual after it.
void reopenLevel(PlayLayer* play, bool layout) {
    auto& s = Session::get();
    s.pendingBorderReplay = layout;
    if (layout) showSetupScreen(true);
    Ref<GJGameLevel> level = play->m_level;
    Loader::get()->queueInMainThread([level] {
        auto* play = PlayLayer::get();
        if (!play) return;
        auto* reopen = new Reopen();
        reopen->autorelease();
        reopen->level = level;
        // Out through the pause menu, the way the game leaves a level.
        if (!play->m_isPaused) play->pauseGame(false);
        auto* scene = CCDirector::sharedDirector()->getRunningScene();
        if (auto* pause = scene ? scene->getChildByType<PauseLayer>(0) : nullptr) pause->onQuit(nullptr);
        else play->onQuit();
        CCDirector::sharedDirector()->getScheduler()->scheduleSelector(
            schedule_selector(Reopen::run), reopen, 0.1f, kCCRepeatForever, 0.f, false);
    });
}

} // namespace

void playHitborders(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || !play->m_level || s.borders.empty()) return;
    if (s.layoutLoad) {
        startBorderReplay(play);
        return;
    }
    reopenLevel(play, true);
}

// Once the level opened in layout mode runs: the replay of the hitborders it was opened for. The level that asked
// for it is still running for a frame and must not take it.
void startPendingBorderReplay(PlayLayer* play) {
    auto& s = Session::get();
    if (!s.pendingBorderReplay || !s.layoutLoad || !play ||
        CCDirector::sharedDirector()->getRunningScene() != play->getParent()) return;
    s.pendingBorderReplay = false;
    startBorderReplay(play);
}

} // namespace tc

using namespace tc;

class $modify(TCLayoutPlayLayer, PlayLayer) {
#if GEODE_COMP_GD_VERSION >= 22091
    bool init(GJGameLevel* level, bool dontCreateObjects) {
        Session::get().layoutLoad = Session::get().pendingBorderReplay;
        return PlayLayer::init(level, dontCreateObjects);
    }
#else
    bool init(GJGameLevel* level, bool useReplay, bool dontCreateObjects) {
        Session::get().layoutLoad = Session::get().pendingBorderReplay;
        return PlayLayer::init(level, useReplay, dontCreateObjects);
    }
#endif

    void addObject(GameObject* object) {
        if (!Session::get().layoutLoad) return PlayLayer::addObject(object);
        if (layoutSkipsTrigger(object->m_objectID)) {
            object->m_isHide = true;
            return;
        }
        object->m_hasNoGlow = true;
        object->m_activeMainColorID = -1;
        object->m_activeDetailColorID = -1;
        object->m_baseUsesHSV = false;
        object->m_detailUsesHSV = false;
        object->m_isHide = false;
        object->setOpacity(255);
        PlayLayer::addObject(object);
    }
};

class $modify(TCLayoutColors, PlayLayer) {
    void updateColor(ccColor3B& color, float fadeTime, int colorID, bool blending, float opacity, ccHSVValue& copyHSV,
        int colorIDToCopy, bool copyOpacity, EffectGameObject* callerObject, int unk1, int unk2) {
        if (Session::get().layoutLoad) {
            switch (colorID) {
                case 1000: case 1013: case 1014: color = {56, 60, 72}; break;   // background, middleground
                case 1001: case 1009: color = {40, 43, 52}; break;              // ground
                case 1002: color = {255, 255, 255}; break;                      // ground line
                default: break;
            }
        }
        PlayLayer::updateColor(color, fadeTime, colorID, blending, opacity, copyHSV, colorIDToCopy, copyOpacity,
            callerObject, unk1, unk2);
    }
};

class $modify(TCLayoutGameObject, GameObject) {
    void addGlow(GdString frame) {
        GameObject::addGlow(frame);
        if (!Session::get().layoutLoad || !PlayLayer::get()) return;
        // 44 is the practice checkpoint.
        bool const decoration = m_objectType == GameObjectType::Decoration && m_objectID != 44 && m_objectID != 38 &&
            m_objectID != 747 && m_objectID != 749;
        m_isHide = decoration || m_isNoTouch;
    }
};
