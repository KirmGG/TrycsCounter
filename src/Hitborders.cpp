// Hitborders: drawing where the players can be, and the replay that shows it in layout mode.

#include "App.hpp"
#include "ColourName.hpp"
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <array>
#include <limits>
#include <map>

namespace tc {

HitborderStyle hitborderStyle() {
    auto const name = Mod::get()->getSavedValue<std::string>("hitborders-style");
    for (size_t i = 0; i < kHitborderStyles.size(); ++i) {
        if (name == kHitborderStyles[i]) return static_cast<HitborderStyle>(i);
    }
    return HitborderStyle::V3;
}

HitborderLook hitborderPreset(HitborderStyle style) {
    constexpr ccColor4F orangeFill{0.9f, 0.55f, 0.12f, 0.5f};
    constexpr ccColor4F orangeEdge{1.f, 0.59f, 0.12f, 1.f};
    HitborderLook look;
    switch (style) {
        case HitborderStyle::Old:
            look.centreFill = {1.f, 0.5f, 0.f, 0.25f};
            look.centreEdge = {1.f, 0.5f, 0.f, 1.f};
            look.line = {1.f, 1.f, 1.f, 0.9f};
            break;
        case HitborderStyle::Gaps:
            look.kind = HitborderKind::Gaps;
            look.survive = {0.50f, 0.78f, 0.53f, 0.9f};
            look.surviveLine = {0.70f, 0.94f, 0.72f, 1.f};
            look.gapEdge = {0.10f, 0.24f, 0.13f, 1.f};
            look.dieLater = {0.93f, 0.56f, 0.46f, 0.85f};
            look.deadly = {0.88f, 0.29f, 0.29f, 0.82f};
            look.gapPath = {0.16f, 0.63f, 0.97f, 1.f};
            look.gapPathEdge = {0.08f, 0.17f, 0.33f, 1.f};
            break;
        case HitborderStyle::Real:
            look.kind = HitborderKind::Real;
            look.hazard = {1.f, 0.f, 0.f, 1.f};
            look.solid = {0.f, 0.325f, 1.f, 1.f};
            look.passable = {0.353f, 0.937f, 0.976f, 1.f};
            look.other = {0.184f, 0.965f, 0.349f, 1.f};
            look.player = {1.f, 0.694f, 0.075f, 1.f};
            look.inner = {0.808f, 0.29f, 0.098f, 1.f};
            break;
        case HitborderStyle::V1:
            look.hitboxFill = {0.25f, 0.65f, 0.95f, 0.45f};
            look.hitboxEdge = {0.3f, 0.72f, 1.f, 1.f};
            look.centreFill = orangeFill;
            look.centreEdge = orangeEdge;
            look.pathFill = {0.3f, 0.9f, 0.4f, 0.22f};
            look.pathEdge = {0.35f, 0.95f, 0.45f, 0.9f};
            look.line = {0.75f, 1.f, 0.78f, 0.95f};
            look.outside = {0.f, 0.f, 0.f, 1.f};
            break;
        case HitborderStyle::V2:
            look.hitboxFill = {0.2f, 0.8f, 0.3f, 0.45f};
            look.hitboxEdge = {0.25f, 0.9f, 0.35f, 1.f};
            look.centreFill = {0.f, 0.f, 0.f, 0.55f};
            look.centreEdge = {0.f, 0.f, 0.f, 1.f};
            look.pathFill = {0.2f, 0.9f, 0.95f, 0.22f};
            look.pathEdge = {0.3f, 0.95f, 1.f, 0.9f};
            look.line = {0.7f, 1.f, 1.f, 0.95f};
            look.outside = {0.79f, 0.11f, 0.094f, 0.63f};
            break;
        case HitborderStyle::V4:
            look.hitboxFill = {0.2f, 0.5f, 0.95f, 0.12f};
            look.hitboxEdge = {0.2f, 0.5f, 0.95f, 1.f};
            look.centreFill = {0.84f, 0.27f, 0.26f, 0.4f};
            look.centreEdge = {0.93f, 0.25f, 0.28f, 1.f};
            look.pathFill = {0.3f, 0.85f, 0.3f, 0.25f};
            look.pathEdge = {0.4f, 0.95f, 0.4f, 1.f};
            look.line = {1.f, 1.f, 1.f, 0.95f};
            break;
        default:   // V3
            look.hitboxFill = {0.9f, 0.18f, 0.2f, 0.55f};
            look.hitboxEdge = {0.92f, 0.18f, 0.18f, 1.f};
            look.centreFill = orangeFill;
            look.centreEdge = orangeEdge;
            look.pathFill = {1.f, 0.86f, 0.86f, 0.2f};
            look.pathEdge = {1.f, 0.93f, 0.93f, 0.85f};
            look.line = {1.f, 1.f, 1.f, 0.95f};
            break;
    }
    return look;
}

std::vector<HitborderParam> const& hitborderParams() {
    using K = HitborderKind;
    using L = HitborderLook;
    static std::vector<HitborderParam> const params = {
        {"hitbox-fill", "Hitbox area", K::Areas, &L::hitboxFill},
        {"hitbox-edge", "Hitbox edge", K::Areas, &L::hitboxEdge},
        {"hitbox-width", "Hitbox edge width", K::Areas, nullptr, &L::hitboxWidth, 0.f, 6.f, 0.1f},
        {"centre-fill", "Centre area", K::Areas, &L::centreFill},
        {"centre-edge", "Centre edge", K::Areas, &L::centreEdge},
        {"centre-width", "Centre edge width", K::Areas, nullptr, &L::centreWidth, 0.f, 6.f, 0.1f},
        {"path-fill", "Path", K::Areas, &L::pathFill},
        {"path-edge", "Path edge", K::Areas, &L::pathEdge},
        {"path-width", "Path edge width", K::Areas, nullptr, &L::pathWidth, 0.f, 6.f, 0.1f},
        {"line", "Line and clicks", K::Areas, &L::line},
        {"line-width", "Line width", K::Areas, nullptr, &L::lineWidth, 0.1f, 4.f, 0.1f},
        {"dot-size", "Click dot size", K::Areas, nullptr, &L::dotSize, 1.f, 8.f, 0.5f},
        {"outside", "Where you cannot be", K::Areas, &L::outside},
        {"survive", "You live", K::Gaps, &L::survive},
        {"survive-line", "Inner line", K::Gaps, &L::surviveLine},
        {"survive-line-width", "Inner line width", K::Gaps, nullptr, &L::surviveLineWidth, 0.f, 10.f, 0.5f},
        {"gap-edge", "Edge", K::Gaps, &L::gapEdge},
        {"gap-edge-width", "Edge width", K::Gaps, nullptr, &L::gapEdgeWidth, 0.f, 6.f, 0.1f},
        {"die-later", "You die later", K::Gaps, &L::dieLater},
        {"deadly", "You die", K::Gaps, &L::deadly},
        {"gap-path", "Path", K::Gaps, &L::gapPath},
        {"gap-path-edge", "Path edge", K::Gaps, &L::gapPathEdge},
        {"hazard", "Spikes and saws", K::Real, &L::hazard},
        {"solid", "Blocks", K::Real, &L::solid},
        {"passable", "Blocks you go through", K::Real, &L::passable},
        {"other", "Orbs, pads, portals", K::Real, &L::other},
        {"inner", "Inner hitbox", K::Real, &L::inner},
        {"player", "Player and path", K::Real, &L::player},
        {"real-fill", "Fill", K::Real, nullptr, &L::realFill, 0.f, 1.f, 0.05f},
        {"real-width", "Edge width", K::Real, nullptr, &L::realWidth, 0.f, 6.f, 0.1f},
    };
    return params;
}

namespace {

// The player's changes: {key: [r, g, b, a] or a number}, kept for the preset they were made on.
matjson::Value hitborderChanges() {
    auto value = Mod::get()->getSavedValue<matjson::Value>("hitborders-custom");
    return value.isObject() ? value : matjson::Value::object();
}

bool bordersShown(Session const& s);

int& lookVersion() {
    static int version = 0;
    return version;
}

void redrawShownHitborders() {
    ++lookVersion();
    auto* play = PlayLayer::get();
    if (play && bordersShown(Session::get())) drawHitborders(play);
}

} // namespace

HitborderLook const& hitborderLook() {
    static int cached = -1;
    static HitborderLook look;
    if (cached == lookVersion()) return look;
    cached = lookVersion();
    look = hitborderPreset(hitborderStyle());
    auto changes = hitborderChanges();
    for (auto const& param : hitborderParams()) {
        if (!changes.contains(param.key)) continue;
        auto const& value = changes[param.key];
        if (param.number) {
            look.*param.number = std::clamp(static_cast<float>(value.asDouble().unwrapOr(look.*param.number)), param.min, param.max);
        } else if (auto list = value.asArray(); list.isOk() && list.unwrap().size() == 4) {
            auto const& v = list.unwrap();
            auto part = [&](size_t i) { return std::clamp(static_cast<float>(v[i].asDouble().unwrapOr(0.0)), 0.f, 1.f); };
            look.*param.colour = {part(0), part(1), part(2), part(3)};
        }
    }
    return look;
}

bool hitborderLookEdited() {
    auto changes = hitborderChanges();
    return changes.isObject() && changes.size() > 0;
}

void setHitborderValue(HitborderParam const& param, ccColor4F colour, float number) {
    auto changes = hitborderChanges();
    if (param.number) changes[param.key] = static_cast<double>(std::clamp(number, param.min, param.max));
    else changes[param.key] = std::vector<matjson::Value>{colour.r, colour.g, colour.b, colour.a};
    Mod::get()->setSavedValue<matjson::Value>("hitborders-custom", changes);
    redrawShownHitborders();
}

void resetHitborderLook() {
    Mod::get()->setSavedValue<matjson::Value>("hitborders-custom", matjson::Value::object());
    redrawShownHitborders();
}

namespace {

// Points closer than this to the previous one are not drawn.
constexpr float kMinStep = 1.f;

constexpr float kRingInner = 0.6f;   // a release ring, of the dot size
// A longer step of the path is a teleport or a respawn.
constexpr int kPathMaxGap = 40;
constexpr float kDefaultHitbox = 30.f;   // a cube's, for hitborders made before the size was kept

constexpr ccColor4F kMask{1.f, 1.f, 1.f, 1.f};

// The hitbox at the head of the path in the gaps style.
constexpr ccColor4F kFgHitbox{0.35f, 0.6f, 0.95f, 0.85f};
constexpr ccColor4F kFgHitboxEdge{0.85f, 0.25f, 0.35f, 1.f};
constexpr int kHeadHitboxTag = 3;
constexpr float kEverywhere = 1e30f;   // a ScreenFill over the whole screen

// Stencil passes: the bands of all clicks become one shape, filled once and outlined only along its edge.
constexpr GLint kStencilFree = 0x80;   // not drawn on yet
constexpr GLint kStencilUnion = 0x01;  // inside the bands (where the hitbox can be)
constexpr GLint kStencilCentre = 0x02; // where the centre of the icon can be
constexpr GLint kStencilReach = 0x02;  // gaps: where the copies got to
constexpr GLint kStencilInset = 0x02;  // Real: inside the union shrunk by the border width
constexpr GLint kStencilShift = 0x04;  // gaps: inside the area moved a little
constexpr GLint kStencilEdge = 0x08;   // gaps: inside the area and near its edge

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

// Red and orange: red only around the orange, both filled once, the opaque edges outside of each shape.
void beginAreasPass() {
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0xFF);
    glClearStencil(kStencilFree);
    glClear(GL_STENCIL_BUFFER_BIT);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glStencilMask(kStencilCentre);
    glStencilFunc(GL_ALWAYS, kStencilCentre, 0xFF);
}

void beginRedMarkPass() {
    glStencilMask(kStencilUnion);
    glStencilFunc(GL_ALWAYS, kStencilUnion, 0xFF);
}

void beginRedFillPass() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(kStencilFree);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilUnion, kStencilFree | kStencilUnion | kStencilCentre);
    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
}

