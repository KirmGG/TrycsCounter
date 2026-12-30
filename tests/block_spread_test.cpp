#include "../src/BlockSpread.hpp"

#include <cassert>
#include <iostream>
#include <vector>

int main() {
    using namespace tc;
    // A saved run must meet the same spread in a later version: these numbers may not change.
    assert(blockSpread(1, 15.f, 15.f) == 1177);
    assert(blockSpread(2, 3331.100098f, 61.717529f) == 1596);

    // A row of blocks uses the whole range evenly.
    std::vector<int> tenths(10);
    for (int i = 0; i < 10000; ++i) {
        int const spread = blockSpread(1, 15.f + 30.f * static_cast<float>(i % 1000), 15.f + 30.f * static_cast<float>(i / 1000));
        assert(spread >= 0 && spread < 1900);
        ++tenths[static_cast<size_t>(spread / 190)];
    }
    for (int const count : tenths) assert(count > 850 && count < 1150);
    std::cout << "block_spread_test ok\n";
}
