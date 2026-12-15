#pragma once

// Hitborders: the bands of positions the players can have, from a search over their inputs.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace tc {

// Where a player was at a raw tick, in object layer space.
struct PathPoint {
    int tick = 0;
    float x = 0.f;
    float y = 0.f;
};

// One moment of a band: the lowest and the highest position of the player, and the size of its hitbox (0: unknown).
struct BandPoint {
    int tick = 0;
    float xLo = 0.f;
    float yLo = 0.f;
    float xHi = 0.f;
    float yHi = 0.f;
    float size = 0.f;
};
using Band = std::vector<BandPoint>;

// One physics step of the search: where the copies kept after it are, and for every copy that lived through it
// the kept copy of the step before that it came from and the kept copy it became. A fresh step starts the search
// again from the player (a respawn or a teleport). `size`: the height of the hitbox.
struct SearchStep {
    int tick = 0;
    bool fresh = false;
    float size = 0.f;
    std::vector<float> x;
    std::vector<float> y;
    std::vector<std::pair<uint16_t, uint16_t>> links;
};

// What decides where a copy can go from here.
struct CopyState {
    float y = 0.f;
    float vy = 0.f;
    bool upsideDown = false;
    uint32_t flags = 0;   // mode, on the ground, holding
};

// Which copies to keep when there are more than `limit`. Copy 0 (the player's own) and the lowest and highest
// copies of every place (heights more than `gap` apart) always stay, so its edges are exact. The rest is shared by slots of equal height: in a slot
// the kept copies go evenly from the slowest to the fastest, as those get the furthest.
inline std::vector<size_t> pickStates(std::vector<CopyState> const& copies, size_t limit, float gap) {
    constexpr size_t kPerSlot = 8;
    constexpr size_t kPerEdge = 6;
    std::vector<size_t> order(copies.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    if (copies.size() <= limit) return order;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return copies[a].y < copies[b].y; });

    std::vector<char> taken(copies.size(), 0);
    std::vector<size_t> picked;
    auto take = [&](size_t i) {
        if (taken[i] || picked.size() >= limit) return;
        taken[i] = 1;
        picked.push_back(i);
    };
    take(0);
    for (size_t k = 0; k < order.size();) {
        size_t end = k + 1;
        while (end < order.size() && copies[order[end]].y - copies[order[end - 1]].y <= gap) ++end;
        for (size_t j = 0; j < std::min(kPerEdge, end - k); ++j) {
            take(order[k + j]);
            take(order[end - 1 - j]);
        }
        k = end;
    }

    // The smallest slots that still have enough places: empty heights take none.
    size_t const slots = std::max<size_t>(1, (limit - picked.size()) / kPerSlot);
    float const bottom = copies[order.front()].y;
    float height = std::max(copies[order.back()].y - bottom, 1.f) / static_cast<float>(slots) * 1.001f;
    auto slotOf = [&](size_t i, float size) { return static_cast<int>((copies[i].y - bottom) / size); };
    for (float smaller = height * 0.8f; smaller > 0.5f; smaller *= 0.8f) {
        size_t used = 0;
        int last = -1;
        for (size_t i : order) {
            int const slot = slotOf(i, smaller);
            used += slot != last ? 1 : 0;
            last = slot;
        }
        if (used > slots) break;
        height = smaller;
    }
    for (size_t k = 0; k < order.size();) {
        size_t end = k;
        while (end < order.size() && slotOf(order[end], height) == slotOf(order[k], height)) ++end;
        std::sort(order.begin() + k, order.begin() + end, [&](size_t a, size_t b) {
            return copies[a].vy != copies[b].vy ? copies[a].vy < copies[b].vy : copies[a].y < copies[b].y;
        });
        size_t const n = end - k;
        size_t const share = std::min(kPerSlot, n);
        for (size_t j = 0; j < share; ++j) take(order[k + (share == 1 ? 0 : j * (n - 1) / (share - 1))]);
        k = end;
    }
    // Places left over, evenly over the rest.
    std::vector<size_t> rest;
    for (size_t i : order) {
        if (!taken[i]) rest.push_back(i);
    }
    size_t const left = std::min(limit - picked.size(), rest.size());
    for (size_t j = 0; j < left; ++j) take(rest[j * rest.size() / left]);
    return picked;
}

