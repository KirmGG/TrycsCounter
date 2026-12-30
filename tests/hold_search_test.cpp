// The window of the last press with the best hold: made-up flights, against trying every press with every hold.
#include "../src/HoldSearch.hpp"

#include <cassert>
#include <cmath>
#include <functional>
#include <iostream>
#include <random>

using namespace tc;

namespace {

using Flight = std::function<bool(int, int)>;   // shifts of the press and of the release

HoldSearch run(HoldSearch::Limits const& limits, Flight const& lives) {
    HoldSearch search(limits);
    while (auto const t = search.next()) {
        assert(search.next() == t);
        assert(limits.hold + t->hold > 0 && t->press + t->hold <= limits.releaseLatest);
        search.report(lives(t->press, t->press + t->hold));
    }
    return search;
}

} // namespace

int main() {
    HoldSearch::Limits limits;
    limits.earliest = -8000;
    limits.latest = 8000;
    limits.releaseLatest = 100000;
    limits.hold = 60000;
    limits.holdBy = 8000;
    limits.frame = 1000;
    limits.enough = 17001;

    // A gap: the press has to be between two times, and the height after the hold inside a band. The widest window for one
    // hold is known.
    {
        std::mt19937 random(11);
        auto between = [&](int a, int b) { return std::uniform_int_distribution<int>(a, b)(random); };
        int checked = 0;
        size_t most = 0;
        while (checked < 300) {
            int const early = -between(0, 600), late = between(0, 600), band = between(20, 500), at = between(-300, 300);
            double const slope = between(12, 40) / 10.0;   // a later press costs this much of the hold
            Flight const flight = [&](int p, int r) {
                return p >= early && p <= late && std::abs(r - p * slope - at) <= band / 2.0;
            };
            if (!flight(0, 0)) continue;
            ++checked;
            int best = 0;
            for (int h = -3000; h <= 3000; ++h) {
                int const low = std::max<int>(early, static_cast<int>(std::ceil((h - at - band / 2.0) / (slope - 1))));
                int const high = std::min<int>(late, static_cast<int>(std::floor((h - at + band / 2.0) / (slope - 1))));
                best = std::max(best, high - low + 1);
            }
            auto const search = run(limits, flight);
            assert(std::abs(best - search.window().width()) <= 4);
            most = std::max(most, search.tries());
        }
        std::cout << "hold search: at most " << most << " tries\n";
        assert(most < 700);
    }

    // The hold does not matter: the window as it is, with the hold of the player.
    {
        auto const search = run(limits, [](int p, int) { return p >= -45 && p <= 11; });
        assert(search.window().low == -45 && search.window().high == 11 && search.window().hold == 0);
        assert(search.tries() < 300);
    }

    // A release that has to be in one certain frame, and a press window narrower than that.
    {
        auto const search = run(limits, [](int p, int r) { return p >= -462 && p <= 4 && r >= -3 && r <= 996; });
        assert(search.window().low == -462 && search.window().high == 4);
    }

    // Two thousandths more with another hold are only rounding.
    {
        auto const search = run(limits, [](int p, int r) { return p >= -45 && p <= (r - p > 100 ? 13 : 11); });
        assert(search.window().high == 11 && search.window().hold == 0);
    }

    // The width grows in stairs: a flat part is not the end.
    {
        auto const search = run(limits, [](int p, int r) {
            int const hold = r - p;
            if (hold < -200 || hold > 1500) return false;
            int const stair = std::min(std::max(hold, 0) / 150, 6);
            return p >= -20 - 30 * stair && p <= 20 + 30 * stair;
        });
        assert(search.window().width() == 401);
    }

    // Works only exactly on a frame: three frames in a row, like for every other click.
    {
        auto const search = run(limits, [](int p, int) { return p % 1000 == 0 && std::abs(p) <= 1000; });
        assert(search.window().low <= -1000 && search.window().high >= 1000);
    }

    // Everything works: the limits, after a few tries.
    {
        auto const search = run(limits, [](int, int) { return true; });
        assert(search.window().openLow && search.window().low == -8000 && search.tries() < 60);
    }

    // The run ends soon: the release stays in it.
    {
        auto ends = limits;
        ends.releaseLatest = 300;
        auto const search = run(ends, [](int p, int) { return p >= -500; });
        assert(search.window().high + search.window().hold <= 300 && search.window().low == -500);
    }

    // Whole frames.
    {
        HoldSearch::Limits whole;
        whole.earliest = -8;
        whole.latest = 8;
        whole.releaseLatest = 100;
        whole.hold = 30;
        whole.holdBy = 8;
        whole.enough = 18;
        auto const search = run(whole, [](int p, int r) { return p >= -3 && p <= 4 && std::abs(r - 2 * p) <= 4; });
        assert(search.window().width() == 8);
    }

    // A short tap stays a tap.
    {
        auto tap = limits;
        tap.hold = 400;
        auto const search = run(tap, [](int p, int r) { return r - p <= 50 && std::abs(p) <= 3000; });
        assert(search.window().low == -3000 && search.window().high == 3000);
    }

    std::cout << "hold search: ok\n";
}
