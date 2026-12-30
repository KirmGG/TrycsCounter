#pragma once

// Hitborders: the bands of positions the players can have, from a search over their inputs.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <tuple>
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

// What decides where a copy can go from here.
struct CopyState {
    float y = 0.f;
    float vy = 0.f;
    uint32_t upsideDown : 1 = 0;
    uint32_t flags : 31 = 0;   // mode, on the ground, holding

    uint32_t kind() const { return static_cast<uint32_t>(flags) << 1 | upsideDown; }
};

// A way from a kept copy of the step before, with the button down or up. `kept`: the kept copy it goes on in, and how
// much higher and faster than that one it really is. kDied: it did not live through the step.
struct CopyLink {
    static constexpr uint16_t kDied = 0xFFFF;
    static constexpr float kFineY = 256.f;
    static constexpr float kFineVy = 1024.f;
    uint16_t parent : 15 = 0;
    uint16_t down : 1 = 0;
    uint16_t kept = kDied;
    int16_t dy = 0;
    int16_t dvy = 0;
};

// One physics step of the search: where the copies kept after it are, and every way they came from the step before.
// A fresh step starts the search again from the player (a respawn or a teleport). `size`: the height of the hitbox.
// `move`: how far a copy goes per unit of its speed. `thinned`: there were too many copies, some were not kept.
struct SearchStep {
    int tick = 0;
    bool fresh = false;
    bool thinned = false;
    float size = 0.f;
    float move = 0.225f;
    std::vector<float> x;
    std::vector<CopyState> copies;
    std::vector<CopyLink> links;
};

// How unlike two copies are: this much height counts as much as one unit of speed.
constexpr float kHeightPerSpeed = 4.f;
inline float unlike(CopyState const& a, CopyState const& b) {
    return std::abs(a.y - b.y) / kHeightPerSpeed + std::abs(a.vy - b.vy) + (a.flags != b.flags ? 3.f : 0.f);
}

// Which copies to keep when there are more than `limit`: the player's own (0), the lowest and highest of every place
// (heights more than `gap` apart), and one for every cell of a grid over height and speed.
inline std::vector<size_t> pickStates(std::vector<CopyState> const& copies, size_t limit, float gap) {
    constexpr size_t kPerEdge = 2;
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

    // The copy nearest to the middle of every cell of this height.
    struct Entry {
        std::tuple<uint32_t, int, int> cell;
        float off;
        size_t index;
        bool operator<(Entry const& o) const { return std::tie(cell, off, index) < std::tie(o.cell, o.off, o.index); }
    };
    std::vector<Entry> entries(copies.size());
    auto cells = [&](float height) {
        for (size_t i = 0; i < copies.size(); ++i) {
            auto const& c = copies[i];
            float const row = c.y / height;
            float const column = c.vy / (height / kHeightPerSpeed);
            entries[i] = {{c.kind(), static_cast<int>(std::floor(row)), static_cast<int>(std::floor(column))},
                std::abs(row - std::floor(row) - 0.5f) + std::abs(column - std::floor(column) - 0.5f), i};
        }
        std::sort(entries.begin(), entries.end());
        std::vector<size_t> middles;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i == 0 || entries[i].cell != entries[i - 1].cell) middles.push_back(entries[i].index);
        }
        return middles;
    };
    float tooFine = 0.05f;
    float fits = 60.f;
    for (int i = 0; i < 8; ++i) {
        float const middle = std::sqrt(tooFine * fits);
        (cells(middle).size() + picked.size() > limit ? tooFine : fits) = middle;
    }
    for (size_t i : cells(fits)) take(i);

    // Places left over, evenly over the rest.
    std::vector<size_t> rest;
    for (size_t i : order) {
        if (!taken[i]) rest.push_back(i);
    }
    size_t const left = std::min(limit - picked.size(), rest.size());
    for (size_t j = 0; j < left; ++j) take(rest[j * rest.size() / left]);
    return picked;
}