// For every copy its place in `picked`, or the place of the kept copy most like it: the ways through a copy that is
// not kept go on there. -1 when no kept copy has the same gravity.
inline std::vector<int> placesAfterPick(std::vector<CopyState> const& copies, std::vector<size_t> const& picked) {
    std::vector<int> places(copies.size(), -1);
    for (size_t k = 0; k < picked.size(); ++k) places[picked[k]] = static_cast<int>(k);
    for (size_t i = 0; i < copies.size(); ++i) {
        if (places[i] >= 0) continue;
        auto const& from = copies[i];
        float best = std::numeric_limits<float>::max();
        for (size_t k = 0; k < picked.size(); ++k) {
            auto const& to = copies[picked[k]];
            if (to.upsideDown != from.upsideDown) continue;
            float const off = std::abs(to.y - from.y) + 8.f * std::abs(to.vy - from.vy) + (to.flags != from.flags ? 24.f : 0.f);
            if (off >= best) continue;
            best = off;
            places[i] = static_cast<int>(k);
        }
    }
    return places;
}

// The kept copies from which the rest of the run can still be lived through (up to the next fresh step).
inline std::vector<std::vector<char>> livingCopies(std::vector<SearchStep> const& steps) {
    std::vector<std::vector<char>> good(steps.size());
    for (size_t t = steps.size(); t-- > 0;) {
        bool const last = t + 1 == steps.size() || steps[t + 1].fresh;
        good[t].assign(steps[t].y.size(), last ? 1 : 0);
        if (last) continue;
        for (auto const& [parent, kept] : steps[t + 1].links) {
            if (parent < good[t].size() && kept < good[t + 1].size() && good[t + 1][kept]) good[t][parent] = 1;
        }
    }
    return good;
}

// Where the living copies are at every step: one piece for each place. Two copies are in one place when nothing fits
// between them: anything in the way keeps them at least the height of the hitbox apart. A hole that lasts less than
// `minHole` steps is only a place no copy was at, and is closed. `living` false: every copy, also the ones that die later.
inline std::vector<std::vector<BandPoint>> livingPieces(std::vector<SearchStep> const& steps, float minGap, int minHole,
    bool living = true) {
    auto good = living ? livingCopies(steps) : std::vector<std::vector<char>>(steps.size());
    if (!living) {
        for (size_t t = 0; t < steps.size(); ++t) good[t].assign(steps[t].y.size(), 1);
    }
    std::vector<std::vector<BandPoint>> pieces(steps.size());
    std::vector<size_t> order;
    for (size_t t = 0; t < steps.size(); ++t) {
        auto const& step = steps[t];
        order.clear();
        for (size_t i = 0; i < step.y.size(); ++i) {
            if (good[t][i]) order.push_back(i);
        }
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return step.y[a] < step.y[b]; });
        float const gap = std::max(step.size, minGap);
        for (size_t i : order) {
            if (pieces[t].empty() || step.y[i] - pieces[t].back().yHi > gap)
                pieces[t].push_back({step.tick, step.x[i], step.y[i], step.x[i], step.y[i], step.size});
            pieces[t].back().xHi = step.x[i];
            pieces[t].back().yHi = step.y[i];
        }
    }

    // How many steps in a row every hole has been there, from both sides. Hole i is between piece i and i + 1.
    auto holesAt = [&](size_t t) { return pieces[t].empty() ? size_t{0} : pieces[t].size() - 1; };
    auto countFrom = [&](std::vector<std::vector<int>>& length, size_t t, size_t from) {
        length[t].assign(holesAt(t), 1);
        if (from >= steps.size() || steps[std::max(t, from)].fresh) return;
        for (size_t i = 0; i < length[t].size(); ++i) {
            for (size_t j = 0; j < length[from].size(); ++j) {
                if (std::min(pieces[t][i + 1].yLo, pieces[from][j + 1].yLo) > std::max(pieces[t][i].yHi, pieces[from][j].yHi))
                    length[t][i] = std::max(length[t][i], length[from][j] + 1);
            }
        }
    };
    std::vector<std::vector<int>> before(steps.size());
    std::vector<std::vector<int>> after(steps.size());
    for (size_t t = 0; t < steps.size(); ++t) countFrom(before, t, t - 1);   // t - 1 of the first step is out of range
    for (size_t t = steps.size(); t-- > 0;) countFrom(after, t, t + 1);
    for (size_t t = 0; t < steps.size(); ++t) {
        std::vector<BandPoint> closed;
        for (size_t i = 0; i < pieces[t].size(); ++i) {
            if (i > 0 && before[t][i - 1] + after[t][i - 1] - 1 < minHole) {
                closed.back().xHi = pieces[t][i].xHi;
                closed.back().yHi = pieces[t][i].yHi;
            } else {
                closed.push_back(pieces[t][i]);
            }
        }
        pieces[t] = std::move(closed);
    }
    return pieces;
}

