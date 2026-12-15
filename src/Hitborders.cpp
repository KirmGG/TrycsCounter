// Hitborders: drawing where the players can be, and the replay that shows it in layout mode.

#include "App.hpp"
#include <Geode/modify/GameObject.hpp>
#include <Geode/modify/PlayLayer.hpp>

#include <array>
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
constexpr float kDefaultHitbox = 30.f;   // a cube's, for hitborders made before the size was kept
constexpr int kTrailTag = 1;

constexpr ccColor4F kMask{1.f, 1.f, 1.f, 1.f};
constexpr ccColor4F kBandFill{1.f, 0.5f, 0.f, 0.25f};
constexpr ccColor4F kBandBorder{1.f, 0.5f, 0.f, 1.f};
constexpr ccColor4F kTrail{1.f, 1.f, 1.f, 0.9f};

// Frame Gaps look.
constexpr ccColor4F kFgSurvive{0.50f, 0.78f, 0.53f, 0.9f};
constexpr ccColor4F kFgSurviveLine{0.70f, 0.94f, 0.72f, 1.f};
constexpr ccColor4F kFgOutline{0.10f, 0.24f, 0.13f, 1.f};
constexpr ccColor4F kFgDieLater{0.93f, 0.56f, 0.46f, 0.85f};
constexpr ccColor4F kFgDeadly{0.88f, 0.29f, 0.29f, 0.82f};
constexpr ccColor4F kFgPath{0.16f, 0.63f, 0.97f, 1.f};
constexpr ccColor4F kFgPathOutline{0.08f, 0.17f, 0.33f, 1.f};
constexpr float kFgLineWidth = 4.f;
constexpr float kFgOutlineWidth = 1.5f;
constexpr int kTrailOutlineTag = 2;
constexpr int kHitboxTag = 3;
constexpr ccColor4F kFgHitbox{0.35f, 0.6f, 0.95f, 0.85f};
constexpr ccColor4F kFgHitboxEdge{0.85f, 0.25f, 0.35f, 1.f};

// Stencil passes: the bands of all clicks become one shape, filled once and outlined only along its edge.
constexpr GLint kStencilFree = 0x80;   // not drawn on yet
constexpr GLint kStencilUnion = 0x01;  // inside the bands
constexpr GLint kStencilReach = 0x02;  // Frame Gaps: where the copies got to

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

// Frame Gaps: where the copies got to, as a second shape.
void beginReachPass() {
    glStencilMask(kStencilReach);
    glStencilFunc(GL_ALWAYS, kStencilReach, 0xFF);
}

// Frame Gaps: where the copies got to and die later, once.
void beginDieLaterPass() {
    glStencilMask(kStencilFree);
    glStencilFunc(GL_EQUAL, kStencilFree | kStencilReach, kStencilFree | kStencilReach);
}

// Frame Gaps: the rest of the screen.
void beginDeadlyPass() {
    glStencilFunc(GL_EQUAL, kStencilFree, kStencilFree);
}

// Frame Gaps: the light line on the inner side of the edge, then the dark one on the outer side.
void beginInnerLinePass() {
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, kStencilUnion, kStencilUnion);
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

bool frameGaps() {
    return cfg::flag("framegaps-hitborders");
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

// The screen in one colour, from x = `left` to `right`.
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

void addQuad(Chunks& chunks, CCPoint a, CCPoint b, CCPoint c, CCPoint d) {
    auto& v = chunks[chunkOf(a.x)];
    for (auto const& p : {a, b, c, a, c, d}) v.push_back({p.x, p.y});
}

// A line twice as wide as the border (the stencil shows one half), a little longer at both ends so the joints close.
void addLine(Chunks& chunks, CCPoint from, CCPoint to, float width = kBorderWidth) {
    auto const d = to - from;
    float const length = d.getLength();
    if (length < 1e-3f) return;
    auto const along = d * (width / 2.f / length);
    CCPoint const across{-along.y * 2.f, along.x * 2.f};
    auto const a = from - along;
    auto const b = to + along;
    addQuad(chunks, a + across, b + across, b - across, a - across);
}

// The convex hull of squares (centre, half side) that do not turn: where a hitbox is between them.
std::vector<CCPoint> squaresHull(std::vector<std::pair<CCPoint, float>> const& squares) {
    std::vector<CCPoint> points;
    for (auto const& [c, a] : squares) {
        for (auto const& corner : {CCPoint{-a, -a}, CCPoint{a, -a}, CCPoint{a, a}, CCPoint{-a, a}}) points.push_back(c + corner);
    }
    std::sort(points.begin(), points.end(), [](CCPoint const& p, CCPoint const& q) { return p.x < q.x || (p.x == q.x && p.y < q.y); });
    auto cross = [](CCPoint const& o, CCPoint const& p, CCPoint const& q) { return (p.x - o.x) * (q.y - o.y) - (p.y - o.y) * (q.x - o.x); };
    std::vector<CCPoint> hull(points.size() * 2);
    size_t k = 0;
    for (size_t i = 0; i < points.size(); ++i) {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.f) --k;
        hull[k++] = points[i];
    }
    for (size_t i = points.size() - 1, low = k + 1; i-- > 0;) {
        while (k >= low && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.f) --k;
        hull[k++] = points[i];
    }
    hull.resize(k > 1 ? k - 1 : k);
    return hull;
}