void beginRedBorderPass() {
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, 0, kStencilUnion);
}

void beginOrangeFillPass() {
    glStencilMask(kStencilFree);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilCentre, kStencilFree | kStencilCentre);
}

void beginOrangeBorderPass() {
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, 0, kStencilCentre);
}

// Gaps: where the copies got to, as a second shape.
void beginReachPass() {
    glStencilMask(kStencilReach);
    glStencilFunc(GL_ALWAYS, kStencilReach, 0xFF);
}

// Gaps: where the copies got to and die later, once.
void beginDieLaterPass() {
    glStencilMask(kStencilFree);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilReach, kStencilFree | kStencilReach);
}

// Gaps: the rest of the screen.
void beginDeadlyPass() {
    glStencilFunc(GL_EQUAL, kStencilFree, kStencilFree);
}

// Gaps: the area moved to one side marks where it is.
void beginShiftPass() {
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(kStencilShift);
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glStencilFunc(GL_ALWAYS, kStencilShift, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
}

// Gaps: inside the area but not inside the moved one is near the edge.
void beginEdgeMarkPass() {
    glStencilMask(kStencilEdge);
    glStencilFunc(GL_EQUAL, kStencilUnion | kStencilEdge, kStencilUnion | kStencilShift);
}

// Gaps: the light line on the inner side of the edge, then the dark one on the outer side.
void beginInnerLinePass() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, kStencilEdge, kStencilEdge);
}

// NaN's V1 and V2: over the level where neither the hitbox nor the centre can be.
void beginOutsidePass() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, 0, kStencilUnion | kStencilCentre);
}

// Real Hitborders, a layer of hitboxes at a time: its union, the union shrunk by the border, the border between them,
// then the fill. A layer drawn later does not show through an earlier one.
void realUnionPass(bool clear) {
    glEnable(GL_STENCIL_TEST);
    if (clear) {
        glStencilMask(0xFF);
        glClearStencil(kStencilFree);
        glClear(GL_STENCIL_BUFFER_BIT);
    }
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(kStencilUnion);
    glStencilFunc(GL_ALWAYS, kStencilUnion, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
}

void realInsetPass() {
    glStencilMask(kStencilInset);
    glStencilFunc(GL_ALWAYS, kStencilInset, 0xFF);
}

void realBorderPass() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(kStencilFree | kStencilUnion);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilUnion, kStencilFree | kStencilUnion | kStencilInset);
    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
}

// `occludes` false (the inner hitbox, only an outline): the layers under it still show.
void realFillPass(bool occludes) {
    if (occludes) {
        glStencilMask(kStencilFree | kStencilUnion | kStencilInset);
        glStencilFunc(GL_EQUAL, kStencilFree | kStencilUnion, kStencilFree | kStencilUnion);
    } else {
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glStencilMask(kStencilUnion | kStencilInset);
        glStencilFunc(GL_NOTEQUAL, 0, kStencilUnion | kStencilInset);
    }
    glStencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
}

void beginOuterLinePass() {
    glStencilFunc(GL_EQUAL, 0, kStencilUnion);
}

void endPasses() {
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0xFF);
    glStencilFunc(GL_ALWAYS, 0, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    glDisable(GL_STENCIL_TEST);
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
        b.sizes1.clear();
    }
    if (!play->m_player1) return;
    b.path1.push_back(pointOf(play, true, tick));
    float const size = play->m_player1->getObjectRect().size.height;
    if (b.sizes1.empty() || b.sizes1.back().second != size) b.sizes1.push_back({tick, size});
    if (play->m_gameState.m_isDualMode && play->m_player2) b.path2.push_back(pointOf(play, false, tick));
}

void clearHitborders(PlayLayer* play) {
    if (auto* container = overlay::markerContainer(play)) container->removeChildByTag(overlay::kBorderTag, true);
}

