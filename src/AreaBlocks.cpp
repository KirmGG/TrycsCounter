// Area triggers move every block around them at every step, and that is slow. While counting, blocks that cannot come near
// the player stay where they are. The game moves every block anew from its own place at each step, so none is off later.

#include "App.hpp"
#include "AreaReach.hpp"

namespace tc {

namespace {

// Blocks are moved from this far around the player's centre on: many steps before he can touch them.
constexpr float kNearPlayer = 90.f;
// Smaller groups are not worth looking through.
constexpr size_t kWorthLeavingOut = 16;

struct Block {
    GameObject* object = nullptr;
    float radius = 0.f;     // of its hitbox at scale 1
    bool canWait = false;   // only the player's touch matters
};

struct BlockGroup {
    CCArray* all = nullptr;   // as the game has it
    Ref<CCArray> kept;        // what the game gets for one step; holds nothing in between
    std::vector<Block> blocks;
};

// A group that area triggers move right now.
struct Target {
    int group = 0;
    AreaReach own;        // by the triggers of this group
    AreaReach reach;      // with those of the groups that share blocks with it
    bool turned = false;
    bool whole = false;   // the game needs all of its blocks
};

struct Watcher {
    double x = 0.0;
    double y = 0.0;
    // A spider jumps to the next block above or below, however far.
    bool anyX = false;
    bool anyY = false;
    std::array<GameObject*, 5> held{};   // blocks the game still compares him with
};

struct Areas {
    PlayLayer* play = nullptr;
    bool any = false;       // the level has area triggers
    bool spiders = false;   // or orbs and pads that work like one
    std::unordered_set<GameObject*> placed;   // the game reads their place
    std::unordered_map<int, BlockGroup> groups;
    std::unordered_map<uint64_t, bool> shared;
    std::vector<Target> targets;
    std::vector<Watcher> players;
} g_areas;

bool onlyTouched(GameObject* object) {
    if (object->m_isTrigger || g_areas.placed.contains(object)) return false;
    switch (object->m_objectType) {
        case GameObjectType::Solid:
        case GameObjectType::Hazard:
        case GameObjectType::AnimatedHazard:
        case GameObjectType::Slope:
        case GameObjectType::Decoration:
        case GameObjectType::Breakable:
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
        case GameObjectType::DashRing:
        case GameObjectType::GravityDashRing:
            return true;
        default:
            return false;
    }
}

float hitboxRadius(GameObject* object) {
    auto const offset = [](CCPoint const& p) { return std::abs(p.x) + std::abs(p.y); };
    float const known = (std::abs(object->m_width) + std::abs(object->m_height)) / 2.f + object->m_objectRadius +
        offset(object->m_boxOffset) + offset(object->m_customBoxOffset);
    // The hitbox as it is now, from the object's centre to its farthest corner.
    auto const rect = object->getObjectRect();
    auto const centre = object->getRealPosition();
    float const x = std::max(std::abs(rect.getMinX() - centre.x), std::abs(rect.getMaxX() - centre.x));
    float const y = std::max(std::abs(rect.getMinY() - centre.y), std::abs(rect.getMaxY() - centre.y));
    float const scale = std::max(0.1f, std::min(std::abs(object->m_scaleX), std::abs(object->m_scaleY)));
    return std::max(known, std::hypot(x, y) / scale);
}

void readLevel(PlayLayer* play) {
    g_areas = {};
    g_areas.play = play;
    if (!play->m_objects) return;
    for (auto* object : CCArrayExt<GameObject*>(play->m_objects)) {
        int const id = object->m_objectID;
        g_areas.any = g_areas.any || (id >= 3006 && id <= 3008);
        g_areas.spiders = g_areas.spiders || object->m_objectType == GameObjectType::SpiderOrb ||
            object->m_objectType == GameObjectType::SpiderPad;
    }
    if (!g_areas.any) return;
    for (int id : placeGroups(play)) {
        if (id <= 0 || static_cast<size_t>(id) >= play->m_groups.size() || !play->m_groups[id]) continue;
        for (auto* object : CCArrayExt<GameObject*>(play->m_groups[id])) g_areas.placed.insert(object);
    }
}

BlockGroup& blockGroup(GJBaseGameLayer* layer, int id) {
    auto const [it, fresh] = g_areas.groups.try_emplace(id);
    auto& group = it->second;
    if (!fresh || static_cast<size_t>(id) >= layer->m_groups.size() || !layer->m_groups[id]) return group;
    group.all = layer->m_groups[id];
    for (auto* object : CCArrayExt<GameObject*>(group.all))
        group.blocks.push_back({object, hitboxRadius(object), onlyTouched(object)});
    group.kept = CCArray::createWithCapacity(std::max(1u, group.all->count()));
    return group;
}

bool shareBlocks(GJBaseGameLayer* layer, int a, int b) {
    if (a == b) return true;
    auto const key = static_cast<uint64_t>(std::min(a, b)) << 32 | static_cast<uint32_t>(std::max(a, b));
    auto const [it, fresh] = g_areas.shared.try_emplace(key, false);
    if (fresh) {
        std::unordered_set<GameObject*> objects;
        for (auto const& block : blockGroup(layer, a).blocks) objects.insert(block.object);
        auto const& other = blockGroup(layer, b).blocks;
        it->second = std::any_of(other.begin(), other.end(), [&](Block const& block) { return objects.contains(block.object); });
    }
    return it->second;
}

Target& targetOf(int group) {
    for (auto& target : g_areas.targets) {
        if (target.group == group) return target;
    }
    g_areas.targets.push_back({group});
    return g_areas.targets.back();
}

// The groups that area triggers move now, and how far. False when that cannot be told.
bool findTargets(GJBaseGameLayer* layer) {
    g_areas.targets.clear();
    std::vector<int> centres;
    auto const add = [&](auto& effects, auto const& change) {
        for (auto& effect : effects) {
            if (effect.m_paused) continue;
            auto* trigger = effect.m_gameObject;
            // Its values are changing right now, or it moves whole parent groups.
            if (!trigger || effect.m_targetGroupIndex > 0 || !effect.m_enterEffectAnimMap.empty()) return false;
            auto& target = targetOf(std::clamp(effect.m_targetID, 0, 9999));
            // Remembers for every block, by its place in the group, how it came in.
            target.whole = target.whole || trigger->m_easeOutEnabled;
            float const easing = easingReach(static_cast<int>(trigger->m_easingInType), static_cast<int>(trigger->m_easingOutType));
            change(effect, trigger, target, easing);
            centres.push_back(trigger->m_centerGroupID != 0 ? trigger->m_centerGroupID : effect.m_centerID);
        }
        return true;
    };
    auto& state = layer->m_gameState;
    bool const known =
        add(state.m_moveEffectInstances, [](auto& e, auto* trigger, Target& target, float easing) {
            target.own.add({trigger->m_xyMode ? moveReach(e.m_moveX, e.m_moveXVariance, e.m_moveY, e.m_moveYVariance, easing)
                                              : moveReach(e.m_moveDistance, e.m_moveDistanceVariance, easing), 1.f});
        }) &&
        add(state.m_rotateEffectInstances, [](auto&, auto*, Target& target, float) { target.turned = true; }) &&
        add(state.m_scaleEffectInstances, [](auto& e, auto*, Target& target, float easing) {
            target.own.add({0.f, std::max(growReach(e.m_scaleX, e.m_scaleXVariance, easing),
                growReach(e.m_scaleY, e.m_scaleYVariance, easing))});
        });
    if (!known) return false;
    for (auto& target : g_areas.targets) {
        target.whole = target.whole || std::find(centres.begin(), centres.end(), target.group) != centres.end();
        for (auto const& other : g_areas.targets) {
            if (shareBlocks(layer, target.group, other.group)) target.reach.add(other.own);
        }
    }
    return true;
}

void findPlayers(GJBaseGameLayer* layer) {
    g_areas.players.clear();
    auto const add = [](PlayerObject* player) {
        if (!player) return;
        auto const at = player->getRealPosition();
        bool const spider = g_areas.spiders || player->m_isSpider;
        g_areas.players.push_back({at.x, at.y, spider && player->m_isSideways, spider && !player->m_isSideways,
            {player->m_objectSnappedTo, player->m_lastGroundObject, player->m_preLastGroundObject, player->m_currentSlope,
                player->m_collidedObject}});
    };
    add(layer->m_player1);
    if (layer->m_gameState.m_isDualMode) add(layer->m_player2);
}

bool mayMatter(Block const& block, Target const& target) {
    if (!block.canWait) return true;
    auto* object = block.object;
    // Its first turn makes the hitbox a tilted one for good.
    if (target.turned && !object->m_shouldUseOuterOb && object->m_objectType != GameObjectType::Decoration) return true;
    double const x = object->m_positionX - object->m_positionXOffset;
    double const y = object->m_positionY - object->m_positionYOffset;
    // m_unk2BC and m_unk2C0: how much of the scale comes from area triggers.
    float const scale = std::max(std::abs(object->m_scaleX) + std::abs(object->m_unk2BC),
        std::abs(object->m_scaleY) + std::abs(object->m_unk2C0));
    double const reach = touchReach(target.reach, block.radius * scale) + kNearPlayer;
    for (auto const& player : g_areas.players) {
        if ((player.anyX || std::abs(x - player.x) <= reach) && (player.anyY || std::abs(y - player.y) <= reach)) return true;
        if (std::find(player.held.begin(), player.held.end(), object) != player.held.end()) return true;
    }
    return false;
}

// The baseline replay moves all blocks: none may get further than the trials will take for granted.
void checkReach(GJBaseGameLayer* layer, Session& s) {
    for (auto const& target : g_areas.targets) {
        for (auto const& block : blockGroup(layer, target.group).blocks) {
            auto* object = block.object;
            float const moved = std::hypot(object->m_positionXOffset, object->m_positionYOffset);
            auto const grew = [&](float scale, float part) {
                return std::abs(scale) > std::abs(scale - part) * target.reach.grow + 0.01f;
            };
            if (moved <= target.reach.move + 0.1f && !grew(object->m_scaleX, object->m_unk2BC) &&
                !grew(object->m_scaleY, object->m_unk2C0)) continue;
            s.nearBlocksOnly = false;
            log::warn("Area triggers moved a block of group {} by {:.2f} units and to scale {:.3f}, more than expected ({:.2f}, x{:.3f}): "
                "all blocks are moved in this count", target.group, moved, object->m_scaleX, target.reach.move, target.reach.grow);
            return;
        }
    }
}

} // namespace

NearBlocks::NearBlocks(GJBaseGameLayer* layer) : m_layer(layer) {
    auto& s = Session::get();
    auto* play = PlayLayer::get();
    // Hitborders are looked for with copies that go far from the player.
    if (!play || static_cast<GJBaseGameLayer*>(play) != layer || !s.isAnalyzing() || s.liveSim || s.borderMode || s.trajSimulating) return;
    if (!s.areasRead || g_areas.play != play) {
        readLevel(play);
        s.areasRead = true;
        s.nearBlocksOnly = g_areas.any;
    }
    if (!s.nearBlocksOnly) return;
    if (s.stage == Stage::BaselineReplay) {
        m_check = findTargets(layer);
        return;
    }
    if (!s.runsUnseen() || s.checkingBlocks || !findTargets(layer)) return;
    findPlayers(layer);
    for (auto const& target : g_areas.targets) {
        auto& group = blockGroup(layer, target.group);
        if (target.whole || group.blocks.size() < kWorthLeavingOut || layer->m_groups[target.group] != group.all) continue;
        // Filled by hand: the objects are not held, and the array is empty again right after the step.
        auto* kept = group.kept->data;
        unsigned count = 0;
        for (auto const& block : group.blocks) {
            if (mayMatter(block, target)) kept->arr[count++] = block.object;
        }
        kept->num = count;
        s.blocksLeftOut = s.blocksLeftOut || count < group.blocks.size();
        layer->m_groups[target.group] = group.kept.data();
        m_swapped = true;
    }
}

NearBlocks::~NearBlocks() {
    if (m_check) checkReach(m_layer, Session::get());
    if (!m_swapped) return;
    for (auto const& target : g_areas.targets) {
        auto& group = blockGroup(m_layer, target.group);
        if (!group.kept || m_layer->m_groups[target.group] != group.kept.data()) continue;
        m_layer->m_groups[target.group] = group.all;
        group.kept->data->num = 0;
    }
}

} // namespace tc
