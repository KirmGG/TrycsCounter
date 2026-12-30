#include "../src/RunEdit.hpp"

#include <cassert>
#include <iostream>

using namespace tc;
using namespace tc::runedit;

struct Event {
    int tick = 0;
    bool down = false;
    int button = 1;
    bool player1 = true;
    bool cbf = false;
    double frac = 0.0;
    bool betweenSteps = false;
};
struct Item {
    Event e;
};

int main() {
    // Clicks at 100-110 and 200-220, one of player 2 between them.
    std::vector<Item> const run{{{200, true}}, {{220, false}}, {{300, true, 1, false}}, {{310, false, 1, false}},
        {{400, true}}, {{440, false}}};
    assert(orderFaults(run) == 0);
    assert(partnerOf(run, 0) == 1 && partnerOf(run, 1) == 0 && partnerOf(run, 2) == 3 && partnerOf(run, 5) == 4);
    assert(!firstChange(run, run));

    // The whole click moves, over the one of player 2, and keeps its length.
    auto moved = run;
    assert(moveTo(moved, 0, 160.25, 500, true));
    assert(moved[2].e.tick == 320 && moved[2].e.cbf && moved[2].e.frac == 0.25 && moved[2].e.down);
    assert(moved[3].e.tick == 340 && moved[3].e.frac == 0.25 && !moved[3].e.down);
    assert(orderFaults(moved) == 0 && *firstChange(run, moved) == 200);

    // Not past the next click on the same button, not past the press, not past the end.
    moved = run;
    assert(moveTo(moved, 0, 9999, 500, true) && stepOf(moved[2].e) == 190 && stepOf(moved[3].e) == 200);
    assert(orderFaults(moved) == 0);
    moved = run;
    assert(moveTo(moved, 1, 0, 500, true) && stepOf(moved[1].e) == 100 && orderFaults(moved) == 0);
    moved = run;
    assert(moveTo(moved, 4, 9999, 500, true) && stepOf(moved[4].e) == 480 && stepOf(moved[5].e) == 500);
    assert(!moveTo(moved, 4, 9999, 500, true));

    // The press alone.
    moved = run;
    assert(moveTo(moved, 0, 105, 500, false) && stepOf(moved[1].e) == 110);

    // A removed click.
    moved = run;
    moved.resize(4);
    assert(*firstChange(run, moved) == 400 && *firstChange(moved, run) == 400);
    moved.push_back(run[5]);
    assert(orderFaults(moved) == 1);

    // Typed windows come back as typed.
    auto frames = [](WindowResult const& w) { return w.widthTicks() / (2.0 * w.unitsPerTick); };
    for (double want : {1.0, 2.0, 7.0, 0.5, 2.5, 0.04, 3.25, 0.001, 0.123, 11.999}) {
        auto const w = windowOf(want, 2.0);
        assert(w.valid && std::abs(frames(w) - want) < 1e-9 && w.earlyTicks >= 0 && w.lateTicks >= w.earlyTicks);
    }
    assert(windowOf(2.0, 2.0).unitsPerTick == 1 && windowOf(2.5, 2.0).unitsPerTick == 5 && windowOf(0.001, 2.0).unitsPerTick == 500);
    assert(frames(windowOf(0.0, 2.0)) == 0.001);
    std::cout << "run edit: ok\n";
}