namespace {

// The players are half see-through in the replay of the hitborders, without their trails.
constexpr GLubyte kPlayerOpacity = 128;

// Trails hidden for the hitborders, and whether they were shown before.
std::vector<std::pair<Ref<CCNode>, bool>> g_hiddenTrails;

void setPlayersOpacity(PlayLayer* play, GLubyte opacity) {
    bool const hide = opacity != 255;
    for (auto* player : {play->m_player1, play->m_player2}) {
        if (!player) continue;
        // Every frame: GD gives the sprites of the icon their full opacity back on its own (new mode, respawn).
        player->setOpacity(opacity);
        for (CCSprite* sprite : {player->m_iconSprite, player->m_iconSpriteSecondary, player->m_vehicleSprite,
                 player->m_vehicleSpriteSecondary, player->m_birdVehicle, static_cast<CCSprite*>(player->m_robotSprite),
                 static_cast<CCSprite*>(player->m_spiderSprite)}) {
            if (sprite && sprite->getOpacity() != opacity) sprite->setOpacity(opacity);
        }
        if (!hide) continue;
        for (CCNode* trail : {static_cast<CCNode*>(player->m_regularTrail), static_cast<CCNode*>(player->m_shipStreak),
                 static_cast<CCNode*>(player->m_waveTrail)}) {
            if (!trail || !trail->isVisible()) continue;
            g_hiddenTrails.push_back({trail, true});
            trail->setVisible(false);
        }
    }
    if (hide) return;
    for (auto& [trail, shown] : g_hiddenTrails) trail->setVisible(shown);
    // The wave trail shows only in wave mode, which may have changed since.
    for (auto* player : {play->m_player1, play->m_player2}) {
        if (player && player->m_waveTrail) player->m_waveTrail->setVisible(player->m_isDart);
    }
    g_hiddenTrails.clear();
}

bool bordersShown(Session const& s) {
    return s.borderReplay && s.stage == Stage::Replay && !s.borders.empty();
}

// The gaps style: the players' hitboxes at the head of the path.
void drawHeadHitboxes(PlayLayer* play, CCNode* root) {
    auto* head = static_cast<CCDrawNode*>(root->getChildByTag(kHeadHitboxTag));
    if (!head) return;
    head->clear();
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    for (auto* player : {play->m_player1, dual ? play->m_player2 : nullptr}) {
        if (!player || player->m_isDead) continue;
        auto const c = playerPoint(play, player == play->m_player1);
        float const a = player->getObjectRect().size.height / 2.f;
        CCPoint corners[4] = {c + CCPoint{-a, -a}, c + CCPoint{a, -a}, c + CCPoint{a, a}, c + CCPoint{-a, a}};
        head->drawPolygon(corners, 4, kFgHitbox, 1.f, kFgHitboxEdge);
    }
}

// Triangles by where they are in the level, so that only those on the screen are drawn.
constexpr float kChunkWidth = 200.f;
using Chunks = std::map<int, std::vector<ccVertex2F>>;

int chunkOf(float x) {
    return static_cast<int>(std::floor(x / kChunkWidth));
}

// Draws triangles in one colour from memory.
void drawTriangles(ccColor4F color, std::vector<std::pair<ccVertex2F const*, size_t>> const& lists) {
    auto* shader = CCShaderCache::sharedShaderCache()->programForKey(kCCShader_Position_uColor);
    shader->use();
    shader->setUniformsForBuiltins();
    GLfloat values[4] = {color.r, color.g, color.b, color.a};
    shader->setUniformLocationWith4fv(glGetUniformLocation(shader->getProgram(), "u_color"), values, 1);
    ccGLBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
#if CC_TEXTURE_ATLAS_USE_VAO
    ccGLBindVAO(0);
#endif
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    ccGLEnableVertexAttribs(kCCVertexAttribFlag_Position);
    for (auto const& [data, count] : lists) {
        glVertexAttribPointer(kCCVertexAttrib_Position, 2, GL_FLOAT, GL_FALSE, 0, data);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(count));
    }
}

// The corners of the screen in the space of `node`.
std::array<CCPoint, 4> screenCorners(CCNode* node) {
    auto const size = CCDirector::sharedDirector()->getWinSize();
    return {node->convertToNodeSpace({0.f, 0.f}), node->convertToNodeSpace({size.width, 0.f}),
        node->convertToNodeSpace({size.width, size.height}), node->convertToNodeSpace({0.f, size.height})};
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
        float left = std::numeric_limits<float>::max();
        float right = std::numeric_limits<float>::lowest();
        for (auto const& corner : screenCorners(this)) {
            left = std::min(left, corner.x);
            right = std::max(right, corner.x);
        }
        std::vector<std::pair<ccVertex2F const*, size_t>> lists;
        auto const end = m_chunks->upper_bound(chunkOf(right) + 1);
        for (auto it = m_chunks->lower_bound(chunkOf(left) - 1); it != end; ++it) lists.push_back({it->second.data(), it->second.size()});
        if (!lists.empty()) drawTriangles(m_color, lists);
    }
};

// The screen between two x in the level, drawn where the stencil lets it.
class ScreenFill : public CCNode {
    ccColor4F m_color{};
    float m_left = 0.f;
    float m_right = 0.f;

public:
    static ScreenFill* create(ccColor4F color, float left, float right) {
        auto* node = new ScreenFill();
        node->m_color = color;
        node->m_left = left;
        node->m_right = right;
        node->init();
        node->autorelease();
        return node;
    }

    void draw() override {
        auto const c = screenCorners(this);
        std::vector<CCPoint> shape(c.begin(), c.end());
        // Cut the screen at both lines (the screen can be turned).
        auto cut = [&](float x, float side) {
            std::vector<CCPoint> kept;
            for (size_t i = 0; i < shape.size(); ++i) {
                auto const& a = shape[i];
                auto const& b = shape[(i + 1) % shape.size()];
                bool const aIn = (a.x - x) * side >= 0.f;
                bool const bIn = (b.x - x) * side >= 0.f;
                if (aIn) kept.push_back(a);
                if (aIn != bIn) kept.push_back(a + (b - a) * ((x - a.x) / (b.x - a.x)));
            }
            shape = std::move(kept);
        };
        cut(m_left, 1.f);
        cut(m_right, -1.f);
        if (shape.size() < 3) return;
        std::vector<ccVertex2F> v;
        for (size_t i = 1; i + 1 < shape.size(); ++i) {
            for (auto const& p : {shape[0], shape[i], shape[i + 1]}) v.push_back({p.x, p.y});
        }
        drawTriangles(m_color, {{v.data(), v.size()}});
    }
};

void addQuad(Chunks& chunks, CCPoint a, CCPoint b, CCPoint c, CCPoint d) {
    auto& v = chunks[chunkOf(a.x)];
    for (auto const& p : {a, b, c, a, c, d}) v.push_back({p.x, p.y});
}

// A line twice as wide as the border (the stencil shows one half), a little longer at both ends so the joints close.
void addLine(Chunks& chunks, CCPoint from, CCPoint to, float width) {
    auto const d = to - from;
    float const length = d.getLength();
    if (length < 1e-3f) return;
    auto const along = d * (width / 2.f / length);
    CCPoint const across{-along.y * 2.f, along.x * 2.f};
    auto const a = from - along;
    auto const b = to + along;
    addQuad(chunks, a + across, b + across, b - across, a - across);
}

std::vector<CCPoint> convexHull(std::vector<CCPoint> points) {
    std::sort(points.begin(), points.end(), [](CCPoint const& p, CCPoint const& q) { return p.x < q.x || (p.x == q.x && p.y < q.y); });
    if (points.size() < 3) return points;
    auto cross = [](CCPoint const& o, CCPoint const& p, CCPoint const& q) { return (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x); };
    std::vector<CCPoint> hull(points.size() * 2);
    size_t k = 0;
    for (auto const& p : points) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], p) <= 0.f) --k;
        hull[k++] = p;
    }
    for (size_t i = points.size() - 1, low = k + 1; i-- > 0;) {
        while (k >= low && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.f) --k;
        hull[k++] = points[i];
    }
    hull.resize(k - 1);
    return hull;
}

// The convex hull of squares (centre, half side) that do not turn: where a hitbox is between them.
std::vector<CCPoint> squaresHull(std::vector<std::pair<CCPoint, float>> const& squares) {
    std::vector<CCPoint> points;
    for (auto const& [c, a] : squares) {
        for (auto const& corner : {CCPoint{-a, -a}, CCPoint{a, -a}, CCPoint{a, a}, CCPoint{-a, a}}) points.push_back(c + corner);
    }
    return convexHull(std::move(points));
}

void addPolygon(Chunks& chunks, std::vector<CCPoint> const& polygon) {
    if (polygon.size() < 3) return;
    auto& v = chunks[chunkOf(polygon[0].x)];
    for (size_t i = 1; i + 1 < polygon.size(); ++i) {
        for (auto const& p : {polygon[0], polygon[i], polygon[i + 1]}) v.push_back({p.x, p.y});
    }
}

// A band as the hitbox square sweeps it. The low edge follows the corner of the square that leads
// downwards (bottom right going up, bottom left going down), the high edge the one that leads upwards.
// `edges`: the edge lines, as wide as `width`, nullptr: none.
void addSweptBand(Band const& band, Chunks& area, Chunks* edges, float width) {
    auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
    auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
    auto half = [&](size_t i) { return band[i].size / 2.f; };
    auto line = [&](CCPoint from, CCPoint to) { addLine(*edges, from, to, width); };
    for (size_t i = 1; i < band.size(); ++i) {
        addPolygon(area, squaresHull({{low(i - 1), half(i - 1)}, {low(i), half(i)}, {high(i), half(i)}, {high(i - 1), half(i - 1)}}));
    }
    if (!edges) return;
    // One side: `side` -1 low, +1 high. `corner` of a step: which way its leading corner is, by where it goes.
    auto side = [&](auto point, float up) {
        auto corner = [&](size_t i) {
            float const dy = point(i).y - point(i - 1).y;
            return dy > 0.f ? -up : dy < 0.f ? up : 0.f;
        };
        auto at = [&](size_t i, float sx) { return point(i) + CCPoint{sx * half(i), up * half(i)}; };
        float last = -1.f;
        for (size_t i = 1; i < band.size(); ++i) {
            float const sx = corner(i);
            line(at(i - 1, last), at(i - 1, sx));
            line(at(i - 1, sx), at(i, sx));
            last = sx;
        }
        line(at(band.size() - 1, last), at(band.size() - 1, 1.f));
    };
    side(low, -1.f);
    side(high, 1.f);
    size_t const end = band.size() - 1;
    line(low(0) + CCPoint{-half(0), -half(0)}, high(0) + CCPoint{-half(0), half(0)});
    line(low(end) + CCPoint{half(end), -half(end)}, high(end) + CCPoint{half(end), half(end)});
}


