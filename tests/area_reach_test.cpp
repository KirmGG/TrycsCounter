#include "../src/AreaReach.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace tc;
    auto const same = [](float a, float b) { return std::abs(a - b) < 1e-3f; };

    // Ease in/out, bounce and sine stay between their ends; elastic and back do not.
    assert(easingReach(1, 0) == 1.f && easingReach(9, 13) == 1.f);
    assert(easingReach(4, 0) == 2.f && easingReach(1, 18) == 2.f);

    assert(same(moveReach(-105.f, 30.f, 1.f), 135.f));
    assert(same(moveReach(30.f, 0.f, -40.f, 0.f, 2.f), 100.f));

    // The game's own formula never gets past the bound: scale 1 + (s - 1) * (1 - eased), eased between -1 and 2.
    for (float scale : {0.25f, 1.f, 1.5f}) {
        for (float variance : {-0.25f, 0.f, 0.25f}) {
            for (float eased = -1.f; eased <= 2.f; eased += 0.125f) {
                float const now = 1.f + (scale + variance - 1.f) * (1.f - eased);
                assert(std::abs(now) <= growReach(scale, 0.25f, 2.f) + 1e-4f);
            }
        }
    }

    // Several triggers on one block: the ways add up, the sizes multiply.
    AreaReach all;
    all.add({60.f, 1.f});
    all.add({15.f, 1.5f});
    all.add({0.f, 2.f});
    assert(same(all.move, 75.f) && same(all.grow, 3.f));
    assert(same(touchReach(all, 20.f), 135.f));
    assert(same(touchReach({}, 20.f), 20.f));
    std::cout << "area_reach_test ok\n";
}
