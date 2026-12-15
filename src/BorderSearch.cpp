// Make Hitborders: where the players can be, found by copies of them that try both button states at every step
// while the run plays.

#include "App.hpp"

#include <functional>
#include <tuple>
#include <unordered_map>

namespace tc {

namespace {

// Copies kept per player after each step: more fills the bands more finely but takes longer.
constexpr size_t kKeptCopies = 384;
// A step of the player longer than this is a respawn or a teleport: the search starts again from it.
constexpr float kJumpDistance = 60.f;
// A copy made from the player itself has no copy it came from.
constexpr uint16_t kNoParent = 0xFFFF;
// No player moves this far in one physics step: only a teleport or a spider jump does.
constexpr float kMaxStepMove = 40.f;
// Copies further from the player than this, so out of the screen, for more than kMaxAwaySteps are dropped: they would
// take the places of the copies that can be seen.
constexpr float kMaxAway = 300.f;
constexpr int kMaxAwaySteps = 40;
// How far before or after the player a copy can reach the portal the player took.
constexpr float kPortalReach = 100.f;
// Log lines of each kind per count.
constexpr int kMaxNotes = 20;

struct Copy {
    geode::Ref<PlayerObject> player;
    std::map<EnhancedGameObject*, ActivationFlags> used;
    std::vector<std::pair<int, float>> portals;   // mode, size and speed portals it touched lately: object id, x
    int away = 0;                                 // steps out of the screen
};

// The player took a portal: a copy that does not touch one like it around there missed it, and is not in the mode of
// the player any more.
struct TakenPortal {
    std::vector<int> ids;
    float x = 0.f;
};

struct Search {
    // Presses like the player and so uses every orb, pad and portal when the player does: new copies of the
    // player are made from it, with that history.
    Copy shadow;
    std::vector<Copy> kept;
    std::vector<SearchStep> steps;
    uint16_t own = kNoParent;   // the kept copy that is where the player is
    std::vector<TakenPortal> taken;
    uint64_t mode = 0;
    float lastX = 0.f;
};

std::array<Search, 2> g_search;
std::vector<GameObject*> g_portals;   // every mode, size and speed portal of the level
// The run presses a held button again (two keys): then the copies may do that at orbs too.
bool g_pressesAgain = false;
int g_tick = std::numeric_limits<int>::min();
// Options triggers locked the controls of player 1, player 2.
std::array<bool, 2> g_locked{};
// For the log: starts from the player, steps with locked controls, copies kept over all steps.
struct Stats {
    size_t seeds = 0;
    size_t lockedSteps = 0;
    size_t kept = 0;
    size_t maxKept = 0;
    size_t died = 0;   // since the last log line
    size_t jumps = 0;
    size_t missedPortal = 0;
    size_t tooFar = 0;
    size_t notFollowing = 0;
    int jumpNotes = 0;
    int followNotes = 0;
    // What killed copies since the last log line: object id and place.
    std::map<std::tuple<int, int, int>, int> killers;
};
Stats g_stats;

uint32_t bitsOf(std::initializer_list<bool> flags) {
    uint32_t bits = 0;
    unsigned bit = 0;
    for (bool flag : flags) {
        if (flag) bits |= 1u << bit;
        ++bit;
    }
    return bits;
}

// What copies do not take from portals themselves: mode, size, speed and direction.
uint64_t modeOf(PlayerObject* p) {
    uint64_t const bits = bitsOf({p->m_isShip, p->m_isBird, p->m_isBall, p->m_isDart, p->m_isRobot, p->m_isSpider,
        p->m_isSwing, p->m_isSideways, p->m_isGoingLeft, p->m_vehicleSize < 1.f});
    uint64_t const speed = static_cast<uint64_t>(std::lround(p->m_playerSpeed * 10.f)) & 0xFFFF;
    return bits | speed << 16;
}

// Copies in the same state are merged into one.
uint64_t keyOf(PlayerObject* p) {
    auto const pos = p->getPosition();
    uint64_t const y = static_cast<uint64_t>(std::lround(pos.y) + (1 << 23)) & 0xFFFFFF;
    uint64_t const vy = static_cast<uint64_t>(std::lround(p->m_yVelocity * 10.0) + (1 << 15)) & 0xFFFF;
    uint64_t const flags = bitsOf({p->m_isUpsideDown, p->m_isOnGround, holdingJump(p), p->m_isShip, p->m_isBird,
        p->m_isBall, p->m_isDart, p->m_isRobot, p->m_isSpider, p->m_isSwing, p->m_isDashing});
    return y << 40 | vy << 24 | flags;
}

// The key with the portals the copy touched, as that decides later whether it goes on.
uint64_t keyOf(Copy const& copy) {
    uint64_t touched = 0;
    for (auto const& [id, x] : copy.portals) touched = touched * 31 + static_cast<uint64_t>(id);
    return keyOf(copy.player.data()) | (touched % 4095 + (copy.portals.empty() ? 0 : 1)) << 12;
}

CopyState stateOf(Copy const& copy) {
    auto* p = copy.player.data();
    return {p->getPositionY(), static_cast<float>(p->m_yVelocity), p->m_isUpsideDown, static_cast<uint32_t>(keyOf(copy) & 0xFFFFFF)};
}

bool isModePortal(GameObject* object) {
    switch (object->m_objectType) {
        case GameObjectType::ShipPortal:
        case GameObjectType::CubePortal:
        case GameObjectType::BallPortal:
        case GameObjectType::UfoPortal:
        case GameObjectType::WavePortal:
        case GameObjectType::RobotPortal:
        case GameObjectType::SpiderPortal:
        case GameObjectType::SwingPortal:
        case GameObjectType::RegularSizePortal:
        case GameObjectType::MiniSizePortal:
            return true;
        default:
            break;
    }
    int const id = object->m_objectID;
    return (id >= 200 && id <= 203) || id == 1334;   // speed
}

// The portals of the level near x.
std::vector<GameObject*> portalsNear(float x) {
    std::vector<GameObject*> nearby;
    for (auto* object : g_portals) {
        if (std::abs(object->getPositionX() - x) < kPortalReach) nearby.push_back(object);
    }
    return nearby;
}

// Turned portals count as a square around them: rather a copy too many than one lost.
bool touches(PlayerObject* p, GameObject* portal) {
    auto box = portal->getObjectRect();
    if (std::abs(std::remainder(portal->getRotation(), 180.f)) > 1.f) {
        float const side = std::max(box.size.width, box.size.height);
        box = CCRect(box.getMidX() - side / 2.f, box.getMidY() - side / 2.f, side, side);
    }
    return box.intersectsRect(p->getObjectRect());
}

void notePortals(Copy& copy, std::vector<GameObject*> const& nearby) {
    float const x = copy.player->getPositionX();
    std::erase_if(copy.portals, [&](auto const& portal) { return std::abs(portal.second - x) > 3.f * kPortalReach; });
    for (auto* portal : nearby) {
        int const id = portal->m_objectID;
        bool const known = std::any_of(copy.portals.begin(), copy.portals.end(), [&](auto const& p) { return p.first == id; });
        if (!known && touches(copy.player.data(), portal)) copy.portals.push_back({id, x});
    }
    std::sort(copy.portals.begin(), copy.portals.end());
}

// The copy is past a portal the player took and did not touch one like it.
bool missedPortal(Copy const& copy, std::vector<TakenPortal> const& taken) {
    float const x = copy.player->getPositionX();
    return std::any_of(taken.begin(), taken.end(), [&](TakenPortal const& t) {
        if (std::abs(x - t.x) < kPortalReach) return false;
        return std::none_of(copy.portals.begin(), copy.portals.end(), [&](auto const& portal) {
            return std::find(t.ids.begin(), t.ids.end(), portal.first) != t.ids.end();
        });
    });
}

// Where the copies are after a step, and the size of their hitbox.
SearchStep stepOf(std::vector<Copy> const& copies, int tick) {
    SearchStep step;
    step.tick = tick;
    for (auto const& copy : copies) {
        auto const pos = copy.player->getPosition();
        step.x.push_back(pos.x);
        step.y.push_back(pos.y);
    }
    if (!copies.empty()) {
        step.size = copies.front().player->getObjectRect().size.height;
    }
    return step;
}

std::string modeText(PlayerObject* p) {
    char const* mode = p->m_isShip ? "ship" : p->m_isBird ? "ufo" : p->m_isBall ? "ball" : p->m_isDart ? "wave" :
        p->m_isRobot ? "robot" : p->m_isSpider ? "spider" : p->m_isSwing ? "swing" : "cube";
    return fmt::format("{}{} speed {:.2f}", mode, p->m_vehicleSize < 1.f ? " mini" : "", p->m_playerSpeed);
}

// A player's state for the log.
struct Snap {
    float x = 0.f;
    float y = 0.f;
    double vy = 0.0;
    std::string mode;
    bool upsideDown = false;
    bool onGround = false;
    bool held = false;
    bool dashing = false;
};

Snap snapOf(PlayerObject* p) {
    auto const pos = p->getPosition();
    return {pos.x, pos.y, static_cast<double>(p->m_yVelocity), modeText(p), p->m_isUpsideDown, p->m_isOnGround,
        holdingJump(p), p->m_isDashing};
}

std::string snapText(Snap const& s) {
    return fmt::format("x {:.1f} y {:.1f} vy {:.2f} {}{}{}{}{}", s.x, s.y, s.vy, s.mode, s.upsideDown ? " upside down" : "",
        s.onGround ? " on ground" : "", s.held ? " holding" : "", s.dashing ? " dashing" : "");
}

std::string killerText(GameObject* object) {
    if (!object) return "no object";
    auto const pos = object->getPosition();
    return fmt::format("object {} (type {}) at {:.0f}, {:.0f}", object->m_objectID, static_cast<int>(object->m_objectType),
        pos.x, pos.y);
}

// One physics step of a copy; false when it died or moved further than a player can.
bool stepCopy(PlayLayer* play, Copy& copy, std::vector<InputEvent> const& due, int tick) {
    auto& s = Session::get();
    auto* p = copy.player.data();
    auto const before = snapOf(p);
    if (!stepPlayerCopy(play, p, due, copy.used)) {
        ++g_stats.died;
        if (auto* killer = s.trajKiller) {
            auto const pos = killer->getPosition();
            ++g_stats.killers[{killer->m_objectID, static_cast<int>(std::lround(pos.x)), static_cast<int>(std::lround(pos.y))}];
        }
        return false;
    }
    auto const pos = p->getPosition();
    if (std::hypot(pos.x - before.x, pos.y - before.y) <= kMaxStepMove || s.trajJumped || p->m_isSpider) return true;
    ++g_stats.jumps;
    if (g_stats.jumpNotes++ < kMaxNotes)
        log::warn("Hitborders: raw tick {}: a copy moved {:.0f} in one step and is dropped. Before: {}. After: {}", tick,
            std::hypot(pos.x - before.x, pos.y - before.y), snapText(before), snapText(snapOf(p)));
    return false;
}

// What a practice checkpoint of GD brings back.
void copyCheckpointState(PlayerObject* dst, PlayerObject* src) {
#ifdef TC_NO_SAVE_TO_CHECKPOINT
    // The size first: it sets up the hitbox. Then what neither copyPlayerState nor PlayerState has.
    dst->togglePlayerScale(src->m_vehicleSize < 1.f, true);
#define TC_COPY(name) dst->name = src->name;
    TC_COPY(m_wasCollidingTopOrBottom) TC_COPY(m_collidingBetweenSteps) TC_COPY(m_noPotentialSlope)
    TC_COPY(m_slopeCenterOffset) TC_COPY(m_lastSlopeSnapY) TC_COPY(m_lastSlopeSnapAtFarEdge)
    TC_COPY(m_lastSlopeSnapAtNearEdge) TC_COPY(m_gameModeChangedTime) TC_COPY(m_specialGroundHit)
    TC_COPY(m_controlsDisabled) TC_COPY(m_leftPressedFirst) TC_COPY(m_lastGroundedPos) TC_COPY(m_lastPortalPos)
    TC_COPY(m_stateForceVector) TC_COPY(m_touchedForceIds)
#undef TC_COPY
#else
    static PlayerCheckpoint* checkpoint = [] {
        auto* created = PlayerCheckpoint::create();
        created->retain();
        return created;
    }();
    src->saveToCheckpoint(checkpoint);
    dst->loadFromCheckpoint(checkpoint);
#endif
}

// The size and the rest a practice checkpoint of GD brings back, then the mode and the full physics state.
// m_position of a player is not where it is, so the position is set last.
void copyPlayer(PlayerObject* dst, PlayerObject* src) {
    copyCheckpointState(dst, src);
    copyPlayerState(dst, src);
    PlayerState::of(src).applyTo(dst);
    dst->setPosition(src->getPosition());
    dst->m_isDashing = src->m_isDashing;
    dst->m_dashX = src->m_dashX;
    dst->m_dashY = src->m_dashY;
    dst->m_dashAngle = src->m_dashAngle;
    dst->m_dashStartTime = src->m_dashStartTime;
    dst->m_dashRing = src->m_dashRing;
    prevCollisionBottom(dst) = prevCollisionBottom(src);
    prevCollisionTop(dst) = prevCollisionTop(src);
    if (dst->m_touchingRings) {
        dst->m_touchingRings->removeAllObjects();
        if (src->m_touchingRings) dst->m_touchingRings->addObjectsFromArray(src->m_touchingRings);
    }
    dst->setVisible(false);
}

void release(Copy& copy) {
    giveTrajectoryPlayer(copy.player);
    copy.used.clear();
    copy.portals.clear();
    copy.away = 0;
}

void releaseAll(Search& search) {
    for (auto& copy : search.kept) release(copy);
    search.kept.clear();
    release(search.shadow);
    search.taken.clear();
}

// The search starts again from the player.
void seed(PlayLayer* play, Search& search, PlayerObject* real, int tick) {
    releaseAll(search);
    Copy copy{createTrajectoryPlayer(play), {}};
    if (!copy.player) return;
    copyPlayer(copy.player.data(), real);
    search.kept.push_back(std::move(copy));
    search.shadow = {createTrajectoryPlayer(play), {}};
    if (search.shadow.player) copyPlayer(search.shadow.player.data(), real);
    auto step = stepOf(search.kept, tick);
    step.fresh = true;
    search.steps.push_back(std::move(step));
    search.own = 0;
    search.mode = modeOf(real);
    search.lastX = real->getPositionX();
}

// One physics step of every copy: once with the button as it is, once turned over unless an options trigger
// locked the controls, and at an orb once pressed again if the run does that. `real`: the player at this step, a way that always works, added as a copy.
void stepCopies(PlayLayer* play, Search& search, int tick, bool locked, PlayerObject* real, bool portal) {
    float const focus = search.shadow.player ? search.shadow.player->getPositionY() : 0.f;
    auto const nearby = portalsNear(search.lastX);
    std::vector<std::pair<Copy, uint16_t>> born;
    born.reserve(search.kept.size() * 2);
    bool hasOwn = false;
    // The shadow presses like the player for this step, then is put back where the player is; a copy of it joins
    // as the first one, and goes on from the one of the step before: the player lived through this step.
    if (real && search.shadow.player) {
        auto* shadow = search.shadow.player.data();
        std::vector<InputEvent> due;
        if (holdingJump(shadow) != holdingJump(real)) {
            InputEvent press;
            press.tick = tick;
            press.button = 1;
            press.down = holdingJump(real);
            due.push_back(press);
        }
        auto const before = snapOf(shadow);
        bool const alive = stepPlayerCopy(play, shadow, due, search.shadow.used);
        // With the same input and no portal the player took, the shadow must be where the player is.
        // Nor after a press while the button was held: the shadow does not know of it.
        auto const& s = Session::get();
        bool const again = s.replayCursor > 0 && pressedAgain(s.source.events, s.replayCursor - 1) &&
            tick - injectTick(s, s.source.events[s.replayCursor - 1]) <= 2 * cfg::kRawTicksPerPhysicsFrame;
        if (due.empty() && !again && !portal && !real->m_isDead) {
            auto const pos = shadow->getPosition();
            auto const at = real->getPosition();
            bool const off = !alive || std::hypot(pos.x - at.x, pos.y - at.y) > 0.5f ||
                std::abs(shadow->m_yVelocity - real->m_yVelocity) > 0.5 || shadow->m_isUpsideDown != real->m_isUpsideDown;
            if (off) {
                ++g_stats.notFollowing;
                if (g_stats.followNotes++ < kMaxNotes)
                    log::warn("Hitborders: raw tick {}: the copy of the player {} the player. Before: {}. Copy: {}. "
                        "Player: {}", tick, alive ? "did not follow" : fmt::format("died ({}) unlike", killerText(
                        Session::get().trajKiller)), snapText(before), alive ? snapText(snapOf(shadow)) : "dead",
                        snapText(snapOf(real)));
            }
        }
        copyPlayer(shadow, real);
        notePortals(search.shadow, nearby);
        Copy own{createTrajectoryPlayer(play), search.shadow.used, search.shadow.portals};
        if (own.player) {
            copyPlayer(own.player.data(), shadow);
            born.push_back({std::move(own), search.own});
            hasOwn = true;
        }
    }
    for (size_t i = 0; i < search.kept.size(); ++i) {
        auto& copy = search.kept[i];
        auto const parent = static_cast<uint16_t>(i);
        notePortals(copy, nearby);
        copy.away = std::abs(copy.player->getPositionY() - focus) > kMaxAway ? copy.away + 1 : 0;
        bool const missed = missedPortal(copy, search.taken);
        if (missed || copy.away > kMaxAwaySteps) {
            ++(missed ? g_stats.missedPortal : g_stats.tooFar);
            release(copy);
            continue;
        }
        bool const held = holdingJump(copy.player.data());
        InputEvent press;
        press.tick = tick;
        press.button = 1;
        press.down = true;
        InputEvent toggle = press;
        toggle.down = !held;
        // The other ways to go on from here, next to leaving the button as it is.
        std::vector<std::pair<Copy, std::vector<InputEvent>>> others;
        auto add = [&](std::vector<InputEvent> due) {
            Copy other{createTrajectoryPlayer(play), copy.used, copy.portals, copy.away};
            if (!other.player) return;
            copyPlayer(other.player.data(), copy.player.data());
            others.emplace_back(std::move(other), std::move(due));
        };
        if (!locked) {
            add({toggle});
            auto* rings = copy.player->m_touchingRings;
            if (g_pressesAgain && rings && rings->count())
                add(held ? std::vector{press} : std::vector{press, press});
        }
        if (stepCopy(play, copy, {}, tick)) born.push_back({std::move(copy), parent});
        else release(copy);
        for (auto& [other, due] : others) {
            if (stepCopy(play, other, due, tick)) born.push_back({std::move(other), parent});
            else release(other);
        }
    }

    std::vector<Copy> next;
    std::vector<std::pair<uint16_t, uint16_t>> links;
    std::unordered_map<uint64_t, uint16_t> index;
    for (auto& [copy, parent] : born) {
        auto const [it, added] = index.try_emplace(keyOf(copy), static_cast<uint16_t>(next.size()));
        if (added) next.push_back(std::move(copy));
        else release(copy);
        if (parent != kNoParent) links.push_back({parent, it->second});
    }

    // Too many: the ways of the copies that go are continued by the ones most like them.
    if (next.size() > kKeptCopies) {
        std::vector<CopyState> states;
        states.reserve(next.size());
        for (auto const& copy : next) states.push_back(stateOf(copy));
        auto const picked = pickStates(states, kKeptCopies, search.steps.back().size);
        auto const places = placesAfterPick(states, picked);
        std::vector<Copy> kept;
        kept.reserve(picked.size());
        for (size_t i : picked) kept.push_back(std::move(next[i]));
        for (auto& copy : next) release(copy);   // the ones moved out are empty
        std::vector<std::pair<uint16_t, uint16_t>> moved;
        for (auto const& [parent, at] : links) {
            if (places[at] >= 0) moved.push_back({parent, static_cast<uint16_t>(places[at])});
        }
        links = std::move(moved);
        next = std::move(kept);
    }

    // The player's own copy was born first, so it is the first one still.
    search.own = hasOwn ? 0 : kNoParent;
    auto step = stepOf(next, tick);
    step.links = std::move(links);
    search.kept = std::move(next);
    search.steps.push_back(std::move(step));
}

// The player went through a portal the copies cannot use: before the step it was taken in, they take its mode, size,
// speed and direction where they are, as the level around them (its floor and ceiling) is already the one of the
// new mode. The gravity of gravity triggers they take every step.
void followMode(Search& search, PlayerObject* real) {
    std::vector<PlayerObject*> players;
    for (auto& copy : search.kept) players.push_back(copy.player.data());
    if (search.shadow.player) players.push_back(search.shadow.player.data());
    for (auto* p : players) p->m_gravityMod = real->m_gravityMod;
    auto const mode = modeOf(real);
    if (mode == search.mode) return;
    search.mode = mode;
    for (auto* p : players) {
        auto const pos = p->getPosition();
        auto const last = p->m_lastPosition;
        auto const vy = p->m_yVelocity;
        bool const onGround = p->m_isOnGround;
        auto const held = p->m_holdingButtons;
        std::array<int, 6> const collisions{p->m_lastCollisionBottom, p->m_lastCollisionTop, p->m_lastCollisionLeft,
            p->m_lastCollisionRight, prevCollisionBottom(p), prevCollisionTop(p)};
        bool const upsideDown = p->m_isUpsideDown;
        bool const dashing = p->m_isDashing;
        auto const dash = std::make_tuple(p->m_dashX, p->m_dashY, p->m_dashAngle, p->m_dashStartTime, p->m_dashRing);
        copyCheckpointState(p, real);
        copyPlayerState(p, real);
        p->m_isUpsideDown = upsideDown;
        p->m_isDashing = dashing;
        std::tie(p->m_dashX, p->m_dashY, p->m_dashAngle, p->m_dashStartTime, p->m_dashRing) = dash;
        p->setPosition(pos);
        p->m_lastPosition = last;
        p->m_yVelocity = vy;
        p->m_isOnGround = onGround;
        p->m_holdingButtons = held;
        p->m_lastCollisionBottom = collisions[0];
        p->m_lastCollisionTop = collisions[1];
        p->m_lastCollisionLeft = collisions[2];
        p->m_lastCollisionRight = collisions[3];
        prevCollisionBottom(p) = collisions[4];
        prevCollisionTop(p) = collisions[5];
        p->setVisible(false);
    }
}

} // namespace

void resetBorderSearch() {
    for (auto& search : g_search) {
        releaseAll(search);
        search.steps.clear();
        search.steps.shrink_to_fit();
        search.mode = 0;
    }
    g_tick = std::numeric_limits<int>::min();
    g_locked = {};
    g_stats = {};
    g_portals.clear();
}

// An options trigger ran: "Disable P1 / P2 Controls" on locks them, off frees them, unset leaves them.
void noteOptionsTrigger(GameOptionsSetting p1, GameOptionsSetting p2, int tick) {
    for (size_t p = 0; p < 2; ++p) {
        auto const setting = p == 0 ? p1 : p2;
        if (setting != GameOptionsSetting::Disabled) g_locked[p] = setting == GameOptionsSetting::On;
    }
    log::info("Hitborders: options trigger at raw tick {}: P1 controls {}, P2 controls {} -> locked {} {}", tick,
        static_cast<int>(p1), static_cast<int>(p2), g_locked[0], g_locked[1]);
}

// Every command tick of the baseline replay while hitborders are made: the copies catch up with the player.
void stepBorderSearch(PlayLayer* play, int tick) {
    if (!Session::get().borderMode || !play->m_player1) return;
    // The replay started again.
    if (tick < g_tick) resetBorderSearch();
    if (g_tick == std::numeric_limits<int>::min()) {
        auto const& events = Session::get().source.events;
        g_pressesAgain = false;
        for (size_t i = 0; i < events.size(); ++i) g_pressesAgain |= pressedAgain(events, i);
        g_portals.clear();
        for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
            if (object && isModePortal(object)) g_portals.push_back(object);
        }
    }
    bool const dual = play->m_gameState.m_isDualMode && play->m_player2;
    for (size_t p = 0; p < 2; ++p) {
        auto& search = g_search[p];
        auto* real = p == 0 ? play->m_player1 : dual ? play->m_player2 : nullptr;
        if (!real || real->m_isDead) {
            releaseAll(search);
            continue;
        }
        float const x = real->getPositionX();
        if (search.kept.empty() || g_tick == std::numeric_limits<int>::min() || std::abs(x - search.lastX) > kJumpDistance) {
            seed(play, search, real, tick);
            ++g_stats.seeds;
            continue;
        }
        bool const portal = modeOf(real) != search.mode;
        std::erase_if(search.taken, [&](TakenPortal const& t) { return std::abs(x - t.x) > 1.2f * kPortalReach; });
        if (portal) {
            TakenPortal taken{{}, x};
            for (auto* object : portalsNear(x)) {
                if (touches(real, object)) taken.ids.push_back(object->m_objectID);
            }
            if (!taken.ids.empty()) search.taken.push_back(std::move(taken));
        }
        followMode(search, real);
        // The player's controls are locked for every copy at the same time.
        for (int t = g_tick + cfg::kRawTicksPerPhysicsFrame; t <= tick; t += cfg::kRawTicksPerPhysicsFrame) {
            stepCopies(play, search, t, g_locked[p], t == tick ? real : nullptr, portal);
            g_stats.lockedSteps += g_locked[p] ? 1 : 0;
            g_stats.kept += search.kept.size();
            g_stats.maxKept = std::max(g_stats.maxKept, search.kept.size());
        }
        search.lastX = x;
        // For the log: how the copies of player 1 spread, once a second.
        if (p == 0 && tick / cfg::rawTps() != g_tick / cfg::rawTps() && !search.kept.empty()) {
            float lo = search.kept.front().player->getPositionY();
            float hi = lo;
            for (auto const& copy : search.kept) {
                lo = std::min(lo, copy.player->getPositionY());
                hi = std::max(hi, copy.player->getPositionY());
            }
            std::vector<std::pair<int, std::tuple<int, int, int>>> top;
            for (auto const& [where, count] : g_stats.killers) top.push_back({count, where});
            std::sort(top.begin(), top.end(), std::greater<>());
            std::string killers;
            for (size_t i = 0; i < top.size() && i < 3; ++i) {
                auto const& [id, kx, ky] = top[i].second;
                killers += fmt::format("{}object {} at {}, {} x{}", i ? ", " : "; killed most by ", id, kx, ky, top[i].first);
            }
            g_stats.killers.clear();
            auto const box = real->getObjectRect().size;
            auto const& last = search.steps.back();
            log::info("Hitborders: raw tick {}: player at y {:.0f} (hitbox {:.1f}, copies {:.1f}), {} copies "
                "from y {:.0f} to {:.0f}, {} died this second{}", tick, real->getPositionY(), box.height, last.size, search.kept.size(), lo, hi, std::exchange(g_stats.died, 0), killers);
        }
    }
    g_tick = tick;
}

// The replay is over: the bands of every place the copies lived through.
void finishBorderSearch(Session& s) {
    s.borders.bands.clear();
    s.borders.reach.clear();
    size_t steps = 0;
    for (auto& search : g_search) {
        steps += search.steps.size();
        for (auto& band : searchBands(search.steps)) s.borders.bands.push_back(std::move(band));
        for (auto& band : searchBands(search.steps, 1.f, 10.f, 6, false)) s.borders.reach.push_back(std::move(band));
    }
    log::info("Hitborders: {} steps searched, {} bands ({} with the places copies die later), {} starts from the player, {} steps with locked controls, "
        "copies kept {:.1f} on average, {} at most, {} copies dropped for a jump, {} for a missed portal, {} out of the screen, {} steps the player's copy did not "
        "follow the player", steps, s.borders.bands.size(), s.borders.reach.size(), g_stats.seeds, g_stats.lockedSteps,
        steps ? static_cast<double>(g_stats.kept) / static_cast<double>(steps) : 0.0, g_stats.maxKept, g_stats.jumps,
        g_stats.missedPortal, g_stats.tooFar, g_stats.notFollowing);
    resetBorderSearch();
}

} // namespace tc