// Triangles that appear as the replay reaches their raw tick (the path you played).
struct TickChunk {
    std::vector<ccVertex2F> vertices;
    std::vector<int> ticks;   // of every vertex, rising
};
using TickChunks = std::map<int, TickChunk>;

void addTickPolygon(TickChunks& chunks, std::vector<CCPoint> const& polygon, int tick) {
    if (polygon.size() < 3) return;
    auto& chunk = chunks[chunkOf(polygon[0].x)];
    for (size_t i = 1; i + 1 < polygon.size(); ++i) {
        for (auto const& p : {polygon[0], polygon[i], polygon[i + 1]}) {
            chunk.vertices.push_back({p.x, p.y});
            chunk.ticks.push_back(tick);
        }
    }
}

void addTickLine(TickChunks& chunks, CCPoint from, CCPoint to, float width, int tick) {
    auto const d = to - from;
    float const length = d.getLength();
    if (length < 1e-3f) return;
    auto const along = d * (width / 2.f / length);
    CCPoint const across{-along.y * 2.f, along.x * 2.f};
    auto const a = from - along;
    auto const b = to + along;
    addTickPolygon(chunks, {a + across, b + across, b - across, a - across}, tick);
}

// A dot (press) or a ring (release) of radius `outer`, the ring from `inner`.
void addTickDot(TickChunks& chunks, CCPoint centre, bool filled, int tick, float outer, float inner) {
    constexpr int kSides = 16;
    auto at = [&](int i, float r) {
        float const angle = static_cast<float>(i) * 2.f * static_cast<float>(M_PI) / kSides;
        return centre + CCPoint{std::cos(angle) * r, std::sin(angle) * r};
    };
    for (int i = 0; i < kSides; ++i) {
        if (filled) addTickPolygon(chunks, {centre, at(i, outer), at(i + 1, outer)}, tick);
        else addTickPolygon(chunks, {at(i, inner), at(i, outer), at(i + 1, outer), at(i + 1, inner)}, tick);
    }
}

class TickTriangles : public CCNode {
    std::shared_ptr<TickChunks> m_chunks;
    ccColor4F m_color{};
    int const* m_limit = nullptr;   // the last raw tick shown, nullptr: all

public:
    static TickTriangles* create(std::shared_ptr<TickChunks> chunks, ccColor4F color, int const* limit) {
        auto* node = new TickTriangles();
        node->m_chunks = std::move(chunks);
        node->m_color = color;
        node->m_limit = limit;
        node->init();
        node->autorelease();
        return node;
    }

    void draw() override {
        float left = std::numeric_limits<float>::max();
        float right = std::numeric_limits<float>::lowest();
        for (auto const& corner : screenCorners(this)) {
            left = std::min(left, corner.x);
            right = std::max(right, corner.x);
        }
        std::vector<std::pair<ccVertex2F const*, size_t>> lists;
        auto const end = m_chunks->upper_bound(chunkOf(right) + 1);
        for (auto it = m_chunks->lower_bound(chunkOf(left) - 1); it != end; ++it) {
            auto const& c = it->second;
            size_t count = c.vertices.size();
            if (m_limit) count = static_cast<size_t>(std::upper_bound(c.ticks.begin(), c.ticks.end(), *m_limit) - c.ticks.begin());
            count -= count % 3;
            if (count) lists.push_back({c.vertices.data(), count});
        }
        if (!lists.empty()) drawTriangles(m_color, lists);
    }
};


// Real Hitborders: every hitbox of the level grown by the player's (a Minkowski sum with its box), so the
// player is a point. The size of the player's hitbox is the one the run had at the x of the object.

constexpr float kRealInnerScale = 0.3f;   // the inner hitbox, which dies on blocks
constexpr float kRealPoint = 1.5f;
constexpr float kRealTrail = 0.5f;
constexpr ccColor4F kClear{0.f, 0.f, 0.f, 0.f};

// In draw order: a layer drawn first is on top of the later ones.
enum RealLayer : size_t { kRealHazardLayer, kRealInnerLayer, kRealSolidLayer, kRealPassableLayer, kRealOtherLayer, kRealLayers };

struct RealShape {
    RealLayer layer;
    std::vector<CCPoint> points;
    ccColor4F color;
};

std::vector<CCPoint> grownPolygon(CCPoint const* corners, size_t count, float half) {
    std::vector<CCPoint> points;
    for (size_t i = 0; i < count; ++i) {
        for (auto const& d : {CCPoint{-half, -half}, CCPoint{-half, half}, CCPoint{half, half}, CCPoint{half, -half}})
            points.push_back(corners[i] + d);
    }
    return convexHull(std::move(points));
}

std::vector<CCPoint> grownRect(CCRect const& r, float half) {
    return {{r.getMinX() - half, r.getMinY() - half}, {r.getMinX() - half, r.getMaxY() + half},
        {r.getMaxX() + half, r.getMaxY() + half}, {r.getMaxX() + half, r.getMinY() - half}};
}

// A circle grown by a square is a square with round corners.
std::vector<CCPoint> grownCircle(CCPoint centre, float radius, float half) {
    constexpr int kSteps = 6;
    std::vector<CCPoint> points;
    float const signs[4][2] = {{1.f, 1.f}, {-1.f, 1.f}, {-1.f, -1.f}, {1.f, -1.f}};
    for (int corner = 0; corner < 4; ++corner) {
        CCPoint const c = centre + CCPoint{signs[corner][0] * half, signs[corner][1] * half};
        for (int i = 0; i <= kSteps; ++i) {
            float const angle = (static_cast<float>(corner) + static_cast<float>(i) / kSteps) * static_cast<float>(M_PI) / 2.f;
            points.push_back(c + CCPoint{radius * std::cos(angle), radius * std::sin(angle)});
        }
    }
    return points;
}

float signedArea(std::vector<CCPoint> const& polygon) {
    float area = 0.f;
    for (size_t i = 0; i < polygon.size(); ++i) {
        auto const& a = polygon[i];
        auto const& b = polygon[(i + 1) % polygon.size()];
        area += a.x * b.y - b.x * a.y;
    }
    return area / 2.f;
}

// A convex polygon with every edge moved inwards by `distance`; empty if nothing is left.
std::vector<CCPoint> insetPolygon(std::vector<CCPoint> polygon, float distance) {
    std::vector<CCPoint> clean;
    for (auto const& p : polygon) {
        if (clean.empty() || clean.back().getDistance(p) > 1e-4f) clean.push_back(p);
    }
    while (clean.size() > 1 && clean.front().getDistance(clean.back()) <= 1e-4f) clean.pop_back();
    if (clean.size() < 3) return {};
    float const area = signedArea(clean);
    if (std::abs(area) < 1e-4f) return {};
    if (area < 0.f) std::reverse(clean.begin(), clean.end());
    size_t const n = clean.size();
    std::vector<std::pair<CCPoint, CCPoint>> edges(n);   // a point of the moved edge, its direction
    for (size_t i = 0; i < n; ++i) {
        auto d = clean[(i + 1) % n] - clean[i];
        d = d / d.getLength();
        edges[i] = {clean[i] + CCPoint{-d.y, d.x} * distance, d};
    }
    std::vector<CCPoint> inset(n);
    for (size_t i = 0; i < n; ++i) {
        auto const& [p0, d0] = edges[(i + n - 1) % n];
        auto const& [p1, d1] = edges[i];
        float const cross = d0.x * d1.y - d0.y * d1.x;
        if (std::abs(cross) < 1e-6f) {
            inset[i] = p1;
            continue;
        }
        auto const o = p1 - p0;
        inset[i] = p0 + d0 * ((o.x * d1.y - o.y * d1.x) / cross);
    }
    // Thinner than twice the distance: it turns over instead of shrinking.
    float const insetArea = signedArea(inset);
    if (insetArea <= 1e-4f || insetArea > std::abs(area)) return {};
    return inset;
}

// The objects in the sections on the screen.
template <class F>
void forEachObject(GJBaseGameLayer* game, F&& callback) {
    int const count = game->m_sections.empty() ? -1 : static_cast<int>(game->m_sections.size());
    for (int i = game->m_leftSectionIndex; i <= game->m_rightSectionIndex && i < count; ++i) {
        auto* column = game->m_sections[i];
        if (!column) continue;
        int const height = static_cast<int>(column->size());
        for (int j = game->m_bottomSectionIndex; j <= game->m_topSectionIndex && j < height; ++j) {
            auto* section = column->at(j);
            if (!section) continue;
            int const size = game->m_sectionSizes[i]->at(j);
            for (int k = 0; k < size; ++k) {
                if (auto* object = section->at(k)) callback(object);
            }
        }
    }
}

