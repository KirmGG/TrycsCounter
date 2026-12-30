#include "../src/BorderBands.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <map>
#include <vector>

using namespace tc;

namespace {

// A step with copies at these heights, x = tick, and a hitbox 10 high.
// Links: from which copy of the step before to which one here.
SearchStep step(int tick, std::vector<float> const& ys, std::vector<std::pair<uint16_t, uint16_t>> const& links = {}, bool fresh = false) {
    SearchStep s;
    s.tick = tick;
    s.fresh = fresh;
    s.size = 10.f;
    s.x.assign(ys.size(), static_cast<float>(tick));
    for (float y : ys) s.copies.push_back({y});
    for (auto const& [parent, kept] : links) s.links.push_back(linkTo(parent, false, s.copies[kept], s.copies[kept], kept));
    return s;
}

BandPoint const* at(Band const& band, int tick) {
    for (auto const& p : band) {
        if (p.tick == tick) return &p;
    }
    return nullptr;
}

// A wave or a ship flies through gates, searched like in the game. Where it lives on is also worked out exactly here:
// for every speed the heights from which it can still get through the rest.
struct Flight {
    static constexpr float kMove = 0.225f;
    static constexpr float kUnit = 0.0172f;   // speeds are whole numbers of this
    static constexpr int kMaxSpeed = 400;
    static constexpr float kTop = 300.f;
    bool wave = false;
    std::vector<std::pair<float, float>> free;   // what is free at every step

    struct State {
        float y = 150.f;
        int speed = 0;
    };
    State step(State s, bool down) const {
        if (wave) {
            s.y += down ? 1.298f : -1.298f;
        } else {
            s.speed = std::clamp(s.speed + (down ? 6 : -5), -kMaxSpeed, kMaxSpeed);
            s.y += static_cast<float>(s.speed) * kUnit * kMove;
        }
        return s;
    }
    bool isFree(size_t t, float y) const { return y >= free[t].first && y <= free[t].second; }
    CopyState stateOf(State const& s) const {
        CopyState state;
        state.y = s.y;
        state.vy = static_cast<float>(s.speed) * kUnit;
        return state;
    }

    // [step][speed]: the heights that live on.
    std::vector<std::vector<std::pair<float, float>>> exact() const {
        size_t const speeds = wave ? 1 : 2 * kMaxSpeed + 1;
        std::vector<std::vector<std::pair<float, float>>> lives(free.size(), std::vector<std::pair<float, float>>(speeds));
        lives.back().assign(speeds, free.back());
        for (size_t t = free.size() - 1; t-- > 0;) {
            for (size_t v = 0; v < speeds; ++v) {
                std::pair<float, float> all{1.f, 0.f};
                for (bool down : {false, true}) {
                    auto const next = step({0.f, static_cast<int>(v) - (wave ? 0 : kMaxSpeed)}, down);
                    auto span = lives[t + 1][wave ? 0 : static_cast<size_t>(next.speed + kMaxSpeed)];
                    if (span.first > span.second) continue;
                    span = {span.first - next.y, span.second - next.y};
                    all = all.first > all.second ? span : std::pair{std::min(all.first, span.first), std::max(all.second, span.second)};
                }
                lives[t][v] = {std::max(all.first, free[t].first), std::min(all.second, free[t].second)};
            }
        }
        return lives;
    }

