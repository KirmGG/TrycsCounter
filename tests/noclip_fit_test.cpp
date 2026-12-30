// Moving the clicks of a noclip run: made-up levels where it is known when each click passes.
#include "../src/NoclipFit.hpp"

#include <cassert>
#include <functional>
#include <iostream>
#include <random>

using namespace tc;

namespace {

struct Event {
    int tick = 0;
    double frac = 0.0;
    bool cbf = false;
    bool betweenSteps = false;
    bool down = true;
    int button = 1;
    bool player1 = true;
};

using Events = std::vector<Event>;
using Game = std::function<FindTry(Events const&)>;   // killer 0: it lived

constexpr int kEnd = 100000;

double at(Events const& events, size_t i) { return runedit::stepOf(events[i]); }

Event input(double frame, bool down) {
    Event e;
    runedit::setStep(e, frame);
    e.down = down;
    return e;
}

struct Result {
    bool passed = false;
    RunFit<Event> fit;
    int tries = 0;
};

Result run(Events events, Game const& game, bool whole = false) {
    Result r;
    r.fit.begin(std::move(events), whole);
    for (int round = 0; round < 300; ++round) {
        auto const end = game(r.fit.events());
        if (end.killer == 0) {
            r.passed = true;
            return r;
        }
        r.fit.failed(end.reach, kEnd);
        while (auto const move = r.fit.next()) {
            auto trial = r.fit.events();
            applyMove(trial, *move);
            std::stable_sort(trial.begin(), trial.end(), [](Event const& a, Event const& b) { return runedit::stepOf(a) < runedit::stepOf(b); });
            auto got = game(trial);
            int const goal = r.fit.goal(kEnd);
            if (got.killer == 0 || got.reach >= goal) got = {goal, 0};
            r.fit.report(got);
            ++r.tries;
        }
        if (!r.fit.settle()) return r;
    }
    assert(false);
    return r;
}

} // namespace

int main() {
    // Jumps over spikes: each press has its own window, the releases do not matter.
    struct Jump { double from, to; };
    auto const jumps = [](std::vector<Jump> windows) {
        return [windows](Events const& events) {
            for (size_t i = 0; i < windows.size(); ++i) {
                double const press = at(events, 2 * i);
                int const spike = static_cast<int>(windows[i].to * 2) + 40;
                if (press > windows[i].to) return FindTry{spike, 1 + i * 2};
                if (press < windows[i].from) return FindTry{spike + 60 + static_cast<int>((press - windows[i].from) * 2), 2 + i * 2};
            }
            return FindTry{kEnd, 0};
        };
    };

    // The second and the fourth click are off, one of them by a lot. The others stay as they are.
    {
        Events const played{input(100.2, true), input(110, false), input(203.4, true), input(215, false), input(300.5, true),
            input(310, false), input(381, true), input(390, false)};
        auto const r = run(played, jumps({{99, 101}, {200, 202}, {300, 301}, {400, 400.05}}));
        assert(r.passed && r.fit.places() == 2);
        auto const& e = r.fit.events();
        assert(at(e, 0) == at(played, 0) && at(e, 4) == at(played, 4));
        assert(std::abs(at(e, 2) - 201) < 0.01 && std::abs(at(e, 6) - 400.025) < 0.002);
        assert(std::abs(r.fit.longest() - 19.025) < 0.002);
        assert(r.fit.changedFrom() == 402);
        assert(r.tries < 4000);
    }

    // Clicked too late: the icon is in the wall before the click, by a little or by a lot.
    {
        auto const wall = [](Events const& events) {
            double const press = at(events, 0);
            if (press > 199.05) return FindTry{398, 1};
            if (press < 199) return FindTry{402, 2};   // almost at the same moment, on something else
            return FindTry{kEnd, 0};
        };
        for (double late : {0.3, 1.2, 15.4}) {
            auto const r = run({input(199.05 + late, true), input(236, false)}, wall);
            assert(r.passed && r.fit.places() == 1 && std::abs(at(r.fit.events(), 0) - 199.025) < 0.01);
            assert(std::abs(at(r.fit.events(), 1) - (235.975 - late)) < 0.01);   // the hold stays
        }
    }

    // Any width, down to 0.005 of a frame, off by up to 5 frames.
    {
        std::mt19937 random(3);
        for (int n = 0; n < 200; ++n) {
            double const width = std::pow(10.0, std::uniform_real_distribution<double>(-2.3, 0.7)(random));
            double const from = std::uniform_real_distribution<double>(195, 205)(random);
            auto const r = run({input(200, true), input(212, false)}, jumps({{from, from + width}}));
            assert(r.passed);
        }
    }

    // Played without Click Between Frames: whole frames only, and a window without one cannot be passed.
    {
        auto const r = run({input(205, true), input(212, false)}, jumps({{200.4, 202.9}}), true);
        assert(r.passed && (at(r.fit.events(), 0) == 201 || at(r.fit.events(), 0) == 202) && !r.fit.events()[0].cbf);
        auto const none = run({input(205, true), input(212, false)}, jumps({{200.4, 200.9}}), true);
        assert(!none.passed && none.fit.hazard() == static_cast<int>(200.9 * 2) + 40 && none.fit.places() == 0);
        assert(at(none.fit.events(), 0) == 205);
    }

    // A flight: the press has to be in a wide window, but the gap after it takes only a press in its first part, together
    // with the right hold. The middle of the window is no way through.
    {
        auto const flight = [](Events const& events) {
            double const press = at(events, 0);
            double const release = at(events, 1);
            if (press < 100) return FindTry{260 + static_cast<int>(press - 100), 1};
            if (press > 104) return FindTry{262 - static_cast<int>(press - 104), 2};
            double const height = (release - press) - 80 - (press - 100) * 3;
            if (press > 101.5) return FindTry{420, 5};
            if (height < -0.1) return FindTry{420 + static_cast<int>(height), 3};
            if (height > 0.1) return FindTry{421 - static_cast<int>(height), 4};
            return FindTry{kEnd, 0};
        };
        auto const r = run({input(107, true), input(180, false)}, flight);
        assert(r.passed);
    }

    // Nothing gets past the second one: the first click stays in the middle of its window.
    {
        auto const wall = [&](Events const& events) {
            auto const end = jumps({{200, 202}})(events);
            return end.killer != 0 ? end : FindTry{900, 9};
        };
        auto const r = run({input(204, true), input(212, false)}, wall);
        assert(!r.passed && r.fit.hazard() == 900 && r.fit.places() == 1 && std::abs(at(r.fit.events(), 0) - 201) < 0.01);
    }

    // Moves stay between the inputs around them.
    {
        Events const events{input(100, true), input(104, false), input(106, true), input(400, false)};
        for (auto const& o : fitOptions(events, 300)) {
            for (int by : {o.low, o.high}) {
                auto moved = events;
                applyMove(moved, {o.click, o.release, by});
                for (size_t i = 1; i < moved.size(); ++i) assert(at(moved, i - 1) < at(moved, i));
            }
        }
        assert(fitOptions(events, 300).size() == 4);
        // The hazard comes before the clicks: the first one can still be made earlier, if it is not too far.
        auto const late = fitOptions(events, 150);
        assert(late.size() == 1 && late[0].click == 0 && late[0].release == 1 && late[0].high == 0);
        assert(fitOptions(events, 130).empty());
    }

    std::cout << "noclip fit: ok\n";
}