// Draws the grown hitboxes on the screen again every frame (objects move), and the players as points.
class RealBorders : public CCNode {
    struct Nodes {
        CCDrawNode* mask = nullptr;
        CCDrawNode* inset = nullptr;
        CCDrawNode* border = nullptr;
        CCDrawNode* fill = nullptr;
    };
    std::vector<std::pair<float, float>> m_sizes;   // from this x on the player's hitbox has this size
    std::array<Nodes, kRealLayers> m_layers{};
    CCDrawNode* m_plain = nullptr;   // without a stencil buffer: not merged
    CCDrawNode* m_head = nullptr;    // the players, nullptr: not shown (the editor)
    std::vector<RealShape> m_fixed;  // the preview: these shapes instead of the objects of the level

    static CCDrawNode* drawNode() {
        auto* node = CCDrawNode::create();
        node->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
        node->m_bUseArea = false;
        return node;
    }

    float sizeAt(float x) const {
        if (m_sizes.empty()) return kDefaultHitbox;
        auto it = std::upper_bound(m_sizes.begin(), m_sizes.end(), x, [](float v, auto const& p) { return v < p.first; });
        return it == m_sizes.begin() ? it->second : std::prev(it)->second;
    }

    void shape(RealLayer layer, std::vector<CCPoint> points, ccColor4F color) {
        if (points.size() < 3) return;
        ccColor4F const fill{color.r, color.g, color.b, layer == kRealInnerLayer ? 0.f : hitborderLook().realFill};
        auto const n = static_cast<unsigned>(points.size());
        if (m_plain) {
            m_plain->drawPolygon(points.data(), n, fill, hitborderLook().realWidth, color, BorderAlignment::Inside);
            return;
        }
        auto& nodes = m_layers[layer];
        nodes.mask->drawPolygon(points.data(), n, kMask, 0.f, kClear);
        auto inset = insetPolygon(points, hitborderLook().realWidth);
        if (inset.size() >= 3) nodes.inset->drawPolygon(inset.data(), static_cast<unsigned>(inset.size()), kMask, 0.f, kClear);
        // Over the whole shape: the stencil keeps the band between the shape and its inset.
        nodes.border->drawPolygon(points.data(), n, color, 0.f, kClear);
        if (fill.a > 0.f) nodes.fill->drawPolygon(points.data(), n, fill, 0.f, kClear);
        else nodes.fill->drawPolygon(points.data(), n, kClear, 0.f, kClear);
    }

    // The rect of an object without leaving it marked as worked out (GD works it out again where it needs it).
    static CCRect objectRect(GameObject* object) {
        bool const dirty = object->m_isObjectRectDirty;
        bool const offset = object->m_boxOffsetCalculated;
        auto const rect = object->getObjectRect();
        object->m_isObjectRectDirty = dirty;
        object->m_boxOffsetCalculated = offset;
        return rect;
    }

    void addObject(GJBaseGameLayer* game, GameObject* object) {
        if (object->m_objectType == GameObjectType::Decoration || !object->m_isActivated || object->m_isGroupDisabled ||
            object->m_isNoTouch || object == game->m_player1 || object == game->m_player2)
            return;
        float const half = sizeAt(object->getPositionX()) / 2.f;
        auto box = [&](RealLayer layer, ccColor4F color) {
            if (auto* oriented = game->m_isEditor ? object->getOrientedBox() : object->m_orientedBox)
                shape(layer, grownPolygon(oriented->m_corners.data(), 4, half), color);
            else
                shape(layer, grownRect(objectRect(object), half), color);
        };
        switch (object->m_objectType) {
            case GameObjectType::Solid: {
                auto const rect = object->getObjectRect();
                shape(object->m_isPassable ? kRealPassableLayer : kRealSolidLayer, grownRect(rect, half),
                    object->m_isPassable ? hitborderLook().passable : hitborderLook().solid);
                // The player dies once its inner hitbox touches a block.
                if (!object->m_isPassable) shape(kRealInnerLayer, grownRect(rect, half * kRealInnerScale), hitborderLook().inner);
                break;
            }
            case GameObjectType::Slope: {
                auto const r = object->getObjectRect();
                std::array<CCPoint, 3> corners = {CCPoint{r.getMinX(), r.getMinY()}, CCPoint{r.getMinX(), r.getMaxY()},
                    CCPoint{r.getMaxX(), r.getMinY()}};
                CCPoint const topRight{r.getMaxX(), r.getMaxY()};
                switch (object->m_slopeDirection) {
                    case 0: case 7: corners[1] = topRight; break;
                    case 1: case 5: corners[0] = topRight; break;
                    case 3: case 6: corners[2] = topRight; break;
                    default: break;
                }
                if (object->m_slopeIsHazard) shape(kRealHazardLayer, grownPolygon(corners.data(), 3, half), hitborderLook().hazard);
                else shape(object->m_isPassable ? kRealPassableLayer : kRealSolidLayer, grownPolygon(corners.data(), 3, half),
                    object->m_isPassable ? hitborderLook().passable : hitborderLook().solid);
                break;
            }
            case GameObjectType::Hazard:
            case GameObjectType::AnimatedHazard: {
                if (object == game->m_anticheatSpike) break;
                float const radius = std::max(object->m_scaleX, object->m_scaleY) * object->m_objectRadius;
                if (radius > 0.f) shape(kRealHazardLayer, grownCircle(object->getPosition(), radius, half), hitborderLook().hazard);
                else box(kRealHazardLayer, hitborderLook().hazard);
                break;
            }
            case GameObjectType::CollisionObject:
                break;
            case GameObjectType::Modifier: {
                // Of the triggers only speed changes have a hitbox that matters.
                int const id = object->m_objectID;
                if (id == 200 || id == 201 || id == 202 || id == 203 || id == 1334) box(kRealOtherLayer, hitborderLook().other);
                break;
            }
            default:
                box(kRealOtherLayer, hitborderLook().other);
                break;
        }
    }

public:
    static RealBorders* create(std::vector<std::pair<float, float>> sizes, bool head, std::vector<RealShape> fixed = {}) {
        auto* node = new RealBorders();
        node->m_sizes = std::move(sizes);
        node->m_fixed = std::move(fixed);
        node->init();
        node->autorelease();
        GLint stencilBits = 0;
        glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
        int z = 0;
        if (stencilBits > 0) {
            for (size_t i = 0; i < kRealLayers; ++i) {
                auto& layer = node->m_layers[i];
                bool const clear = i == 0;
                bool const occludes = i != kRealInnerLayer;
                auto add = [&](CCDrawNode*& slot) {
                    slot = drawNode();
                    node->addChild(slot, z++);
                };
                node->addChild(GLStateNode::create([clear] { realUnionPass(clear); }), z++);
                add(layer.mask);
                node->addChild(GLStateNode::create(realInsetPass), z++);
                add(layer.inset);
                node->addChild(GLStateNode::create(realBorderPass), z++);
                add(layer.border);
                node->addChild(GLStateNode::create([occludes] { realFillPass(occludes); }), z++);
                add(layer.fill);
                node->addChild(GLStateNode::create(endPasses), z++);
            }
        } else {
            node->m_plain = drawNode();
            node->addChild(node->m_plain, z++);
        }
        if (head) node->m_head = drawNode();
        return node;
    }

    // The players: the parent adds them after the path, so they are drawn over it.
    CCDrawNode* head() const { return m_head; }

    void visit() override {
        for (auto& layer : m_layers) {
            for (auto* n : {layer.mask, layer.inset, layer.border, layer.fill}) {
                if (n) n->clear();
            }
        }
        if (m_plain) m_plain->clear();
        if (!m_fixed.empty()) {
            for (auto const& [layer, points, color] : m_fixed) this->shape(layer, points, color);
        } else if (auto* game = GameManager::get()->m_gameLayer) {
            forEachObject(game, [&](GameObject* object) { this->addObject(game, object); });
        }
        if (m_head) {
            m_head->clear();
            if (auto* play = PlayLayer::get()) {
                bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
                for (auto* player : {play->m_player1, dual ? play->m_player2 : nullptr}) {
                    if (player && !player->m_isDead) m_head->drawDot(playerPoint(play, player == play->m_player1), kRealPoint, hitborderLook().player);
                }
            }
        }
        CCNode::visit();
    }
};