void addPolygon(Chunks& chunks, std::vector<CCPoint> const& polygon) {
    if (polygon.size() < 3) return;
    auto& v = chunks[chunkOf(polygon[0].x)];
    for (size_t i = 1; i + 1 < polygon.size(); ++i) {
        for (auto const& p : {polygon[0], polygon[i], polygon[i + 1]}) v.push_back({p.x, p.y});
    }
}

// Frame Gaps: a band as the hitbox square sweeps it. The low edge follows the corner of the square that leads
// downwards (bottom right going up, bottom left going down), the high edge the one that leads upwards.
void addSweptBand(Band const& band, Chunks& area, Chunks* edges, Chunks* inner) {
    auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
    auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
    auto half = [&](size_t i) { return band[i].size / 2.f; };
    auto line = [&](CCPoint from, CCPoint to) {
        if (edges) addLine(*edges, from, to, kFgOutlineWidth);
        if (inner) addLine(*inner, from, to, kFgLineWidth);
    };
    for (size_t i = 1; i < band.size(); ++i) {
        addPolygon(area, squaresHull({{low(i - 1), half(i - 1)}, {low(i), half(i)}, {high(i), half(i)}, {high(i - 1), half(i - 1)}}));
    }
    if (!edges && !inner) return;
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

} // namespace

// The hitborders as a node in object layer space. `wholePath`: the run's path drawn at once (the editor), else
// empty trail nodes that grow while the replay plays.
CCNode* hitbordersNode(Hitborders const& b, bool wholePath) {
    bool const fg = frameGaps();
    auto shape = std::make_shared<Chunks>();
    auto reach = std::make_shared<Chunks>();
    auto edges = std::make_shared<Chunks>();      // the edges of the bands, and the run's own path
    auto innerLines = std::make_shared<Chunks>(); // Frame Gaps: the light line inside the edges
    auto path = std::make_shared<Chunks>();
    auto pathOutline = std::make_shared<Chunks>();

    // The hitbox size at a tick, from the bands (0.3.2 and later keep it).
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

    // The run's own path: seen only where there is no band (Frame Gaps draws it as the trail).
    for (auto const* points : {&b.path1, &b.path2}) {
        PathPoint const* last = nullptr;
        for (auto const& p : *points) {
            left = std::min(left, p.x);
            right = std::max(right, p.x);
            if (last && std::abs(p.x - last->x) + std::abs(p.y - last->y) < kMinStep) continue;
            if (last && p.tick - last->tick < 40) {
                CCPoint const from{last->x, last->y};
                CCPoint const to{p.x, p.y};
                if (!fg) {
                    addLine(*edges, from, to);
                    if (wholePath) addLine(*path, from, to, kTrailRadius * 2.f);
                } else if (wholePath) {
                    float const half = sizeAt(p.tick) / 2.f;
                    addPolygon(*pathOutline, squaresHull({{from, half + kFgOutlineWidth}, {to, half + kFgOutlineWidth}}));
                    addPolygon(*path, squaresHull({{from, half}, {to, half}}));
                }
            }
            last = &p;
        }
    }

    // Where the players can be.
    if (fg) {
        for (auto const& band : b.bands) {
            if (!band.empty()) addSweptBand(band, *shape, edges.get(), innerLines.get());
        }
        for (auto const& band : b.reach) {
            if (!band.empty()) addSweptBand(band, *reach, nullptr, nullptr);
        }
    } else {
        for (auto const& band : b.bands) {
            auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
            auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
            if (band.empty()) continue;
            auto line = [&](CCPoint from, CCPoint to) { addLine(*edges, from, to); };
            line(low(0), high(0));
            line(low(band.size() - 1), high(band.size() - 1));
            for (size_t i = 1; i < band.size(); ++i) {
                addQuad(*shape, low(i - 1), low(i), high(i), high(i - 1));
                line(low(i - 1), low(i));
                line(high(i - 1), high(i));
            }
        }
    }

    auto* root = CCNode::create();
    root->setTag(overlay::kBorderTag);
    int z = 0;
    auto state = [&](void (*apply)()) { root->addChild(GLStateNode::create(apply), z++); };
    auto add = [&](std::shared_ptr<Chunks> const& chunks, ccColor4F color) { root->addChild(Triangles::create(chunks, color), z++); };

    // Without a stencil buffer the bands are only filled, not merged.
    GLint stencilBits = 0;
    glGetIntegerv(GL_STENCIL_BITS, &stencilBits);
    if (stencilBits > 0 && fg) {
        state(beginUnionPass);
        add(shape, kMask);
        state(beginReachPass);
        add(reach, kMask);
        state(beginFillPass);
        add(shape, kFgSurvive);
        state(beginDieLaterPass);
        add(reach, kFgDieLater);
        state(beginDeadlyPass);
        if (left <= right) root->addChild(ScreenFill::create(kFgDeadly, left, right), z++);
        state(beginInnerLinePass);
        add(innerLines, kFgSurviveLine);
        state(beginOuterLinePass);
        add(edges, kFgOutline);
        state(endPasses);
    } else if (stencilBits > 0) {
        state(beginUnionPass);
        add(shape, kMask);
        state(beginFillPass);
        add(shape, kBandFill);
        state(beginBorderPass);
        add(edges, kBandBorder);
        state(endPasses);
    } else {
        add(shape, fg ? kFgSurvive : kBandFill);
    }

    if (wholePath) {
        if (fg) add(pathOutline, kFgPathOutline);
        add(path, fg ? kFgPath : kTrail);
        return root;
    }
    // Frame Gaps: the trail has a dark edge under it.
    if (fg) {
        auto* outline = blendedDrawNode();
        outline->setTag(kTrailOutlineTag);
        root->addChild(outline, z++);
    }
    auto* trail = blendedDrawNode();
    trail->setTag(kTrailTag);
    root->addChild(trail, z++);
    // Frame Gaps: the hitbox of the player at the head of the trail, as the area covers the player.
    if (fg) {
        auto* hitbox = blendedDrawNode();
        hitbox->setTag(kHitboxTag);
        root->addChild(hitbox, z++);
    }
    return root;
}

