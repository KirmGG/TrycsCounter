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

// Where the hitbox can be (red), where the centre of the icon can be (orange), the path you played (white).
constexpr float kRedLine = 1.2f;
constexpr float kOrangeLine = 0.9f;
constexpr float kPathLine = 1.f;
constexpr float kCentreLine = 0.7f;
constexpr float kDotRadius = 3.f;
constexpr float kRingInner = 1.8f;
// A longer step of the path is a teleport or a respawn.
constexpr int kPathMaxGap = 40;
constexpr float kDefaultHitbox = 30.f;   // a cube's, for hitborders made before the size was kept

constexpr ccColor4F kMask{1.f, 1.f, 1.f, 1.f};
constexpr ccColor4F kRedFill{0.9f, 0.18f, 0.2f, 0.55f};
constexpr ccColor4F kRedBorder{0.92f, 0.18f, 0.18f, 1.f};
constexpr ccColor4F kOrangeFill{0.9f, 0.55f, 0.12f, 0.5f};
constexpr ccColor4F kOrangeBorder{1.f, 0.59f, 0.12f, 1.f};
constexpr ccColor4F kPathFill{1.f, 0.86f, 0.86f, 0.45f};
constexpr ccColor4F kPathBorder{1.f, 0.93f, 0.93f, 1.f};
constexpr ccColor4F kPathCentre{1.f, 1.f, 1.f, 0.95f};

// Stencil passes: the bands of all clicks become one shape, filled once and outlined only along its edge.
constexpr GLint kStencilFree = 0x80;   // not drawn on yet
constexpr GLint kStencilUnion = 0x01;  // inside the bands (red: where the hitbox can be)
constexpr GLint kStencilCentre = 0x02; // where the centre of the icon can be (orange)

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