// Real Hitborders as a node in object layer space: the grown hitboxes, the path you played, your clicks.
CCNode* realHitbordersNode(Hitborders const& b, std::vector<InputEvent> const& events, int const* limit,
    std::vector<RealShape> fixed = {}) {
    // Player 1's hitbox size from an x on. Older hitborders have the sizes of the bands only.
    std::map<int, float> bandSizes;
    for (auto const& band : b.bands) {
        for (auto const& p : band) {
            if (p.size > 0.f) bandSizes[p.tick] = p.size;
        }
    }
    auto sizeAt = [&](int tick) {
        if (!b.sizes1.empty()) {
            auto it = std::upper_bound(b.sizes1.begin(), b.sizes1.end(), tick, [](int t, auto const& s) { return t < s.first; });
            return it == b.sizes1.begin() ? it->second : std::prev(it)->second;
        }
        if (bandSizes.empty()) return kDefaultHitbox;
        auto it = bandSizes.lower_bound(tick);
        if (it == bandSizes.end()) --it;
        return it->second;
    };
    std::vector<std::pair<float, float>> sizes;
    for (auto const& p : b.path1) {
        float const size = sizeAt(p.tick);
        if (sizes.empty() || sizes.back().second != size) sizes.push_back({p.x, size});
    }
    std::stable_sort(sizes.begin(), sizes.end(), [](auto const& l, auto const& r) { return l.first < r.first; });

    auto* root = CCNode::create();
    root->setTag(overlay::kBorderTag);
    int z = 0;
    auto* borders = RealBorders::create(std::move(sizes), limit != nullptr, std::move(fixed));
    root->addChild(borders, z++);
    // The path of the point, your presses and releases.
    for (auto const* points : {&b.path1, &b.path2}) {
        auto line = std::make_shared<TickChunks>();
        PathPoint const* last = nullptr;
        for (auto const& p : *points) {
            if (last && std::abs(p.x - last->x) + std::abs(p.y - last->y) < kMinStep) continue;
            if (last && p.tick - last->tick < kPathMaxGap) addTickLine(*line, {last->x, last->y}, {p.x, p.y}, kRealTrail, p.tick);
            last = &p;
        }
        root->addChild(TickTriangles::create(line, hitborderLook().player, limit), z++);
    }
    auto dots = std::make_shared<TickChunks>();
    bool const releases = cfg::flag("show-releases");
    auto clicks = events;
    std::stable_sort(clicks.begin(), clicks.end(), [](InputEvent const& l, InputEvent const& r) { return l.tick < r.tick; });
    for (auto const& e : clicks) {
        if (e.down || releases) addTickDot(*dots, {e.x, e.y}, e.down, e.tick, e.down ? 2.f : 3.f, 2.5f);
    }
    root->addChild(TickTriangles::create(dots, hitborderLook().inner, limit), z++);
    if (auto* head = borders->head()) root->addChild(head, z++);
    return root;
}
CCNode* styledHitbordersNode(HitborderLook const& look, Hitborders const& b, std::vector<InputEvent> const& events,
    int const* limit) {
    bool const fg = look.kind == HitborderKind::Gaps;
    auto hitboxArea = std::make_shared<Chunks>();
    auto hitboxEdges = std::make_shared<Chunks>();
    auto centreArea = std::make_shared<Chunks>();
    auto centreEdges = std::make_shared<Chunks>();
    auto reach = std::make_shared<Chunks>();        // gaps: where the copies got to

    // The hitbox size at a tick, from the bands (0.3.2 and later keep it). The level part the bands cover.
    std::map<int, float> sizes;
    float left = std::numeric_limits<float>::max();
    float right = std::numeric_limits<float>::lowest();
    for (auto const* bands : {&b.bands, &b.reach}) {
        for (auto const& band : *bands) {
            for (auto const& p : band) {
                if (p.size > 0.f) sizes[p.tick] = p.size;
                left = std::min({left, p.xLo, p.xHi});
                right = std::max({right, p.xLo, p.xHi});
            }
        }
    }
    auto sizeAt = [&](int tick) {
        if (sizes.empty()) return kDefaultHitbox;
        auto it = sizes.lower_bound(tick);
        if (it == sizes.end()) --it;
        return it->second;
    };

    for (auto const& band : b.bands) {
        if (band.empty()) continue;
        if (fg) {
            addSweptBand(band, *hitboxArea, hitboxEdges.get(), look.gapEdgeWidth);
            continue;
        }
        if (!sizes.empty() && (look.hitboxFill.a > 0.f || look.hitboxEdge.a > 0.f)) {
            addSweptBand(band, *hitboxArea, hitboxEdges.get(), look.hitboxWidth);
        }
        if (look.centreFill.a <= 0.f && look.centreEdge.a <= 0.f) continue;
        auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
        auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
        auto line = [&](CCPoint from, CCPoint to) { addLine(*centreEdges, from, to, look.centreWidth); };
        line(low(0), high(0));
        line(low(band.size() - 1), high(band.size() - 1));
        for (size_t i = 1; i < band.size(); ++i) {
            addQuad(*centreArea, low(i - 1), low(i), high(i), high(i - 1));
            line(low(i - 1), low(i));
            line(high(i - 1), high(i));
        }
    }
    if (fg) {
        for (auto const& band : b.reach) {
            if (!band.empty()) addSweptBand(band, *reach, nullptr, 0.f);
        }
    }

    // The path you played: the hitbox as it moved, its centre and your clicks.
    bool const widePath = fg || look.pathFill.a > 0.f || look.pathEdge.a > 0.f;
    std::vector<std::shared_ptr<TickChunks>> paths;
    std::vector<std::shared_ptr<TickChunks>> pathEdges;
    std::vector<std::shared_ptr<TickChunks>> centres;
    // One set per player: the ticks in a chunk must rise.
    for (auto const* points : {&b.path1, &b.path2}) {
        auto area = std::make_shared<TickChunks>();
        auto edges = std::make_shared<TickChunks>();
        auto centre = std::make_shared<TickChunks>();
        PathPoint const* last = nullptr;
        for (auto const& p : *points) {
            if (last && std::abs(p.x - last->x) + std::abs(p.y - last->y) < kMinStep) continue;
            if (last && p.tick - last->tick < kPathMaxGap) {
                CCPoint const from{last->x, last->y};
                CCPoint const to{p.x, p.y};
                float const half = sizeAt(p.tick) / 2.f;
                if (fg) {
                    // Blue with a dark edge under it.
                    addTickPolygon(*edges, squaresHull({{from, half + look.gapEdgeWidth}, {to, half + look.gapEdgeWidth}}), p.tick);
                    addTickPolygon(*area, squaresHull({{from, half}, {to, half}}), p.tick);
                } else {
                    if (widePath) {
                        auto const hull = squaresHull({{from, half}, {to, half}});
                        addTickPolygon(*area, hull, p.tick);
                        for (size_t i = 0; i < hull.size(); ++i) addTickLine(*edges, hull[i], hull[(i + 1) % hull.size()], look.pathWidth, p.tick);
                    }
                    addTickLine(*centre, from, to, look.lineWidth, p.tick);
                }
            }
            last = &p;
        }
        paths.push_back(area);
        pathEdges.push_back(edges);
        centres.push_back(centre);
    }
    auto dots = std::make_shared<TickChunks>();
    if (!fg) {
        bool const releases = cfg::flag("show-releases");
        auto clicks = events;
        std::stable_sort(clicks.begin(), clicks.end(), [](InputEvent const& l, InputEvent const& r) { return l.tick < r.tick; });
        for (auto const& e : clicks) {
            if (e.down || releases) addTickDot(*dots, {e.x, e.y}, e.down, e.tick, look.dotSize, look.dotSize * kRingInner);
        }
    }

    auto* root = CCNode::create();
    root->setTag(overlay::kBorderTag);
    int z = 0;
    auto state = [&](void (*apply)()) { root->addChild(GLStateNode::create(apply), z++); };
    auto add = [&](std::shared_ptr<Chunks> const& chunks, ccColor4F color) { root->addChild(Triangles::create(chunks, color), z++); };
    auto addTicks = [&](std::shared_ptr<TickChunks> const& chunks, ccColor4F color) {
        root->addChild(TickTriangles::create(chunks, color, limit), z++);
    };

    // Each shape is filled once and outlined only along its edge. Without a stencil buffer they are only filled.
    GLint stencilBits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    if (fg) {
        if (stencilBits > 0) {
            state(beginUnionPass);
            add(hitboxArea, kMask);
            state(beginReachPass);
            add(reach, kMask);
            state(beginFillPass);
            add(hitboxArea, look.survive);
            state(beginDieLaterPass);
            add(reach, look.dieLater);
            state(beginDeadlyPass);
            if (left <= right) root->addChild(ScreenFill::create(look.deadly, left, right), z++);
            // The light line: the parts of the area that the area moved a little to some side leaves uncovered.
            for (int i = 0; i < 8; ++i) {
                float const angle = static_cast<float>(i) * static_cast<float>(M_PI) / 4.f;
                state(beginShiftPass);
                auto* moved = Triangles::create(hitboxArea, kMask);
                moved->setPosition({std::cos(angle) * look.surviveLineWidth, std::sin(angle) * look.surviveLineWidth});
                root->addChild(moved, z++);
                state(beginEdgeMarkPass);
                root->addChild(ScreenFill::create(kMask, -kEverywhere, kEverywhere), z++);
            }
            state(beginInnerLinePass);
            root->addChild(ScreenFill::create(look.surviveLine, -kEverywhere, kEverywhere), z++);
            state(beginOuterLinePass);
            add(hitboxEdges, look.gapEdge);
            state(endPasses);
        } else {
            add(hitboxArea, look.survive);
        }
        for (size_t i = 0; i < paths.size(); ++i) {
            addTicks(pathEdges[i], look.gapPathEdge);
            addTicks(paths[i], look.gapPath);
        }
        // The hitbox at the head of the path, as the area covers the player (see updateHitborders).
        if (limit) {
            auto* head = CCDrawNode::create();
            head->setBlendFunc({GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA});
            head->setTag(kHeadHitboxTag);
            root->addChild(head, z++);
        }
        return root;
    }
    if (stencilBits > 0) {
        state(beginAreasPass);
        add(centreArea, kMask);
        state(beginRedMarkPass);
        add(hitboxArea, kMask);
        if (look.outside.a > 0.f && !sizes.empty() && left <= right) {
            state(beginOutsidePass);
            root->addChild(ScreenFill::create(look.outside, left, right), z++);
        }
        state(beginRedFillPass);
        add(hitboxArea, look.hitboxFill);
        state(beginRedBorderPass);
        add(hitboxEdges, look.hitboxEdge);
        state(beginOrangeFillPass);
        add(centreArea, look.centreFill);
        state(beginOrangeBorderPass);
        add(centreEdges, look.centreEdge);
        if (widePath) {
            for (size_t i = 0; i < paths.size(); ++i) {
                state(beginUnionPass);
                addTicks(paths[i], kMask);
                state(beginFillPass);
                addTicks(paths[i], look.pathFill);
                state(beginBorderPass);
                addTicks(pathEdges[i], look.pathEdge);
            }
        }
        state(endPasses);
    } else {
        add(hitboxArea, look.hitboxFill);
        add(centreArea, look.centreFill);
        if (widePath) {
            for (auto const& area : paths) addTicks(area, look.pathFill);
        }
    }
    for (auto const& centre : centres) addTicks(centre, look.line);
    addTicks(dots, look.line);
    return root;
}

} // namespace

