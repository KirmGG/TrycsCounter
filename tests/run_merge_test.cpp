#include "../src/RunMerge.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace tc;
    using Key = RunMerges::Key;
    constexpr int kEvery = RunMerges::kEvery;
    MergeTolerance const exact{0.001f, true};
    MergeTolerance const loose{0.02f, false};

    // The recorded run stands on the ground all the time.
    auto const at = [](int tick, float y) {
        MergePoint p;
        p.p1.x = static_cast<float>(tick);
        p.p1.y = y;
        return p;
    };
    std::vector<MergePoint> baseline;
    for (int t = 0; t <= 400; t += kEvery) baseline.push_back(at(t, 15.f));
    auto const always = [](Key const&) { return true; };

    // Click 1 (recorded at 80) moved to 84, click 2 (at 200) moved to 204.
    std::vector<int> const home{40, 80, 200, 300};
    Key const first{0, 2, 204, 0, 0};
    RunMerges runs;
    runs.begin(first);
    for (int t = 160; t <= 240; t += kEvery) runs.add(t, 7, at(t, 15.f));

    // Another run with click 1 moved too: it jumped and landed again.
    Key const second{0, 1, 84, 0, 0, 2, 204, 0, 0};
    runs.begin(second);
    int met = -1;
    for (int t = 80; t <= 240 && met < 0; t += kEvery) {
        auto const now = at(t, t < 120 ? 40.f : 15.f);
        if (runs.meet(t, 7, now, exact, baseline, false, always).key) met = t;
        else runs.add(t, 7, now);
    }
    // Six points in a row, and only where the first run has points of its own.
    assert(met == 160);
    assert(*runs.meet(160, 7, at(160, 15.f), exact, baseline, false, always).key == first);
    // Other clicks left, another trigger, another button, too far away, or an end that is not known.
    assert(!runs.meet(160, 8, at(160, 15.f), exact, baseline, false, always).key);
    auto other = at(160, 15.f);
    other.events = 1;
    assert(!runs.meet(160, 7, other, exact, baseline, false, always).key);
    other = at(160, 15.f);
    other.p1.now = 1;
    assert(!runs.meet(160, 7, other, exact, baseline, false, always).key);
    assert(!runs.meet(160, 7, at(160, 15.01f), exact, baseline, false, always).key);
    // A robot that pressed a thousandth of a frame later flies 0.00096 units lower: not the same run.
    assert(!runs.meet(160, 7, at(160, 15.00096f), exact, baseline, false, always).key);
    // The place along the level may differ by float noise.
    other = at(160, 15.f);
    other.p1.x += 0.0005f;
    assert(runs.meet(160, 7, other, exact, baseline, false, always).key);
    assert(runs.meet(160, 7, at(160, 15.01f), loose, baseline, false, always).key);
    assert(!runs.meet(160, 7, at(160, 15.f), exact, baseline, false, [](Key const&) { return false; }).key);
    // Levels that remember the way: the jump counts.
    assert(!runs.meet(160, 7, at(160, 15.f), exact, baseline, true, always).key);

    // On both sides of a cell border.
    RunMerges border;
    border.begin(first);
    border.add(160, 7, at(160, 16.f));
    border.begin(second);
    assert(border.meet(160, 7, at(160, 15.999f), loose, baseline, false, always).key);

    // From 160 on click 1 does not matter: any later moves give the run without it.
    runs.same(160, second, first, home, 5, true);
    auto twin = runs.twin({0, 1, 84, 0, 0, 2, 210, 0, 0, 3, 299, 1, 5}, home, true);
    assert((twin.key == Key{0, 2, 210, 0, 0, 3, 299, 1, 5}));
    assert(twin.paths == std::vector<uint64_t>{5});
    // Not for another timing of click 1, nor when click 2 comes before that.
    Key const early{0, 1, 84, 0, 0, 2, 150, 0, 0};
    Key const elsewhere{0, 1, 86, 0, 0, 2, 210, 0, 0};
    assert(runs.twin(early, home, true).key == early);
    assert(runs.twin(elsewhere, home, true).key == elsewhere);

    // Runs that met only nearly are no help where it must be exact.
    runs.same(160, elsewhere, first, home, 0, false);
    assert(runs.twin(elsewhere, home, true).key == elsewhere);
    assert((runs.twin(elsewhere, home, false).key == Key{0, 2, 210, 0, 0}));

    runs.clear();
    assert(runs.size() == 0 && runs.twin(second, home, false).key == second);
    std::cout << "run merge: ok\n";
}