// A band as the hitbox square sweeps it. The low edge follows the corner of the square that leads
// downwards (bottom right going up, bottom left going down), the high edge the one that leads upwards.
void addSweptBand(Band const& band, Chunks& area, Chunks& edges) {
    auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
    auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
    auto half = [&](size_t i) { return band[i].size / 2.f; };
    auto line = [&](CCPoint from, CCPoint to) { addLine(edges, from, to, kRedLine); };
    for (size_t i = 1; i < band.size(); ++i) {
        addPolygon(area, squaresHull({{low(i - 1), half(i - 1)}, {low(i), half(i)}, {high(i), half(i)}, {high(i - 1), half(i - 1)}}));
    }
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

// A dot (press) or a ring (release).
void addTickDot(TickChunks& chunks, CCPoint centre, bool filled, int tick) {
    constexpr int kSides = 16;
    auto at = [&](int i, float r) {
        float const angle = static_cast<float>(i) * 2.f * static_cast<float>(M_PI) / kSides;
        return centre + CCPoint{std::cos(angle) * r, std::sin(angle) * r};
    };
    for (int i = 0; i < kSides; ++i) {
        if (filled) addTickPolygon(chunks, {centre, at(i, kDotRadius), at(i + 1, kDotRadius)}, tick);
        else addTickPolygon(chunks, {at(i, kRingInner), at(i, kDotRadius), at(i + 1, kDotRadius), at(i + 1, kRingInner)}, tick);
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

} // namespace

// The hitborders as a node in object layer space. `limit`: the last raw tick of the path shown, nullptr: all of it.
CCNode* hitbordersNode(Hitborders const& b, std::vector<InputEvent> const& events, int const* limit) {
    auto red = std::make_shared<Chunks>();
    auto redEdges = std::make_shared<Chunks>();
    auto orange = std::make_shared<Chunks>();
    auto orangeEdges = std::make_shared<Chunks>();

    // The hitbox size at a tick, from the bands (0.3.2 and later keep it).
    std::map<int, float> sizes;
    for (auto const& band : b.bands) {
        for (auto const& p : band) {
            if (p.size > 0.f) sizes[p.tick] = p.size;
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
        if (!sizes.empty()) addSweptBand(band, *red, *redEdges);
        auto low = [&](size_t i) { return CCPoint{band[i].xLo, band[i].yLo}; };
        auto high = [&](size_t i) { return CCPoint{band[i].xHi, band[i].yHi}; };
        auto line = [&](CCPoint from, CCPoint to) { addLine(*orangeEdges, from, to, kOrangeLine); };
        line(low(0), high(0));
        line(low(band.size() - 1), high(band.size() - 1));
        for (size_t i = 1; i < band.size(); ++i) {
            addQuad(*orange, low(i - 1), low(i), high(i), high(i - 1));
            line(low(i - 1), low(i));
            line(high(i - 1), high(i));
        }
    }

    // The path you played: the hitbox as it moved, its centre and your clicks.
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
                auto const hull = squaresHull({{from, sizeAt(p.tick) / 2.f}, {to, sizeAt(p.tick) / 2.f}});
                addTickPolygon(*area, hull, p.tick);
                for (size_t i = 0; i < hull.size(); ++i) addTickLine(*edges, hull[i], hull[(i + 1) % hull.size()], kPathLine, p.tick);
                addTickLine(*centre, from, to, kCentreLine, p.tick);
            }
            last = &p;
        }
        if (area->empty()) continue;
        paths.push_back(area);
        pathEdges.push_back(edges);
        centres.push_back(centre);
    }
    auto dots = std::make_shared<TickChunks>();
    bool const releases = cfg::flag("show-releases");
    auto clicks = events;
    std::stable_sort(clicks.begin(), clicks.end(), [](InputEvent const& l, InputEvent const& r) { return l.tick < r.tick; });
    for (auto const& e : clicks) {
        if (e.down || releases) addTickDot(*dots, {e.x, e.y}, e.down, e.tick);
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
    if (stencilBits > 0) {
        state(beginAreasPass);
        add(orange, kMask);
        state(beginRedMarkPass);
        add(red, kMask);
        state(beginRedFillPass);
        add(red, kRedFill);
        state(beginRedBorderPass);
        add(redEdges, kRedBorder);
        state(beginOrangeFillPass);
        add(orange, kOrangeFill);
        state(beginOrangeBorderPass);
        add(orangeEdges, kOrangeBorder);
        for (size_t i = 0; i < paths.size(); ++i) {
            state(beginUnionPass);
            addTicks(paths[i], kMask);
            state(beginFillPass);
            addTicks(paths[i], kPathFill);
            state(beginBorderPass);
            addTicks(pathEdges[i], kPathBorder);
        }
        state(endPasses);
    } else {
        add(red, kRedFill);
        add(orange, kOrangeFill);
        for (auto const& area : paths) addTicks(area, kPathFill);
    }
    for (auto const& centre : centres) addTicks(centre, kPathCentre);
    addTicks(dots, kPathCentre);
    return root;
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
    // The path is shown up to where the replay is.
    if (root) s.trailTick = currentTick(play);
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


bool layoutLoadBlack(GameObject* object) {
    return Session::get().layoutLoad && layoutBlack(object);
}

} // namespace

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
            object->setObjectColor({0, 0, 0});
            object->setChildColor({0, 0, 0});
        }
    }
};

class $modify(TCLayoutColors, PlayLayer) {
    void updateColor(ccColor3B& color, float fadeTime, int colorID, bool blending, float opacity, ccHSVValue& copyHSV,
        int colorIDToCopy, bool copyOpacity, EffectGameObject* callerObject, int unk1, int unk2) {
        if (Session::get().layoutLoad) {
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
        if (!Session::get().layoutLoad || !PlayLayer::get()) return;
        m_isHide = layoutHides(this);
    }

    bool shouldBlendColor(GJSpriteColor* color, bool mainColor) {
        if (layoutLoadBlack(this)) return false;
        return GameObject::shouldBlendColor(color, mainColor);
    }

    // Black, without the black colour channel: GD keeps no colour of its own for objects moved onto it.
    void setObjectColor(ccColor3B const& color) {
        GameObject::setObjectColor(layoutLoadBlack(this) ? ccColor3B{0, 0, 0} : color);
    }

    void setChildColor(ccColor3B const& color) {
        GameObject::setChildColor(layoutLoadBlack(this) ? ccColor3B{0, 0, 0} : color);
    }
};