std::vector<HitborderLegendLine> hitborderLegend() {
    auto const& look = hitborderLook();
    ccColor3B const grey{200, 200, 200};
    std::vector<HitborderLegendLine> lines;
    // A colour as text: too dark to read is grey.
    auto add = [&](ccColor4F a, ccColor4F b, char const* line) {
        auto const& c = a.a > 0.f ? a : b;
        if (c.a <= 0.f) return;
        ccColor3B const rgb{static_cast<GLubyte>(c.r * 255.f), static_cast<GLubyte>(c.g * 255.f), static_cast<GLubyte>(c.b * 255.f)};
        lines.push_back({colourName(c.r, c.g, c.b), rgb.r + rgb.g + rgb.b < 150 ? grey : rgb, line});
    };
    switch (look.kind) {
        case HitborderKind::Gaps:
            add(look.survive, {}, "Where you can be and survive");
            add(look.dieLater, {}, "You can get there, but die later");
            add(look.deadly, {}, "You die there, or cannot get there");
            add(look.gapPath, {}, "The path you played");
            lines.push_back({"", grey, "Die later needs hitborders made with 1.0.0-beta or later"});
            return lines;
        case HitborderKind::Real:
            lines.push_back({"", grey, "Every hitbox grown by yours: your icon is a point"});
            add(look.hazard, {}, "Spikes and saws");
            add(look.solid, {}, "Blocks");
            add(look.passable, {}, "Blocks you go through");
            add(look.other, {}, "Orbs, pads, portals");
            add(look.inner, {}, "Where your inner hitbox hits a block");
            break;
        default:
            add(look.hitboxEdge, look.hitboxFill, "Where your hitbox can be");
            add(look.centreEdge, look.centreFill, "Where the centre of your icon can be");
            add(look.pathEdge, look.line, "The path you played");
            add(look.outside, {}, "Where your hitbox cannot be");
            break;
    }
    lines.push_back({"", grey, "Dots where you pressed, rings where you released"});
    return lines;
}

// The hitborders as a node in object layer space. `limit`: the last raw tick of the path shown, nullptr: all of it.
CCNode* hitbordersNode(Hitborders const& b, std::vector<InputEvent> const& events, int const* limit) {
    auto const& look = hitborderLook();
    if (look.kind == HitborderKind::Real) return realHitbordersNode(b, events, limit);
    return styledHitbordersNode(look, b, events, limit);
}

// A cube in front of a triple spike, searched like the hitborders of a run: at every step a copy on the ground can
// jump or not, copies that touch a spike die. A picture of `size` points as the hitborders look now.
CCNode* hitbordersPreview(CCSize size) {
    auto const& look = hitborderLook();
    // A cube at normal speed and 240 steps a second: 1.298 units a step, a jump 64 units high and 104 steps long.
    constexpr float kSpeed = 311.58f / 240.f;
    constexpr int kJumpSteps = 104;
    constexpr float kGravity = 8.f * 64.f / (kJumpSteps * kJumpSteps);
    constexpr float kJump = kGravity * kJumpSteps / 2.f;
    constexpr float kGround = 15.f;   // the centre of a cube on the ground
    constexpr float kFrom = -150.f;
    constexpr float kTo = 560.f;
    constexpr float kSpikes = 180.f;  // the left edge of the triple spike
    std::vector<CCRect> hazards;
    for (int i = 0; i < 3; ++i) hazards.push_back({kSpikes + 30.f * static_cast<float>(i) + 12.f, 9.f, 6.f, 12.f});
    auto dies = [&](float x, float y) {
        CCRect const box{x - 15.f, y - 15.f, 30.f, 30.f};
        return std::any_of(hazards.begin(), hazards.end(), [&](CCRect const& h) { return box.intersectsRect(h); });
    };
    struct Copy {
        float y = kGround;
        float vy = 0.f;
        bool ground = true;
    };
    auto move = [&](Copy c, bool jump) {
        if (c.ground && jump) {
            c.vy = kJump;
            c.ground = false;
        }
        if (!c.ground) {
            c.y += c.vy;
            c.vy -= kGravity;
            if (c.y <= kGround) {
                c.y = kGround;
                c.vy = 0.f;
                c.ground = true;
            }
        }
        return c;
    };

    // The search, step by step, with the copies that are the same merged.
    std::vector<SearchStep> steps;
    std::vector<Copy> copies = {Copy{}};
    int const count = static_cast<int>((kTo - kFrom) / kSpeed);
    for (int t = 0; t <= count; ++t) {
        float const x = kFrom + static_cast<float>(t) * kSpeed;
        SearchStep step;
        step.tick = t;
        step.size = 30.f;
        step.fresh = t == 0;
        std::vector<Copy> next;
        if (t == 0) {
            next = copies;
        } else {
            for (size_t i = 0; i < copies.size(); ++i) {
                for (bool jump : {false, true}) {
                    if (jump && !copies[i].ground) continue;
                    auto const c = move(copies[i], jump);
                    if (dies(x, c.y)) continue;
                    auto same = std::find_if(next.begin(), next.end(), [&](Copy const& o) {
                        return o.ground == c.ground && std::abs(o.y - c.y) < 0.01f && std::abs(o.vy - c.vy) < 0.001f;
                    });
                    size_t const kept = static_cast<size_t>(same - next.begin());
                    if (same == next.end()) next.push_back(c);
                    CopyLink link;
                    link.parent = static_cast<uint16_t>(i);
                    link.down = jump ? 1 : 0;
                    link.kept = static_cast<uint16_t>(kept);
                    step.links.push_back(link);
                }
            }
        }
        for (auto const& c : next) {
            step.x.push_back(x);
            step.copies.push_back({c.y, c.vy});
        }
        copies = std::move(next);
        steps.push_back(std::move(step));
    }

    // Your run: the jump in the middle of its window.
    Hitborders b;
    b.bands = searchBands(steps);
    b.reach = searchBands(steps, 1.f, 10.f, 6, false);
    b.sizes1.push_back({0, 30.f});
    float const click = kSpikes + 45.f - kSpeed * kJumpSteps / 2.f;
    int const clickStep = static_cast<int>(std::lround((click - kFrom) / kSpeed));
    Copy you;
    std::vector<InputEvent> events;
    for (int t = 0; t <= count; ++t) {
        float const x = kFrom + static_cast<float>(t) * kSpeed;
        if (t > 0) you = move(you, t == clickStep);
        b.path1.push_back({t, x, you.y});
        if (t == clickStep || t == clickStep + 40) {
            InputEvent e;
            e.down = t == clickStep;
            e.tick = t;
            e.x = x;
            e.y = you.y;
            events.push_back(e);
        }
    }

    // The level as the hitborders replay shows it (layout mode): grey background and ground, black spikes.
    float const scale = size.height / 150.f;
    float const left = 225.f - size.width / 2.f / scale;    // the triple spike in the middle
    auto* level = CCNode::create();
    level->setScale(scale);
    level->setPosition({-left * scale, 28.f * scale});
    for (int i = 0; i < 3; ++i) {
        if (auto* spike = CCSprite::createWithSpriteFrameName("spike_01_001.png")) {
            spike->setPosition({kSpikes + 30.f * static_cast<float>(i) + 15.f, 15.f});
            spike->setColor({0, 0, 0});
            level->addChild(spike, 0);
        }
    }
    CCNode* borders = nullptr;
    if (look.kind == HitborderKind::Real) {
        float const half = 15.f;
        std::vector<RealShape> shapes;
        for (auto const& h : hazards) shapes.push_back({kRealHazardLayer, grownRect(h, half), hitborderLook().hazard});
        CCRect const ground{kFrom - 200.f, -200.f, kTo - kFrom + 400.f, 200.f};
        shapes.push_back({kRealSolidLayer, grownRect(ground, half), hitborderLook().solid});
        shapes.push_back({kRealInnerLayer, grownRect(ground, half * kRealInnerScale), hitborderLook().inner});
        borders = realHitbordersNode(b, events, nullptr, std::move(shapes));
    } else {
        borders = styledHitbordersNode(look, b, events, nullptr);
    }
    level->addChild(borders, 1);

    auto* canvas = CCRenderTexture::create(static_cast<int>(size.width), static_cast<int>(size.height),
        kCCTexture2DPixelFormat_RGBA8888, GL_DEPTH24_STENCIL8);
    if (!canvas) return CCNode::create();
    canvas->beginWithClear(62.f / 255.f, 67.f / 255.f, 81.f / 255.f, 1.f, 1.f, 0);
    if (auto* bg = CCSprite::create("game_bg_01_001.png")) {
        bg->setColor({62, 67, 81});
        bg->setAnchorPoint({0.f, 0.f});
        bg->setScale(std::max(size.width / bg->getContentSize().width, size.height / bg->getContentSize().height));
        bg->visit();
    }
    float const floor = 28.f * scale;
    if (auto* probe = CCSprite::create("groundSquare_01_001.png")) {
        float const tile = probe->getContentSize().width * scale;
        for (float x = 0.f; x < size.width; x += tile) {
            auto* ground = CCSprite::create("groundSquare_01_001.png");
            ground->setColor({48, 52, 64});
            ground->setScale(scale);
            ground->setAnchorPoint({0.f, 1.f});
            ground->setPosition({x, floor});
            ground->visit();
        }
    }
    if (auto* line = CCSprite::createWithSpriteFrameName("floorLine_001.png")) {
        line->setScaleX(size.width / line->getContentSize().width);
        line->setScaleY(0.5f);
        line->setPosition({size.width / 2.f, floor});
        line->visit();
    }
    level->visit();
    canvas->end();
    auto* picture = CCSprite::createWithTexture(canvas->getSprite()->getTexture());
    if (!picture) return CCNode::create();
    picture->setFlipY(true);
    return picture;
}

