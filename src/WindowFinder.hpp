#pragma once
// Finds the window of a click that nobody passed yet, without the game. Too early dies on one thing and too late on
// another, and the window lies between: every place where the end of the run changes is split until nothing fits there.

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <tuple>
#include <utility>
#include <vector>

namespace tc {

// How a try ended: the raw tick of the death and what killed the icon. A run that lived reaches the end of the check.
struct FindTry {
    int reach = 0;
    uintptr_t killer = 0;
};

class WindowFinder {
public:
    // Shifts that pass, both ends included. Open: the search did not go further on that side.
    struct Window {
        int low = 0;
        int high = 0;
        int reach = 0;
        int level = 0;   // a try that gets this far passes
        bool openLow = false;
        bool openHigh = false;
        bool own = false;   // the click as it was is one of them

        int middle() const { return low + (high - low) / 2; }
    };

private:
    static constexpr size_t kMaxTries = 4000;
    static constexpr int kSmooth = 6;   // raw ticks: deaths this close to each other are the same death

    std::map<int, FindTry> m_tries;
    std::vector<int> m_starts;
    size_t m_start = 0;
    std::optional<int> m_asked;
    int m_frame = 1;
    int m_ticks = 1;
    bool m_onlyWindow = false;
    int m_gap = 0;
    int m_exact = 1;
    bool m_ownFails = false;

    using It = std::map<int, FindTry>::const_iterator;

    // A click moved a little ends the run a little earlier or later.
    bool close(It a, It b) const {
        int const width = b->first - a->first;
        return std::abs(a->second.reach - b->second.reach) <= kSmooth + 2 * width * m_ticks / m_frame;
    }

    // The tries around `from` that end like it, or at `level` or further.
    std::pair<It, It> spread(It from, int level) const {
        auto joins = [&](It a, It b) {
            return this->close(a, b) || (a->second.reach >= level && b->second.reach >= level);
        };
        auto low = from;
        while (low != m_tries.begin() && joins(std::prev(low), low)) --low;
        auto high = from;
        while (std::next(high) != m_tries.end() && joins(high, std::next(high))) ++high;
        return {low, high};
    }

    // The widest gap the uneventful parts are left with. Around the click it is smaller, as long as nothing was found.
    int gapFor(int middle, bool found) const {
        if (m_gap > 0) return m_gap;
        if (found) return std::max(1, m_frame / 4);
        return std::max(1, std::abs(middle) <= 5 * m_frame ? m_frame / 64 : m_frame / 8);
    }

    // Tries a gap still takes, about. `pick`: called with the kind of a gap to split, lower goes first.
    template <class Pick>
    double gaps(Pick pick) const {
        auto const window = this->found();
        int const level = window ? window->level : INT_MAX;
        double left = 0.0;
        for (auto a = m_tries.begin(); a != m_tries.end() && std::next(a) != m_tries.end(); ++a) {
            auto const b = std::next(a);
            int const width = b->first - a->first;
            if (width <= m_exact) continue;
            if (m_onlyWindow && window && (b->first < window->low || a->first > window->high)) continue;
            bool const passA = a->second.reach >= level;
            bool const passB = b->second.reach >= level;
            int const middle = a->first + width / 2;
            if (passA != passB || (!(passA && passB) && (a->second.killer != b->second.killer || !this->close(a, b)))) {
                for (int w = width; w > 1; w = (w + 1) / 2) ++left;
                pick(passA != passB ? 0 : 1, width, middle);
            } else if (int const gap = this->gapFor(middle, window && !window->own); width > gap) {
                left += static_cast<double>(width) / gap - 1.0;
                pick(2, width, middle);
            }
        }
        return left;
    }

public:
    // `frame`: shifts in a frame, `ticks`: raw ticks in a frame. `onlyWindow`: the click passes, only its edges are looked
    // for. `gap`: how far apart tries stay where nothing changes, 0: chosen here. `exact`: how close to an edge the search
    // goes. `ownFails`: the click as it was does not pass, even if every try ends close to it.
    void begin(int low, int high, int frame, int ticks, bool onlyWindow = false, int gap = 0, int exact = 1,
        bool ownFails = false) {
        *this = {};
        m_gap = gap;
        m_exact = std::max(1, exact);
        m_onlyWindow = onlyWindow;
        m_ownFails = ownFails;
        m_frame = std::max(1, frame);
        m_ticks = std::max(1, ticks);
        low = std::min(low, 0);
        high = std::max(high, 0);
        m_starts.push_back(0);
        for (int by = m_frame; by <= std::max(-low, high); by += m_frame) {
            if (by <= high) m_starts.push_back(by);
            if (-by >= low) m_starts.push_back(-by);
        }
        for (int end : {low, high}) {
            if (end % m_frame != 0) m_starts.push_back(end);
        }
    }