    // Copies that are said to live or die more than `slack` on the wrong side of the edge, as shares of all.
    std::pair<double, double> wrong(size_t limit, float slack) const {
        std::vector<SearchStep> steps(1);
        std::vector<State> kept(1);
        std::vector<std::vector<State>> all{kept};
        steps[0].fresh = true;
        steps[0].x = {0.f};
        steps[0].copies = {stateOf(kept[0])};
        for (size_t t = 1; t < free.size(); ++t) {
            SearchStep s;
            std::vector<State> next;
            std::vector<CopyState> states;
            struct Way {
                uint16_t parent;
                bool down;
                CopyState child;
                size_t place;
            };
            std::vector<Way> ways;
            std::map<std::pair<long, int>, size_t> same;
            for (size_t i = 0; i < kept.size(); ++i) {
                for (bool down : {false, true}) {
                    auto const child = step(kept[i], down);
                    if (!isFree(t, child.y)) {
                        CopyLink link;
                        link.parent = static_cast<uint16_t>(i);
                        link.down = down;
                        s.links.push_back(link);
                        continue;
                    }
                    auto const [it, added] = same.try_emplace({std::lround(child.y), wave ? 0 : child.speed / 6}, next.size());
                    if (added) {
                        next.push_back(child);
                        states.push_back(stateOf(child));
                    }
                    ways.push_back({static_cast<uint16_t>(i), down, stateOf(child), it->second});
                }
            }
            auto const picked = pickStates(states, limit, 10.f);
            auto const places = placesAfterPick(states, picked);
            s.thinned = picked.size() < states.size();
            kept.clear();
            for (size_t i : picked) {
                kept.push_back(next[i]);
                s.copies.push_back(states[i]);
                s.x.push_back(0.f);
            }
            for (auto const& way : ways) {
                auto const place = static_cast<uint16_t>(places[way.place]);
                s.links.push_back(linkTo(way.parent, way.down, way.child, s.copies[place], place));
            }
            steps.push_back(std::move(s));
            all.push_back(kept);
        }
        auto const good = livingCopies(steps);
        auto const lives = exact();
        double living = 0.0;
        double dead = 0.0;
        double count = 0.0;
        for (size_t t = 0; t < all.size(); ++t) {
            for (size_t i = 0; i < all[t].size(); ++i) {
                auto const& s = all[t][i];
                auto const [lo, hi] = lives[t][wave ? 0 : static_cast<size_t>(s.speed + kMaxSpeed)];
                living += good[t][i] && (lo > hi || s.y < lo - slack || s.y > hi + slack);
                dead += !good[t][i] && s.y > lo + slack && s.y < hi - slack;
                ++count;
            }
        }
        return {living / count, dead / count};
    }
};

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
            using Links = std::vector<std::pair<uint16_t, uint16_t>>;
            auto s = step(t, {0.f, 3.f}, t > 1 ? Links{{0, 0}, {1, 1}} : Links{{0, 0}, {0, 1}});
            s.x.assign(2, 0.f);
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
        // Too many copies: the player's own, the edges of every place, and slow and fast ones at every height stay.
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
            assert(has([&](CopyState const& c) { return c.y >= y && c.y < y + 10.f && c.vy <= -3.f; }));
            assert(has([&](CopyState const& c) { return c.y >= y && c.y < y + 10.f && c.vy >= 3.f; }));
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
    {
        // Every copy goes on in one a little above it. That must not lift it over the gate at the end.
        std::vector<SearchStep> steps{step(0, {0.f, 5.f}, {}, true)};
        for (int t = 1; t <= 40; ++t) {
            auto s = step(t, {0.f, 5.f});
            s.links = {linkTo(0, false, {0.f}, s.copies[0], 0), linkTo(0, true, {4.f}, s.copies[1], 1), linkTo(1, false, {1.f}, s.copies[0], 0),
                linkTo(1, true, {5.f}, s.copies[1], 1)};
            steps.push_back(s);
        }
        steps.push_back(step(41, {30.f}, {}));
        assert(livingCopies(steps)[0] == (std::vector<char>{0, 0}));
    }
    {
        // Gates one after another, each needs a dive or a climb in time.
        for (bool wave : {true, false}) {
            Flight flight;
            flight.wave = wave;
            flight.free.assign(900, {0.f, Flight::kTop});
            float const middles[] = {60.f, 220.f, 180.f, 90.f, 240.f, 150.f};
            for (int gate = 0; gate < 6; ++gate) {
                float const middle = wave ? middles[gate] : 150.f + (middles[gate] - 150.f) * 0.6f;   // a ship turns slowly
                for (size_t t = 0; t < 25; ++t) flight.free[130 + 130 * static_cast<size_t>(gate) + t] = {middle - 20.f, middle + 20.f};
            }
            auto const [living, dead] = flight.wrong(384, 3.f);
            std::cout << (wave ? "wave" : "ship") << ": wrongly living " << living * 100.0 << "%, wrongly dead " << dead * 100.0 << "%\n";
            assert(living < 0.005 && dead < 0.02);
        }
    }
    assert(searchBands({}).empty());

    std::cout << "Border band tests passed\n";
}