// Draws the hitborders under the markers while their replay runs, or removes them.
void drawHitborders(PlayLayer* play) {
    auto& s = Session::get();
    auto* container = overlay::markerContainer(play);
    if (!container) return;
    container->removeChildByTag(overlay::kBorderTag, true);
    s.trailTick = -1;
    if (bordersShown(s)) container->addChild(hitbordersNode(s.borders, s.source.events, &s.trailTick), -1);
}

void setHitborderStyle(HitborderStyle style) {
    Mod::get()->setSavedValue<std::string>("hitborders-style", kHitborderStyles[static_cast<size_t>(style)]);
    resetHitborderLook();
}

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
        if (s.levelLook == LevelLook::Layout) reopenLevel(play, LevelLook::Usual);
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
    // The path is shown up to where the replay is.
    if (root) {
        s.trailTick = currentTick(play);
        drawHeadHitboxes(play, root);
    }
}

namespace {

void startBorderReplay(PlayLayer* play) {
    auto& s = Session::get();
    if (!resultsForLevel(play) || s.borders.empty() || s.drivesInput()) return;
    s.borderReplay = true;
    s.borderReplayRan = false;
    refreshDisplay(play);
    if (!play->m_isPaused) play->pauseGame(false);
    beginReplay(play);
}

} // namespace

void playHitborders(PlayLayer* play) {
    auto& s = Session::get();
    if (!play || !play->m_level || s.borders.empty()) return;
    if (s.levelLook == LevelLook::Layout) {
        startBorderReplay(play);
        return;
    }
    // The replay runs in layout mode.
    reopenLevel(play, LevelLook::Layout, startBorderReplay);
}

} // namespace tc

using namespace tc;

namespace {

// Layout mode of the hitborders: no decoration and no objects you cannot touch (hidden, not removed: what moves or
// turns with them still does).
bool layoutHides(GameObject* object) {
    // 44 is the practice checkpoint.
    bool const decoration = object->m_objectType == GameObjectType::Decoration && object->m_objectID != 44 &&
        object->m_objectID != 38 && object->m_objectID != 747 && object->m_objectID != 749;
    return decoration || object->m_isNoTouch;
}

// Blocks, spikes and the like are black; orbs, pads, portals and speed changes keep their colours.
bool layoutBlack(GameObject* object) {
    switch (object->m_objectType) {
        case GameObjectType::Solid: case GameObjectType::Hazard: case GameObjectType::Breakable:
        case GameObjectType::Slope: case GameObjectType::AnimatedHazard: return true;
        default: return false;
    }
}


bool layoutLoaded() {
    return Session::get().levelLook == LevelLook::Layout;
}

bool layoutLoadBlack(GameObject* object) {
    return layoutLoaded() && layoutBlack(object);
}

constexpr ccColor3B kLayoutBlack{0, 0, 0};

} // namespace

class $modify(TCLayoutPlayLayer, PlayLayer) {
    void addObject(GameObject* object) {
        if (!layoutLoaded()) return PlayLayer::addObject(object);
        if (layoutSkipsTrigger(object->m_objectID)) {
            object->m_isHide = true;
            return;
        }
        object->m_hasNoGlow = true;
        object->m_activeMainColorID = -1;
        object->m_activeDetailColorID = -1;
        object->m_baseUsesHSV = false;
        object->m_detailUsesHSV = false;
        // Blending adds the colour to what is behind: black would not show.
        if (layoutBlack(object)) {
            object->m_shouldBlendBase = false;
            object->m_shouldBlendDetail = false;
            object->m_baseOrDetailBlending = false;
        }
        // Hidden objects you can touch are shown.
        object->m_isHide = layoutHides(object);
        object->setOpacity(255);
        PlayLayer::addObject(object);
        if (layoutBlack(object)) {
            object->setObjectColor(kLayoutBlack);
            object->setChildColor(kLayoutBlack);
        }
    }
};

class $modify(TCLayoutColors, PlayLayer) {
    void updateColor(ccColor3B& color, float fadeTime, int colorID, bool blending, float opacity, ccHSVValue& copyHSV,
        int colorIDToCopy, bool copyOpacity, EffectGameObject* callerObject, int unk1, int unk2) {
        if (layoutLoaded()) {
            switch (colorID) {
                case 1000: case 1013: case 1014: color = {62, 67, 81}; break;   // background, middleground
                case 1001: case 1009: color = {48, 52, 64}; break;              // ground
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
        if (!layoutLoaded() || !PlayLayer::get()) return;
        m_isHide = layoutHides(this);
    }

    bool shouldBlendColor(GJSpriteColor* color, bool mainColor) {
        if (layoutLoadBlack(this)) return false;
        return GameObject::shouldBlendColor(color, mainColor);
    }

    // Black, without the black colour channel: GD keeps no colour of its own for objects moved onto it.
    void setObjectColor(ccColor3B const& color) {
        GameObject::setObjectColor(layoutLoadBlack(this) ? kLayoutBlack : color);
    }

    void setChildColor(ccColor3B const& color) {
        GameObject::setChildColor(layoutLoadBlack(this) ? kLayoutBlack : color);
    }
};
