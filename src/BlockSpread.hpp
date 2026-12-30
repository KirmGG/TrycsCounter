#pragma once
// The random spread of blocks that area, enter and follow triggers move.

#include <bit>
#include <cstdint>
#include <initializer_list>

namespace tc {

// The place of a block in the game's table of random numbers. The game draws it again at every reset, so the same
// block stood somewhere else in every attempt. This one depends only on the block.
inline int16_t blockSpread(int objectID, float startX, float startY) {
    uint64_t hash = static_cast<uint32_t>(objectID);
    for (float const place : {startX, startY}) {
        hash = (hash ^ std::bit_cast<uint32_t>(place)) * 0x9e3779b97f4a7c15ull;
        hash ^= hash >> 32;
    }
    return static_cast<int16_t>(hash % 1900);   // the game draws from the same range
}

} // namespace tc
