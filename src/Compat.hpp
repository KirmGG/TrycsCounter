#pragma once

// What differs between GD 2.2081 (Geode 5) and GD 2.2091 (Geode 6).

#include <Geode/Geode.hpp>
#include <filesystem>
#include <string>
#include <vector>

#if GEODE_COMP_GD_VERSION >= 22091
#include <asp/fs/std.hpp>
#endif

// The bindings have no address of PlayerObject::saveToCheckpoint for iOS 2.2091 yet.
#if GEODE_COMP_GD_VERSION >= 22091 && defined(GEODE_IS_IOS)
#define TC_NO_SAVE_TO_CHECKPOINT
#endif

namespace tc {

#if GEODE_COMP_GD_VERSION >= 22091
template <typename T>
using GdVector = std::vector<T>;
using GdString = std::string;
// Geode's own path type; the mod works with std::filesystem::path.
using GeodePath = asp::fs::Path;
#else
template <typename T>
using GdVector = gd::vector<T>;
using GdString = gd::string;
using GeodePath = std::filesystem::path;
#endif

inline std::filesystem::path stdPath(GeodePath const& path) {
#if GEODE_COMP_GD_VERSION >= 22091
    auto out = path.toStdPath().unwrap();
    out.make_preferred();
    return out;
#else
    return path;
#endif
}

inline GeodePath geodePath(std::filesystem::path const& path) {
#if GEODE_COMP_GD_VERSION >= 22091
    return asp::fs::Path::fromStdPath(path);
#else
    return path;
#endif
}

inline std::string pathString(std::filesystem::path const& path) {
    auto const text = path.u8string();
    return std::string(text.begin(), text.end());
}

inline cocos2d::CCScene* levelScene(GJGameLevel* level) {
#if GEODE_COMP_GD_VERSION >= 22091
    return PlayLayer::scene(level, false);
#else
    return PlayLayer::scene(level, false, false);
#endif
}

// The bottom and top collisions of the step before: GD keeps them when it clears the collision log of a step.
inline int& prevCollisionBottom(PlayerObject* player) {
#if GEODE_COMP_GD_VERSION >= 22091
    return player->m_prevCollisionBottom;
#else
    return player->m_unk50C;
#endif
}

inline int& prevCollisionTop(PlayerObject* player) {
#if GEODE_COMP_GD_VERSION >= 22091
    return player->m_prevCollisionTop;
#else
    return player->m_unk510;
#endif
}

} // namespace tc