// For every copy its place in `picked`, or the place of the kept copy most like it. -1 when no kept copy has the same
// gravity.
inline std::vector<int> placesAfterPick(std::vector<CopyState> const& copies, std::vector<size_t> const& picked) {
    std::vector<int> places(copies.size(), -1);
    for (size_t k = 0; k < picked.size(); ++k) places[picked[k]] = static_cast<int>(k);
    for (size_t i = 0; i < copies.size(); ++i) {
        if (places[i] >= 0) continue;
        float best = std::numeric_limits<float>::max();
        for (size_t k = 0; k < picked.size(); ++k) {
            auto const& to = copies[picked[k]];
            float const off = unlike(copies[i], to);
            if (to.upsideDown != copies[i].upsideDown || off >= best) continue;
            best = off;
            places[i] = static_cast<int>(k);
        }
    }
    return places;
}

// The way of copy `child` that goes on in the kept copy `kept`. Too far from it to go on there: it ends.
inline CopyLink linkTo(uint16_t parent, bool down, CopyState const& child, CopyState const& kept, uint16_t index) {
    CopyLink link;
    link.parent = parent;
    link.down = down ? 1 : 0;
    float const dy = child.y - kept.y;
    float const dvy = child.vy - kept.vy;
    if (std::abs(dy) > 60.f || std::abs(dvy) > 15.f) return link;
    link.kept = index;
    link.dy = static_cast<int16_t>(std::lround(dy * CopyLink::kFineY));
    link.dvy = static_cast<int16_t>(std::lround(dvy * CopyLink::kFineVy));
    return link;
}

// Where around a kept copy a player lives on: from `lo` to `hi` above it, for a few speeds slower and faster than it.
struct LivingSpan {
    static constexpr int kSpeeds = 13;
    static constexpr float kSpeedStep = 0.5f;
    static constexpr float kNone = 1e9f;   // lo kNone, hi -kNone: nowhere
    std::array<float, kSpeeds> lo;
    std::array<float, kSpeeds> hi;

    static LivingSpan of(float reach) {
        LivingSpan span;
        span.lo.fill(-reach);
        span.hi.fill(reach);
        return span;
    }
    // Adds `other`: next to this one it makes it longer, apart from it the one nearer to the copy stays.
    void add(LivingSpan const& other) {
        for (int i = 0; i < kSpeeds; ++i) {
            bool const none = lo[i] > hi[i];
            bool const together = none || other.lo[i] > other.hi[i] || (other.lo[i] <= hi[i] + 0.02f && lo[i] <= other.hi[i] + 0.02f);
            float const away = std::max({lo[i], -hi[i], 0.f});
            float const otherAway = std::max({other.lo[i], -other.hi[i], 0.f});
            bool const nearer = otherAway < away || (otherAway == away && other.hi[i] - other.lo[i] > hi[i] - lo[i]);
            float const newLo = together ? std::min(lo[i], other.lo[i]) : nearer ? other.lo[i] : lo[i];
            float const newHi = together ? std::max(hi[i], other.hi[i]) : nearer ? other.hi[i] : hi[i];
            lo[i] = newLo;
            hi[i] = newHi;
        }
    }
    // The same places for a player that is `dy` above and `dvy` faster than the copy, one step before (`move`: see
    // SearchStep). Between two speeds the edges go straight.
    LivingSpan seenFrom(float dy, float dvy, float move, float reach) const {
        auto span = of(-kNone);
        float const shift = dvy / kSpeedStep;
        int const whole = static_cast<int>(std::floor(shift + 1e-3f));
        float const part = std::max(shift - static_cast<float>(whole), 0.f) < 2e-3f ? 0.f : shift - static_cast<float>(whole);
        int const more = part > 0.f ? 1 : 0;
        for (int i = std::max(0, -whole); i < kSpeeds - std::max(0, whole + more); ++i) {
            int const at = i + whole;
            float const off = dy + static_cast<float>(i - kSpeeds / 2) * kSpeedStep * move;
            float const newLo = std::max(lo[at] + (lo[at + more] - lo[at]) * part - off, -reach);
            float const newHi = std::min(hi[at] + (hi[at + more] - hi[at]) * part - off, reach);
            bool const some = newLo <= newHi;
            span.lo[i] = some ? newLo : kNone;
            span.hi[i] = some ? newHi : -kNone;
        }
        return span;
    }
    void cut(float below, float above) {
        for (int i = 0; i < kSpeeds; ++i) {
            bool const some = std::max(lo[i], below) <= std::min(hi[i], above);
            lo[i] = some ? std::max(lo[i], below) : kNone;
            hi[i] = some ? std::min(hi[i], above) : -kNone;
        }
    }
    bool hasCopy() const { return lo[kSpeeds / 2] <= 1e-2f && hi[kSpeeds / 2] >= -1e-2f; }
};

