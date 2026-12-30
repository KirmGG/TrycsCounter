#include "../src/CorrectionSearch.hpp"

#include <cassert>
#include <climits>
#include <iostream>

int main() {
    using namespace tc;
    WideSearch search;
    assert(!search.next());

    // The run that came furthest goes first, each time with its next candidate.
    search.add({{1, 200, 0, 500}});
    search.add({{1, 200, 3, 500}, {2, 100, 0, 900}});
    auto const* at = search.next();
    assert(at->size() == 2 && at->back().attempt == 1 && at->front().attempt == 3);
    assert(search.next()->back().attempt == 2);

    // Without candidates left it goes back to the one before.
    search.drop();
    at = search.next();
    assert(at->size() == 1 && at->back().attempt == 1);

    // The same run is followed once, one that is not known always.
    search.add({{2, 100, 0, 900}}, 7);
    search.add({{2, 100, 0, 900}}, 7);
    search.next();
    search.drop();
    assert(search.next()->back().index == 1);
    search.add({{3, 100, 0, 900}});
    search.add({{3, 100, 0, 900}});
    search.next();
    search.drop();
    assert(search.next()->back().index == 3);
    search.clear();
    assert(!search.next());
    search.add({{2, 100, 0, 900}}, 7);
    assert(search.next());

    // Corrections that worked: newest first, each once, six at most.
    std::vector<CorrectionChain> known;
    auto chain = [](int shift) { return CorrectionChain{{4, 200, 5, 100, shift, 9}, {6, shift, 2, 300, -50, 3}}; };
    keepCorrections(known, chain(100), INT_MAX);
    keepCorrections(known, chain(200), INT_MAX);
    keepCorrections(known, chain(100), INT_MAX);
    assert(known.size() == 2 && known[0][0].correction == 100 && known[0][1].correction == -50);
    assert(known[0][0].fixed && known[0][0].index == 4 && known[0][1].deathTick == INT_MAX);
    for (int i = 0; i < 9; ++i) keepCorrections(known, chain(1000 + i), INT_MAX);
    assert(known.size() == 6 && known[0][0].correction == 1008);

    std::cout << "Correction search tests passed\n";
}
