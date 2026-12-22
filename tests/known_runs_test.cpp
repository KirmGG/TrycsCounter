#include "../src/KnownRuns.hpp"

#include <cassert>
#include <climits>
#include <iostream>

int main() {
    using namespace tc;
    using End = RunOutcome::End;
    KnownRuns runs;
    KnownRuns::Key const a{0, 3, 100, 0};
    KnownRuns::Key const b{0, 3, 102, 0};
    assert(!runs.find(a, false, 500));

    // A death decides every longer check, and every check that ends before it lived.
    runs.note(a, false, {End::Died, 300, true});
    assert(runs.find(a, false, 500)->end == End::Died);
    assert(runs.find(a, false, 500)->tick == 300 && runs.find(a, false, 500)->player2);
    assert(runs.find(a, false, 200)->end == End::Lived);
    // Which comes first at the same step is not known, and another trial is another run.
    for (int end = 298; end <= 302; ++end) assert(!runs.find(a, false, end));
    assert(!runs.find(b, false, 500));
    // The strict check would have died too.
    assert(runs.find(a, true, 500)->end == End::Died);
    // Living shorter does not hide the death.
    runs.note(a, false, {End::Lived, 299, false});
    assert(runs.find(a, false, 500)->end == End::Died);

    // Alive at 400 says nothing about 401, until a longer run does.
    runs.note(b, false, {End::Lived, 400, false});
    assert(runs.find(b, false, 400)->end == End::Lived);
    assert(!runs.find(b, false, 401));
    runs.note(b, false, {End::Lived, INT_MAX, false});
    assert(runs.find(b, false, 100000)->end == End::Lived);

    // Near the path is not enough for a strict check, and a strict run says nothing about a loose one.
    KnownRuns::Key const c{0, 5, 90, 0};
    runs.note(c, false, {End::Rejoined, 250, false});
    assert(runs.find(c, false, 900)->end == End::Rejoined);
    assert(!runs.find(c, true, 900));
    KnownRuns::Key const d{0, 6, 90, 0};
    runs.note(d, true, {End::Died, 250, false});
    assert(runs.find(d, true, 900) && !runs.find(d, false, 900));

    assert(runs.size() == 4);
    runs.clear();
    assert(!runs.find(a, false, 500));
    std::cout << "known runs: ok\n";
}