// The bands of the living copies. A band goes on with the piece that overlaps it most. Where a place splits or two
// meet, the bands share the moment before or after, so there is no seam between them. Moments closer than `minStep`
// to the last kept one are left out, the last one of a band is kept.
inline std::vector<Band> searchBands(std::vector<SearchStep> const& steps, float minStep = 1.f, float minGap = 10.f, int minHole = 6,
    bool living = true) {
    auto const pieces = livingPieces(steps, minGap, minHole, living);
    struct Open {
        Band band;
        BandPoint last;
        bool matched = false;
    };
    std::vector<Band> bands;
    std::vector<Open> open;
    auto close = [&](Open& o) {
        if (o.band.back().tick != o.last.tick) o.band.push_back(o.last);
        if (o.band.size() >= 2) bands.push_back(std::move(o.band));
    };
    auto append = [&](Open& o, BandPoint const& p) {
        o.last = p;
        if (!o.band.empty()) {
            auto const& kept = o.band.back();
            if (std::abs(p.xLo - kept.xLo) + std::abs(p.yLo - kept.yLo) < minStep &&
                std::abs(p.xHi - kept.xHi) + std::abs(p.yHi - kept.yHi) < minStep) return;
        }
        o.band.push_back(p);
    };

    for (size_t t = 0; t < steps.size(); ++t) {
        if (steps[t].fresh) {
            for (auto& o : open) close(o);
            open.clear();
        }
        // A place can be a single line that moves on: it still overlaps itself.
        float const reach = std::max(steps[t].size, minGap);
        auto overlap = [&](BandPoint const& a, BandPoint const& b) { return std::min(a.yHi, b.yHi) - std::max(a.yLo, b.yLo) + reach / 2.f; };
        for (auto& o : open) o.matched = false;
        std::vector<Open> next;
        for (auto const& piece : pieces[t]) {
            Open* best = nullptr;    // the free band it goes on from
            Open* split = nullptr;   // a band that already went on with another piece
            for (auto& o : open) {
                if (overlap(o.last, piece) < 0.f) continue;
                auto& found = o.matched ? split : best;
                if (!found || overlap(o.last, piece) > overlap(found->last, piece)) found = &o;
            }
            Open band;
            if (best) {
                best->matched = true;
                band.band = std::move(best->band);
            } else if (split) {
                band.band.push_back(split->last);
            }
            append(band, piece);
            next.push_back(std::move(band));
        }
        for (auto& o : open) {
            if (o.matched) continue;
            // It ends in the place it meets.
            for (auto const& piece : pieces[t]) {
                if (overlap(o.last, piece) < 0.f) continue;
                if (o.band.back().tick != o.last.tick) o.band.push_back(o.last);
                append(o, piece);
                break;
            }
            close(o);
        }
        open = std::move(next);
    }
    for (auto& o : open) close(o);
    return bands;
}

} // namespace tc