    // The next shift to try, the same one until its end is reported. Nullopt: done.
    std::optional<int> next() {
        if (m_asked) return m_asked;
        if (m_start < m_starts.size()) return m_asked = m_starts[m_start++];
        if (m_tries.size() >= kMaxTries) return std::nullopt;
        int bestKind = INT_MAX;
        int bestWidth = 0;
        int best = 0;
        this->gaps([&](int kind, int width, int middle) {
            bool const better = kind != bestKind ? kind < bestKind
                : width != bestWidth ? width > bestWidth : std::abs(middle) < std::abs(best);
            if (!better) return;
            bestKind = kind;
            bestWidth = width;
            best = middle;
        });
        if (bestKind != INT_MAX) m_asked = best;
        return m_asked;
    }

    void report(FindTry const& end) {
        if (!m_asked) return;
        m_tries[*m_asked] = end;
        m_asked.reset();
    }

    // The timings that get the icon furthest, nullopt when no timing does better than its neighbours.
    std::optional<Window> found() const {
        auto const own = m_tries.find(0);
        if (own == m_tries.end() || m_tries.size() < 2) return std::nullopt;
        int furthest = INT_MIN;
        for (auto const& [shift, end] : m_tries) furthest = std::max(furthest, end.reach);
        auto pick = m_tries.end();
        for (auto it = m_tries.begin(); it != m_tries.end(); ++it) {
            if (it->second.reach < furthest - kSmooth) continue;
            if (pick == m_tries.end() || std::abs(it->first) < std::abs(pick->first)) pick = it;
        }
        auto [low, high] = this->spread(pick, INT_MAX);
        bool const inside = !m_ownFails && low->first <= 0 && high->first >= 0;
        // Where a click that does not pass ends: the one of the player, or the ones right beside the window.
        int fail = INT_MAX;
        if (!inside) {
            fail = own->second.reach;
        } else {
            if (low != m_tries.begin()) fail = std::prev(low)->second.reach;
            if (std::next(high) != m_tries.end()) fail = std::min(fail, std::next(high)->second.reach);
        }
        int level = INT_MIN;
        if (fail != INT_MAX) {
            if (pick->second.reach - fail <= kSmooth) return std::nullopt;
            level = fail + (pick->second.reach - fail) / 2;
            std::tie(low, high) = this->spread(pick, level);
            // It fades into clicks that do not pass: the furthest of the failed ones, not a window.
            for (auto it = low;; ++it) {
                if (it->second.reach <= fail + kSmooth) return std::nullopt;
                if (it == high) break;
            }
        }
        return Window{low->first, high->first, pick->second.reach, level, low == m_tries.begin(),
            std::next(high) == m_tries.end(), low->first <= 0 && high->first >= 0};
    }

    size_t tries() const { return m_tries.size(); }
    int low() const { return m_tries.empty() ? 0 : m_tries.begin()->first; }
    int high() const { return m_tries.empty() ? 0 : m_tries.rbegin()->first; }
    FindTry const& at(int shift) const { return m_tries.at(shift); }

    double progress() const {
        double const left = static_cast<double>(m_starts.size() - m_start) + this->gaps([](int, int, int) {});
        double const done = static_cast<double>(m_tries.size());
        return done / std::max(1.0, done + left);
    }
};

} // namespace tc
