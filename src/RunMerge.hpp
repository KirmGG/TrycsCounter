#pragma once
// Runs of one click that met: from the same state, with the same clicks left, a run ends the same way.

#include "KnownRuns.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <unordered_map>

namespace tc {

inline uint64_t mixHash(uint64_t hash, uint64_t value) {
    hash = (hash ^ value) * 0x9e3779b97f4a7c15ull;
    return hash ^ (hash >> 32);
}

// The level at one raw tick, as far as two runs are compared.
struct MergePoint {
    struct Player {
        float x = 0.f, y = 0.f, yVel = 0.f, rotation = 0.f, size = 1.f, speed = 0.f;
        unsigned flags = 0;   // ground, gravity, game mode, ...
        unsigned now = 0;     // held button, buffered jump: only has to match where the runs meet
    };
    Player p1, p2;
    bool dual = false;
    float camX = 0.f, camY = 0.f;
    uint64_t events = 0;   // every trigger that fired so far, and when
    uint64_t path = 0;     // the exact way since the first moved click
};

// How far apart two runs may be and still be one.
struct MergeTolerance {
    float place = 0.f;
    // Height and speed must be the same number: a click a thousandth of a frame later is less than 0.001 units away.
    bool exact = true;
};

class RunMerges {
public:
    // The immune player, then four numbers for every moved click: index, tick, inside a step or not, where in the step.
    using Key = KnownRuns::Key;

    static constexpr int kEvery = 8;     // raw ticks between two compared points
    static constexpr int kHistory = 6;   // points in a row that must match

    struct Met {
        Key const* key = nullptr;
        uint64_t path = 0;
    };

    // The same clicks as another run would make, and the ways that led there (0: exactly the same way).
    struct Twin {
        Key key;
        std::vector<uint64_t> paths;
    };

    void clear() {
        m_runs.clear();
        m_byState.clear();
        m_twins.clear();
        m_twinTicks.clear();
        m_current = -1;
    }

    size_t size() const { return m_runs.size(); }

    void begin(Key key) {
        if (m_runs.size() >= kMaxRuns) clear();
        m_current = static_cast<int>(m_runs.size());
        m_runs.push_back({std::move(key), -1, {}});
    }

    // The current run at a multiple of kEvery. `rest` stands for the clicks left and the buttons held.
    void add(int tick, uint64_t rest, MergePoint const& now) {
        if (m_current < 0) return;
        auto& run = m_runs[static_cast<size_t>(m_current)];
        if (run.first < 0) run.first = tick;
        if (tick != run.first + kEvery * static_cast<int>(run.points.size())) {
            m_current = -1;   // a point is missing: this run is not compared any further
            return;
        }
        run.points.push_back(now);
        m_byState[stateKey(tick, rest, cell(now.p1.y))].push_back(m_current);
    }

    // The earlier run the current one has met, if `usable` says its end is known. `baseline`: the points of the recorded
    // run from tick 0 on, where all runs come from. `wholeWay`: the runs must match all the way, not only the last points.
    template <class Usable>
    Met meet(int tick, uint64_t rest, MergePoint const& now, MergeTolerance tolerance,
        std::vector<MergePoint> const& baseline, bool wholeWay, Usable&& usable) const {
        if (m_current < 0) return {};
        auto const& self = m_runs[static_cast<size_t>(m_current)];
        int const last = cell(now.p1.y + tolerance.place);
        for (int at = cell(now.p1.y - tolerance.place); at <= last; ++at) {
            auto const it = m_byState.find(stateKey(tick, rest, at));
            if (it == m_byState.end()) continue;
            for (int const index : it->second) {
                auto const& other = m_runs[static_cast<size_t>(index)];
                auto const* there = pointOf(other, tick, baseline);
                if (!there || there->events != now.events || !close(now, *there, tolerance, true)) continue;
                if (!cameTogether(self, other, tick, tolerance, baseline, wholeWay) || !usable(other.key)) continue;
                return {&other.key, there->path};
            }
        }
        return {};
    }

    // Run `from` met run `to` at `tick`: whatever is clicked later, both stay the same. `home`: the recorded ticks.
    void same(int tick, Key const& from, Key const& to, std::vector<int> const& home, uint64_t path, bool exact) {
        auto const a = split(from, tick, home);
        auto const b = split(to, tick, home);
        if (!a || !b || a->first == b->first) return;
        auto const [it, added] = m_twins.try_emplace({tick, a->first}, TwinStart{b->first, path, exact});
        if (!added && exact && !it->second.exact) it->second = {b->first, path, exact};
        m_twinTicks.insert(tick);
    }

    // The run that `key` turns into by what is known from same(). `exact`: only from runs that met exactly.
    Twin twin(Key key, std::vector<int> const& home, bool exact) const {
        Twin out{std::move(key), {}};
        for (int round = 0; round < 4 && replaceStart(out, home, exact); ++round) {}
        return out;
    }

private:
    static constexpr size_t kMaxRuns = 8000;
    static constexpr float kCell = 4.f;
    static constexpr size_t kMoveSize = 4;