// Draws the hitborders under the markers while their replay runs, or removes them.
void drawHitborders(PlayLayer* play) {
    auto& s = Session::get();
    auto* container = overlay::markerContainer(play);
    if (!container) return;
    container->removeChildByTag(overlay::kBorderTag, true);
    s.trailTick = -1;
    s.trailLast = {};
    if (bordersShown(s)) container->addChild(hitbordersNode(s.borders, false), -1);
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
    // Frame Gaps: as wide as the hitbox, blue with a dark edge.
    auto* outline = static_cast<CCDrawNode*>(root->getChildByTag(kTrailOutlineTag));
    int const tick = currentTick(play);
    if (tick < s.trailTick) {
        trail->clear();
        if (outline) outline->clear();
        s.trailLast = {};
    }
    s.trailTick = tick;
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    if (auto* hitbox = static_cast<CCDrawNode*>(root->getChildByTag(kHitboxTag))) {
        hitbox->clear();
        for (auto* player : {play->m_player1, dual ? play->m_player2 : nullptr}) {
            if (!player || player->m_isDead) continue;
            auto const c = playerPoint(play, player == play->m_player1);
            float const a = player->getObjectRect().size.height / 2.f;
            CCPoint corners[4] = {c + CCPoint{-a, -a}, c + CCPoint{a, -a}, c + CCPoint{a, a}, c + CCPoint{-a, a}};
            hitbox->drawPolygon(corners, 4, kFgHitbox, 1.f, kFgHitboxEdge);
        }
    }
    for (size_t p = 0; p < (dual ? 2u : 1u); ++p) {
        auto* player = p == 0 ? play->m_player1 : play->m_player2;
        auto& last = s.trailLast[p];
        if (!player || player->m_isDead) {
            last.reset();
            continue;
        }
        auto const now = playerPoint(play, p == 0);
        if (last && now.getDistance(*last) < 1.f) continue;
        if (last && now.getDistance(*last) < kTrailMaxStep) {
            if (outline) {
                // The hitbox square as it moves, without turning.
                float const half = player->getObjectRect().size.height / 2.f;
                auto edge = squaresHull({{*last, half + kFgOutlineWidth}, {now, half + kFgOutlineWidth}});
                auto fill = squaresHull({{*last, half}, {now, half}});
                outline->drawPolygon(edge.data(), static_cast<unsigned>(edge.size()), kFgPathOutline, 0.f, kFgPathOutline);
                trail->drawPolygon(fill.data(), static_cast<unsigned>(fill.size()), kFgPath, 0.f, kFgPath);
            } else {
                trail->drawSegment(*last, now, kTrailRadius, kTrail);
            }
        }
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
