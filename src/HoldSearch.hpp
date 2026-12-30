#pragma once
// The window of the last press of a run, without the game. It depends on how long the button is held, so it is measured
// with the hold that leaves the press the most time, not with the player's own.

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <optional>

namespace tc {

class HoldSearch {
public:
    // How far the tap moves, and by how much it is held longer, in steps.
    struct Try {
        int press = 0;
        int hold = 0;
        auto operator<=>(Try const&) const = default;
    };

    // Presses from `low` to `high` live with this hold.
    struct Window {
        int hold = 0;
        int low = 0;
        int high = 0;
        bool openLow = false;    // it goes on after the furthest shift that is tried
        bool openHigh = false;

        int width() const { return high - low + 1; }
    };

    struct Limits {
        int earliest = 0;        // press
        int latest = 0;
        int releaseLatest = 0;
        int hold = 1;            // as played
        int holdBy = 0;          // other holds: up to this much shorter or longer
        int frame = 1;           // steps in a frame
        int enough = 0;          // a window this wide is not measured any further
    };

private:
    static constexpr size_t kMaxTries = 3000;

    Limits m_limits;
    std::map<Try, bool> m_known;
    std::optional<Try> m_need;
    Window m_window;

    // False too when it has to be played first (m_need).
    bool lives(int press, int hold) {
        if (press < m_limits.earliest || press > m_limits.latest || press + hold > m_limits.releaseLatest) return false;
        if (auto const it = m_known.find({press, hold}); it != m_known.end()) return it->second;
        if (!m_need) m_need = Try{press, hold};
        return false;
    }

    // The last press that lives with `hold`, from `inside` on in one direction. It is expected at `guess`.
    int edge(int hold, int inside, int guess, int stride, int side) {
        int pass = inside;
        std::optional<int> fail;
        if ((guess - inside) * side > 0) {
            if (this->lives(guess, hold)) pass = guess;
            else fail = guess;
        }
        while (!m_need && !fail) {
            int const next = pass + side * stride;
            if (this->lives(next, hold)) pass = next;
            else fail = next;
            stride *= 2;
        }
        for (; !m_need && std::abs(*fail - pass) > stride; stride *= 2) {
            int const next = *fail - side * stride;
            if (this->lives(next, hold)) {
                pass = next;
                break;
            }
            fail = next;
        }
        while (!m_need && std::abs(*fail - pass) > 1) {
            int const middle = pass + (*fail - pass) / 2;
            if (this->lives(middle, hold)) pass = middle;
            else fail = middle;
        }
        return pass;
    }

    // The window with `hold`. `from`: the window with a hold close to it. `stride`: how far its edges can be from those.
    std::optional<Window> measure(int hold, Window const& from, int stride) {
        int const by = hold - from.hold;
        int const middle = from.low + (from.high - from.low) / 2;
        std::optional<int> inside;
        for (int press : {middle, from.low, from.high, middle + by / 2, middle - by / 2, middle + by, middle - by}) {
            if (this->lives(press, hold)) inside = press;
            if (inside || m_need) break;
        }
        if (!inside) return std::nullopt;
        Window w{hold};
        w.low = this->edge(hold, *inside, from.low, stride, -1);
        if (!m_need) w.high = this->edge(hold, *inside, from.high, stride, 1);
        w.openLow = w.low == m_limits.earliest;
        w.openHigh = w.high == m_limits.latest;
        return w;
    }

    // Goes through the whole search with what is known, up to the first try that has to be played.
    void search() {
        m_need.reset();
        // Whole frames first, like every other click: some levels let a press through only on them.
        auto const own = this->measure(0, Window{}, m_limits.frame);
        if (m_need || !own) return;
        auto best = *own;
        m_window = best;
        int step = std::max(1, m_limits.frame / 4);
        int side = 1;
        while (step > 0 && best.width() < m_limits.enough && !(best.openLow && best.openHigh)) {
            bool moved = false;
            for (int turn = 0; turn < 2 && !moved; ++turn, side = -side) {
                int const hold = best.hold + side * step;
                if (std::abs(hold) > m_limits.holdBy || m_limits.hold + hold <= 0) continue;
                auto const w = this->measure(hold, best, step);
                if (m_need) return;
                if (!w || w->width() <= best.width()) continue;
                m_window = best = *w;
                moved = true;
                side = -side;   // the loop turns it back: on in this direction
            }
            // Wider steps again after a move: the width grows in stairs, and a small step stays on one of them.
            step = moved ? std::min(step * 2, m_limits.frame) : step / 2;
        }
        // The game rounds speeds, so a window differs by a few thousandths between holds that work the same.
        if (best.width() - own->width() <= m_limits.frame * 3 / 1000) m_window = *own;
    }

public:
    explicit HoldSearch(Limits const& limits) : m_limits(limits) {
        m_known[{0, 0}] = true;   // as played
    }

    // The next try, the same one until it is reported. Nullopt: done.
    std::optional<Try> next() {
        if (m_known.size() > kMaxTries) return std::nullopt;
        if (!m_need) this->search();
        return m_need;
    }

    void report(bool lived) {
        if (!m_need) return;
        m_known[*m_need] = lived;
        m_need.reset();
    }

    Window const& window() const { return m_window; }
    size_t tries() const { return m_known.size(); }
};

} // namespace tc