// The kept copies from which the rest of the run can still be lived through (up to the next fresh step). A way through a
// copy that was not kept goes on in one close to it. That jump is not free, or a way could climb a bit at every step: it
// keeps how far it is off, and every kept copy knows where around it a player lives on.
inline std::vector<std::vector<char>> livingCopies(std::vector<SearchStep> const& steps) {
    constexpr float kReach = 8.f;     // a kept copy says nothing about places further away
    constexpr float kReachVy = LivingSpan::kSpeedStep * (LivingSpan::kSpeeds / 2);
    constexpr size_t kNearest = 6;    // kept copies that stand for one that was not kept
    // Where the copies with the same button and state lived and died, by height.
    struct Fate {
        uint32_t kind = 0;
        float y = 0.f;
        bool lived = false;
        bool operator<(Fate const& o) const { return std::tie(kind, y, lived) < std::tie(o.kind, o.y, o.lived); }
    };

    std::vector<std::vector<char>> good(steps.size());
    std::vector<LivingSpan> spans;
    std::vector<LivingSpan> before;
    struct Kept {
        float y = 0.f;
        float x = 0.f;
        CopyState state;
        uint16_t index = 0;
    };
    std::vector<Kept> kept;   // by height
    std::vector<Fate> fates;
    for (size_t t = steps.size(); t-- > 0;) {
        auto const& copies = steps[t].copies;
        if (t + 1 == steps.size() || steps[t + 1].fresh) {
            before.assign(copies.size(), LivingSpan::of(kReach));
        } else {
            auto const& next = steps[t + 1];
            before.assign(copies.size(), LivingSpan::of(-LivingSpan::kNone));
            kept.clear();
            for (size_t i = 0; i < next.copies.size(); ++i) kept.push_back({next.copies[i].y, next.x[i], next.copies[i], static_cast<uint16_t>(i)});
            std::sort(kept.begin(), kept.end(), [](Kept const& a, Kept const& b) { return a.y < b.y; });
            auto kindOf = [&](CopyLink const& link) { return copies[link.parent].kind() << 1 | link.down; };
            fates.clear();
            for (auto const& link : next.links) {
                if (link.parent < copies.size()) fates.push_back({kindOf(link), copies[link.parent].y, link.kept != CopyLink::kDied});
            }
            std::sort(fates.begin(), fates.end());

            for (auto const& link : next.links) {
                if (link.parent >= copies.size() || link.kept >= next.copies.size()) continue;
                float const y = next.copies[link.kept].y + static_cast<float>(link.dy) / CopyLink::kFineY;
                float const vy = next.copies[link.kept].vy + static_cast<float>(link.dvy) / CopyLink::kFineVy;
                LivingSpan span = LivingSpan::of(-LivingSpan::kNone);
                if ((link.dy == 0 && link.dvy == 0) || !next.thinned) {
                    span.add(spans[link.kept].seenFrom(y - next.copies[link.kept].y, vy - next.copies[link.kept].vy, next.move, kReach));
                } else {
                    CopyState child = next.copies[link.kept];
                    child.y = y;
                    child.vy = vy;
                    std::array<std::pair<float, uint16_t>, kNearest> nearest;
                    size_t count = 0;
                    // From this height away, up and down, until no nearer one can come.
                    auto up = std::lower_bound(kept.begin(), kept.end(), y, [](Kept const& k, float value) { return k.y < value; });
                    auto down = up;
                    while (true) {
                        float const toUp = up != kept.end() ? up->y - y : LivingSpan::kNone;
                        float const toDown = down != kept.begin() ? y - (down - 1)->y : LivingSpan::kNone;
                        float const off = std::min(toUp, toDown);
                        if (off > 2.f * kReach || (count == kNearest && off / kHeightPerSpeed >= nearest[count - 1].first)) break;
                        auto const& copy = toUp <= toDown ? *up++ : *--down;
                        if (copy.state.upsideDown != child.upsideDown || std::abs(copy.state.vy - vy) > 2.f * kReachVy ||
                            std::abs(copy.x - next.x[link.kept]) > kReach) continue;
                        std::pair<float, uint16_t> const entry{unlike(child, copy.state), copy.index};
                        if (count == kNearest && entry >= nearest[count - 1]) continue;
                        size_t at = count < kNearest ? count++ : count - 1;
                        for (; at > 0 && entry < nearest[at - 1]; --at) nearest[at] = nearest[at - 1];
                        nearest[at] = entry;
                    }
                    for (size_t i = 0; i < count; ++i) {
                        auto const& copy = next.copies[nearest[i].second];
                        span.add(spans[nearest[i].second].seenFrom(y - copy.y, vy - copy.vy, next.move, kReach));
                    }
                }
                // Not past the height, on either side, where copies with this button died: the edge is half way between
                // the last one that lived and the first one that died.
                float const from = copies[link.parent].y;
                float below = -kReach;
                float above = kReach;
                auto const here = std::lower_bound(fates.begin(), fates.end(), Fate{kindOf(link), from, true});
                float lived = from;
                for (auto fate = here; fate != fates.end() && fate->kind == here->kind && fate->y < from + kReach; ++fate) {
                    if (!fate->lived) {
                        above = (fate->y + lived) / 2.f - from;
                        break;
                    }
                    lived = fate->y;
                }
                lived = from;
                for (auto fate = here; fate != fates.begin() && (fate - 1)->kind == here->kind && (fate - 1)->y > from - kReach; --fate) {
                    if (!(fate - 1)->lived) {
                        below = ((fate - 1)->y + lived) / 2.f - from;
                        break;
                    }
                    lived = (fate - 1)->y;
                }
                span.cut(below, above);
                before[link.parent].add(span);
            }
        }
        good[t].resize(copies.size());
        for (size_t i = 0; i < copies.size(); ++i) good[t][i] = before[i].hasCopy() ? 1 : 0;
        spans.swap(before);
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
        for (size_t t = 0; t < steps.size(); ++t) good[t].assign(steps[t].copies.size(), 1);
    }
    std::vector<std::vector<BandPoint>> pieces(steps.size());
    std::vector<size_t> order;
    for (size_t t = 0; t < steps.size(); ++t) {
        auto const& step = steps[t];
        order.clear();
        for (size_t i = 0; i < step.copies.size(); ++i) {
            if (good[t][i]) order.push_back(i);
        }
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return step.copies[a].y < step.copies[b].y; });
        float const gap = std::max(step.size, minGap);
        for (size_t i : order) {
            float const y = step.copies[i].y;
            if (pieces[t].empty() || y - pieces[t].back().yHi > gap) pieces[t].push_back({step.tick, step.x[i], y, step.x[i], y, step.size});
            pieces[t].back().xHi = step.x[i];
            pieces[t].back().yHi = y;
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
