#include "../src/BorderBands.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>

using namespace tc;

namespace {

// A step with copies at these heights, x = tick, and a hitbox 10 high.
SearchStep step(int tick, std::vector<float> ys, std::vector<std::pair<uint16_t, uint16_t>> links = {}, bool fresh = false) {
    SearchStep s;
    s.tick = tick;
    s.fresh = fresh;
    s.size = 10.f;
    s.y = std::move(ys);
    s.x.assign(s.y.size(), static_cast<float>(tick));
    s.links = std::move(links);
    return s;
}

BandPoint const* at(Band const& band, int tick) {
    for (auto const& p : band) {
        if (p.tick == tick) return &p;
    }
    return nullptr;
}

} // namespace

int main() {
    {
        // Copy 0 has no child: it dies, so it is not where the player can be.
        std::vector<SearchStep> steps{
            step(0, {0.f}, {}, true),
            step(2, {-5.f, 5.f, 50.f}, {{0, 0}, {0, 1}, {0, 2}}),
            step(4, {-4.f, 6.f}, {{1, 0}, {1, 1}}),
            step(6, {-3.f, 7.f}, {{0, 0}, {1, 1}}),
        };
        auto const good = livingCopies(steps);
        assert(good[0][0] == 1);
        assert(good[1][0] == 0 && good[1][1] == 1 && good[1][2] == 0);
        assert(good[3][0] == 1 && good[3][1] == 1);

        auto const bands = searchBands(steps);
        assert(bands.size() == 1);
        auto const* p = at(bands[0], 2);
        assert(p && p->yLo == 5.f && p->yHi == 5.f && p->xLo == 2.f);
        p = at(bands[0], 6);
        assert(p && p->yLo == -3.f && p->yHi == 7.f);
    }
    {
        // A dead end is no place to be, however long it is; a fresh step ends the way of everyone before it.
        std::vector<SearchStep> steps{step(0, {0.f}, {}, true)};
        steps.push_back(step(2, {0.f, 50.f}, {{0, 0}, {0, 1}}));
        for (int t = 4; t <= 600; t += 2) steps.push_back(step(t, {0.f, 50.f}, {{0, 0}, {1, 1}}));
        steps.push_back(step(602, {0.f}, {{0, 0}}));
        steps.push_back(step(604, {7.f}, {}, true));
        auto const good = livingCopies(steps);
        for (size_t i = 1; i <= 300; ++i) assert(good[i][0] == 1 && good[i][1] == 0);
        assert(good[301][0] == 1 && good[302][0] == 1);

        // The places the copies got to keep the dead end as a band of its own.
        assert(searchBands(steps).size() == 1);
        auto const reach = searchBands(steps, 1.f, 10.f, 6, false);
        assert(reach.size() == 2);
        assert(std::any_of(reach.begin(), reach.end(), [](Band const& b) { return b.front().yLo == 50.f && b.back().tick == 600; }));
    }
    {
        // Copies far apart make two bands, a fresh step ends them.
        std::vector<SearchStep> steps;
        steps.push_back(step(0, {0.f, 1.f, 100.f, 101.f}, {}, true));
        for (int t = 2; t <= 10; t += 2) steps.push_back(step(t, {0.f, 1.f, 100.f, 101.f}, {{0, 0}, {1, 1}, {2, 2}, {3, 3}}));
        steps.push_back(step(12, {500.f}, {}, true));
        steps.push_back(step(14, {500.f, 510.f}, {{0, 0}, {0, 1}}));
        auto const bands = searchBands(steps);
        assert(bands.size() == 3);
        assert(bands[0].front().tick == 0 && bands[0].back().tick == 10);
        assert(bands[2].front().yLo == 500.f && bands[2].back().yHi == 510.f);
    }
    {
        // Points that do not move are left out, the last one stays.
        std::vector<SearchStep> steps{step(0, {0.f}, {}, true)};
        for (int t = 1; t <= 40; ++t) {
            auto s = step(t, {0.f, 3.f}, {{0, 0}, {0, 1}});
            s.x.assign(2, 0.f);
            if (t > 1) s.links = {{0, 0}, {1, 1}};
            steps.push_back(s);
        }
        steps[0].x.assign(1, 0.f);
        auto const bands = searchBands(steps);
        assert(bands.size() == 1);
        assert(bands[0].size() < 10);
        assert(bands[0].back().tick == 40);
    }
    {
        // A place that splits around a saw and closes behind it: the bands share a moment at both ends, no seams.
        // `length`: for how many steps the hole is there.
        auto around = [](int length) {
            std::vector<SearchStep> steps{step(0, {0.f, 8.f, 16.f}, {}, true)};
            steps.push_back(step(2, {0.f, 8.f, 16.f}, {{0, 0}, {1, 1}, {2, 2}}));
            for (int i = 0; i < length; ++i) {
                using Links = std::vector<std::pair<uint16_t, uint16_t>>;
                steps.push_back(step(4 + 2 * i, {0.f, 16.f}, i == 0 ? Links{{0, 0}, {1, 0}, {2, 1}} : Links{{0, 0}, {1, 1}}));
            }
            steps.push_back(step(4 + 2 * length, {0.f, 8.f, 16.f}, {{0, 0}, {0, 1}, {1, 2}}));
            return searchBands(steps);
        };
        auto const bands = around(6);
        assert(bands.size() == 2);
        for (auto const& band : bands) {
            auto const* before = at(band, 2);
            auto const* after = at(band, 16);
            assert(before && before->yLo == 0.f && before->yHi == 16.f);
            assert(after && after->yLo == 0.f && after->yHi == 16.f);
        }
        // Too short for anything to be in the way: no hole.
        assert(around(5).size() == 1);
    }
    {
        // Too many copies: the player's own, the edges of every place, and the slowest and fastest at a height stay.
        std::vector<CopyState> copies{{50.f, 0.f}};
        for (int y = 0; y < 100; ++y) {
            for (int vy = -5; vy <= 5; ++vy) copies.push_back({static_cast<float>(y), static_cast<float>(vy)});
        }
        copies.push_back({500.f, 1.f});
        auto const picked = pickStates(copies, 128, 10.f);
        assert(picked.size() == 128 && picked.front() == 0);
        auto has = [&](auto test) { return std::any_of(picked.begin(), picked.end(), [&](size_t i) { return test(copies[i]); }); };
        assert(has([](CopyState const& c) { return c.y == 0.f; }));
        assert(has([](CopyState const& c) { return c.y == 99.f; }));
        assert(has([](CopyState const& c) { return c.y == 500.f; }));
        for (float y = 0.f; y < 90.f; y += 10.f) {
            assert(has([&](CopyState const& c) { return c.y >= y && c.y < y + 10.f && c.vy == -5.f; }));
            assert(has([&](CopyState const& c) { return c.y >= y && c.y < y + 10.f && c.vy == 5.f; }));
        }
        auto sorted = picked;
        std::sort(sorted.begin(), sorted.end());
        assert(std::adjacent_find(sorted.begin(), sorted.end()) == sorted.end());
        assert(pickStates(copies, 5000, 10.f).size() == copies.size());
    }
    {
        // The way of a copy that is not kept goes on in the one most like it, never in one with other gravity.
        std::vector<CopyState> copies{{0.f, 0.f}, {10.f, 0.f}, {9.f, 0.f}, {10.f, 0.f, true}};
        auto const places = placesAfterPick(copies, {0, 1});
        assert((places == std::vector<int>{0, 1, 1, -1}));
    }
    assert(searchBands({}).empty());

    std::cout << "Border band tests passed\n";
}