    struct Run {
        Key key;
        int first = -1;
        std::vector<MergePoint> points;
    };
    struct TwinStart {
        Key moves;
        uint64_t path = 0;
        bool exact = false;
    };

    static int cell(float y) { return static_cast<int>(std::floor(y / kCell)); }

    static uint64_t stateKey(int tick, uint64_t rest, int cell) {
        return mixHash(mixHash(rest, static_cast<uint64_t>(tick)), static_cast<uint64_t>(static_cast<int64_t>(cell)));
    }

    static MergePoint const* pointOf(Run const& run, int tick, std::vector<MergePoint> const& baseline) {
        bool const own = run.first >= 0 && tick >= run.first;
        auto const& points = own ? run.points : baseline;
        auto const at = static_cast<size_t>((tick - (own ? run.first : 0)) / kEvery);
        return at < points.size() ? &points[at] : nullptr;
    }

    static bool close(MergePoint::Player const& a, MergePoint::Player const& b, MergeTolerance tolerance, bool now) {
        return a.flags == b.flags && (!now || a.now == b.now) && a.size == b.size && a.speed == b.speed &&
            std::abs(a.x - b.x) <= tolerance.place && std::abs(a.y - b.y) <= (tolerance.exact ? 0.f : tolerance.place) &&
            std::abs(a.yVel - b.yVel) <= (tolerance.exact ? 0.f : 0.001f) &&
            (!tolerance.exact || std::abs(a.rotation - b.rotation) <= 0.01f);
    }

    static bool close(MergePoint const& a, MergePoint const& b, MergeTolerance tolerance, bool now) {
        return a.dual == b.dual && std::abs(a.camX - b.camX) <= tolerance.place && std::abs(a.camY - b.camY) <= tolerance.place &&
            close(a.p1, b.p1, tolerance, now) && (!a.dual || close(a.p2, b.p2, tolerance, now));
    }

    static bool cameTogether(Run const& a, Run const& b, int tick, MergeTolerance tolerance,
        std::vector<MergePoint> const& baseline, bool wholeWay) {
        // Before both runs began they were the recorded run.
        int const begin = std::min(a.first < 0 ? tick : a.first, b.first < 0 ? tick : b.first);
        int const from = wholeWay ? begin : std::max(begin, tick - (kHistory - 1) * kEvery);
        for (int t = tick - kEvery; t >= from; t -= kEvery) {
            auto const* p = pointOf(a, t, baseline);
            auto const* q = pointOf(b, t, baseline);
            if (!p || !q || !close(*p, *q, tolerance, false)) return false;
        }
        return true;
    }

    // The moves made before `tick` and the ones after it. Empty when a click was moved across `tick`.
    static std::optional<std::pair<Key, Key>> split(Key const& key, int tick, std::vector<int> const& home) {
        if (key.empty()) return std::nullopt;
        std::pair<Key, Key> parts{{key.front()}, {}};
        for (size_t at = 1; at + kMoveSize <= key.size(); at += kMoveSize) {
            auto const input = static_cast<size_t>(key[at]);
            if (input >= home.size()) return std::nullopt;
            bool const before = key[at + 1] < tick;
            if (before != (home[input] < tick)) return std::nullopt;
            auto& part = before ? parts.first : parts.second;
            auto const from = key.begin() + static_cast<std::ptrdiff_t>(at);
            part.insert(part.end(), from, from + kMoveSize);
        }
        return parts;
    }

    bool replaceStart(Twin& run, std::vector<int> const& home, bool exact) const {
        for (int const tick : m_twinTicks) {
            auto const parts = split(run.key, tick, home);
            if (!parts) continue;
            auto const it = m_twins.find({tick, parts->first});
            if (it == m_twins.end() || (exact && !it->second.exact)) continue;
            // In the order of the clicks, as every key.
            std::map<int, std::array<int, kMoveSize>> moves;
            for (auto const* part : {&it->second.moves, &parts->second}) {
                for (size_t at = part == &parts->second ? 0 : 1; at + kMoveSize <= part->size(); at += kMoveSize)
                    std::copy_n(part->begin() + static_cast<std::ptrdiff_t>(at), kMoveSize, moves[(*part)[at]].begin());
            }
            run.key.resize(1);
            for (auto const& [input, move] : moves) run.key.insert(run.key.end(), move.begin(), move.end());
            run.paths.push_back(it->second.path);
            return true;
        }
        return false;
    }

    std::vector<Run> m_runs;
    int m_current = -1;
    std::unordered_map<uint64_t, std::vector<int>> m_byState;
    std::map<std::pair<int, Key>, TwinStart> m_twins;
    std::set<int, std::greater<int>> m_twinTicks;
};

} // namespace tc
