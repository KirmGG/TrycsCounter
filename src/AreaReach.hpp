#pragma once
// How far area triggers can take a block from its own place.

#include <algorithm>
#include <cmath>

namespace tc {

// The most that area triggers can do to a block.
struct AreaReach {
    float move = 0.f;   // units away from its place
    float grow = 1.f;   // times its size

    void add(AreaReach const& other) {
        move += other.move;
        grow *= other.grow;
    }
};

// Elastic and back easing go past their ends, never by more than the whole way.
inline float easingReach(int in, int out) {
    auto const overshoots = [](int type) { return (type >= 4 && type <= 6) || (type >= 16 && type <= 18); };
    return overshoots(in) || overshoots(out) ? 2.f : 1.f;
}

// A distance with its random part, which is up to `variance` either way.
inline float moveReach(float distance, float variance, float easing) {
    return (std::abs(distance) + std::abs(variance)) * easing;
}

inline float moveReach(float x, float xVariance, float y, float yVariance, float easing) {
    return std::hypot(std::abs(x) + std::abs(xVariance), std::abs(y) + std::abs(yVariance)) * easing;
}

// A scale of 1 changes nothing. Shrinking counts too: with an easing that overshoots it can make the block larger.
inline float growReach(float scale, float variance, float easing) {
    return 1.f + (std::abs(scale - 1.f) + std::abs(variance)) * easing;
}

// How far from its place a block can be touched, `radius` being that of its hitbox before the area triggers.
inline float touchReach(AreaReach const& reach, float radius) {
    return reach.move + radius * reach.grow;
}

} // namespace tc
