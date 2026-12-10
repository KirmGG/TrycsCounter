#include "../src/Precision.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <iostream>

int main() {
    using namespace tc::precision;

    // One 1.48-frame click (6.17 ms) one second into the level: very easy to
    // beat within a day, L* is tiny (NaN GD's HUD shows 0.00).
    {
        std::vector<TimedWindow> one = {{1.0, 1.48 / 240.0}};
        auto const l = prefixLStar(one);
        assert(l.size() == 1);
        assert(l[0] < 0.01);
    }

    // More and harder clicks need more precision; values never go down.
    {
        std::vector<TimedWindow> run;
        for (int i = 0; i < 300; ++i) run.push_back({1.0 + i * 0.25, (1.0 + (i % 5)) / 240.0});
        auto const l = prefixLStar(run);
        for (size_t i = 1; i < l.size(); ++i) assert(l[i] >= l[i - 1] - 1e-9);
        assert(l.back() > 50.0);
        // The solution hits the 24 hour target.
        double const t = expectedCompletion(run, run.size(), l.back());
        assert(std::abs(t - kTargetSeconds) / kTargetSeconds < 1e-3);
    }

    // Nerves make later clicks harder: more precision for the same run.
    {
        std::vector<TimedWindow> run;
        for (int i = 0; i < 100; ++i) run.push_back({10.0 + i * 1.0, 3.0 / 240.0});
        assert(prefixLStar(run, kTargetSeconds, kNerve).back() > prefixLStar(run).back());
        // A hidden last click only adds time.
        auto longer = run;
        longer.push_back({200.0, 1e9});
        double const plain = prefixLStar(longer).back();
        double const linked = prefixLinkedLStar(longer, prefixLStar(longer)).back();
        assert(plain > prefixLStar(run).back() && std::isfinite(linked) && linked > 0.0);
    }

    // Linked L*: without a link it is L*, with one a spam is easier, far apart clicks change little.
    {
        std::vector<TimedWindow> spam;
        for (int i = 0; i < 400; ++i) spam.push_back({1.0 + i * 0.08, 1.5 / 240.0});
        auto const plain = prefixLStar(spam);
        auto const unlinked = prefixLinkedLStar(spam, plain, 1e-9);
        assert(std::abs(unlinked.back() - plain.back()) / plain.back() < 0.01);
        auto const linked = prefixLinkedLStar(spam, plain);
        for (size_t i = 1; i < linked.size(); ++i) assert(linked[i] >= linked[i - 1]);
        assert(linked.back() < plain.back() * 0.95);

        // Two keys in turn: each hand is linked only to itself, so it sits between the two.
        auto alternate = spam;
        for (size_t i = 0; i < alternate.size(); ++i) alternate[i].key = i % 2 ? 1 : 2;
        auto const alternateLinked = prefixLinkedLStar(alternate, plain);
        assert(alternateLinked.back() > linked.back() && alternateLinked.back() < plain.back());
        std::cout << "alternate linked " << alternateLinked.back() << "\n";

        std::vector<TimedWindow> sparse;
        for (int i = 0; i < 200; ++i) sparse.push_back({1.0 + i * 3.0, (1.0 + (i % 4)) / 240.0});
        auto const sparsePlain = prefixLStar(sparse);
        auto const sparseLinked = prefixLinkedLStar(sparse, sparsePlain);
        assert(std::abs(sparseLinked.back() - sparsePlain.back()) / sparsePlain.back() < 0.01);
        std::cout << "L* spam " << plain.back() << " linked " << linked.back() << ", sparse " << sparsePlain.back()
                  << " linked " << sparseLinked.back() << "\n";
    }

    // A long level stays quick enough for a background thread.
    {
        std::vector<TimedWindow> run;
        for (int i = 0; i < 4000; ++i) run.push_back({1.0 + i * 0.1, (1.0 + (i % 7)) / 240.0});
        auto const started = std::chrono::steady_clock::now();
        auto const linked = prefixLinkedLStar(run, prefixLStar(run));
        auto const ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
        std::cout << "4000 clicks: " << ms.count() << " ms, linked " << linked.back() << "\n";
    }

    std::cout << "Precision tests passed\n";
}
