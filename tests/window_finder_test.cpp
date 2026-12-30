// The search for the window of a click nobody passed: made-up obstacles with a known answer.
#include "../src/WindowFinder.hpp"

#include <cassert>
#include <cmath>
#include <functional>
#include <iostream>
#include <random>

using namespace tc;

namespace {

constexpr int kFrame = 1000;
constexpr int kTicks = 2;
constexpr int kClick = 5000;   // raw tick of the player's click
constexpr int kLived = kClick + 1000;

struct Result {
    std::optional<WindowFinder::Window> window;
    size_t tries = 0;
};

Result search(int low, int high, std::function<FindTry(int)> const& play, bool onlyWindow = false) {
    WindowFinder finder;
    finder.begin(low, high, kFrame, kTicks, onlyWindow);
    double progress = 0.0;
    while (auto const shift = finder.next()) {
        assert(*shift >= low && *shift <= high);
        assert(finder.next() == shift);   // until it is reported
        finder.report(play(*shift));
        progress = finder.progress();
        assert(progress >= 0.0 && progress <= 1.0);
    }
    assert(progress > 0.999 || finder.tries() >= 4000);
    return {finder.found(), finder.tries()};
}

int ticksOf(int shift) {
    return static_cast<int>(std::floor(shift * kTicks / static_cast<double>(kFrame)));
}

// A jump over spikes: too early lands on the last one, the sooner the earlier, and much too early runs into the first
// one like a click that is too late. In [from, to] it passes and lives until `pass`.
FindTry spikes(int shift, int from, int to, int pass) {
    if (shift >= from && shift <= to) return {pass, 99};
    if (shift > to) return {kClick + 60, 1};
    int const landed = kClick + 140 + ticksOf(shift - from);
    return landed > kClick + 60 ? FindTry{landed, landed > kClick + 100 ? 3u : 2u} : FindTry{kClick + 60, 1};
}

} // namespace

int main() {
    std::mt19937 random(7);

    // Any width down to a thousandth of a frame, anywhere around the click, found to the thousandth.
    size_t most = 0;
    for (int width : {1, 2, 3, 7, 12, 40, 200, 900, 2500, 6000}) {
        for (int n = 0; n < 40; ++n) {
            int const from = std::uniform_int_distribution<int>(-28000, 21000)(random);
            int const to = from + width - 1;
            if (from <= 0 && to >= 0) continue;
            auto const r = search(-30000, 30000, [&](int s) { return spikes(s, from, to, kClick + 400); });
            assert(r.window && r.window->low == from && r.window->high == to && !r.window->own);
            assert(!r.window->openLow && !r.window->openHigh && r.window->reach == kClick + 400);
            most = std::max(most, r.tries);
        }
    }
    assert(most < 1500);

    // Nothing passes: no window, wherever the click of the player was.
    for (int from : {-20000, -3000, -1, 1, 2500, 15000, 29000}) {
        auto const r = search(-60000, 60000, [&](int s) { return spikes(s, from, from - 1, 0); });
        assert(!r.window);
    }

    // The click of the player passes already.
    {
        auto const r = search(-30000, 30000, [](int s) { return spikes(s, -700, 1300, kLived); });
        assert(r.window && r.window->own && r.window->low == -700 && r.window->high == 1300);
    }

    // The same thing kills on both sides, only at another place.
    {
        auto const r = search(-20000, 20000, [](int s) {
            if (s >= 4321 && s <= 4330) return FindTry{kLived, 0};
            return s < 4321 ? FindTry{kClick + 130 + ticksOf(s), 5} : FindTry{kClick + 80, 5};
        });
        assert(r.window && r.window->low == 4321 && r.window->high == 4330 && r.window->middle() == 4325);
    }

    // A ship: after the gap it hits other things, sooner or later. All of them passed the gap.
    {
        auto const r = search(-20000, 20000, [](int s) {
            if (s < -5100) return FindTry{kClick + 100, 7};
            if (s > -4900) return FindTry{kClick + 104, 8};
            return s < -5000 ? FindTry{kClick + 520, 9} : FindTry{kClick + 400, 10};
        });
        assert(r.window && r.window->low == -5100 && r.window->high == -4900);
    }

    // The click before it is close, and the window goes on up to it.
    {
        auto const r = search(-1500, 30000, [](int s) { return s < -900 ? FindTry{kLived, 0} : FindTry{kClick + 50, 1}; });
        assert(r.window && r.window->openLow && !r.window->openHigh && r.window->low == -1500 && r.window->high == -901);
    }

    // The click passes already: only the edges around it, in a few tries. (robot impossible, its press)
    {
        auto const r = search(-30000, 30000, [](int s) { return spikes(s, -77, 389, kLived); }, true);
        assert(r.window && r.window->own && r.window->low == -77 && r.window->high == 389);
        assert(r.tries < 150);
    }

    // It does not matter when the click is made.
    {
        auto const r = search(-5000, 5000, [](int) { return FindTry{kLived, 0}; });
        assert(r.window && r.window->own && r.window->openLow && r.window->openHigh);
    }

    // Every try ends somewhere else: it stops, and the window is still exact.
    {
        auto const r = search(-30000, 30000, [](int s) {
            if (s >= 7000 && s <= 7049) return FindTry{kLived, 0};
            auto const noise = static_cast<uint32_t>(s / 40) * 2654435761u;
            return FindTry{kClick + 40 + static_cast<int>(noise >> 26), 100 + (noise >> 20) % 64};
        });
        assert(r.tries <= 4000 && r.window && r.window->low == 7000 && r.window->high == 7049);
    }

    // The last release of a flight, searched for its press: a gap of a quarter of a frame far from the middle, in 80 tries.
    {
        WindowFinder finder;
        finder.begin(-4000, 4000, 1000, 2);
        int tries = 0;
        bool passed = false;
        while (!passed && tries < 80) {
            auto const at = finder.next();
            assert(at);
            ++tries;
            passed = *at >= 1240 && *at <= 1509;
            if (!passed) finder.report(*at < 1240 ? FindTry{620 + *at / 500, 8} : FindTry{660 - *at / 500, 9});
        }
        assert(passed);
    }

    std::cout << "window finder: ok, at most " << most << " tries for one click\n";
}
