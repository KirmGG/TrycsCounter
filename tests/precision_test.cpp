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
        assert(totalLStar(run, Parameters{}, {.nerve = true}) > prefixLStar(run).back());
        assert(std::abs(totalLStar(run, Parameters{}) - prefixLStar(run).back()) < 1e-3);
        // A hidden last click only adds time.
        auto longer = run;
        longer.push_back({200.0, 1e9});
        double const plain = prefixLStar(longer).back();
        double const linked = prefixLinkedLStar(longer, prefixLStar(longer)).back();
        assert(plain > prefixLStar(run).back() && std::isfinite(linked) && linked > 0.0);
    }

    // Every model against the formulas written out the slow way: at the solved precision the run takes the target time.
    {
        std::vector<TimedWindow> run;
        double time = 0.4;
        for (int i = 1; i <= 250; ++i) {
            time += i % 7 == 0 ? 0.0 : 0.06 + 0.11 * (i % 5);   // two inputs at once now and then
            if (i % 9 == 0) continue;                           // an easy input: left out, but it counts as one
            run.push_back({time, (0.35 + 0.9 * (i % 6)) / 240.0, 0, i});
        }
        for (int mask = 0; mask < 8; ++mask) {
            for (double respawn : {0.0, 1.3}) {
                Parameters p;
                p.respawn = respawn;
                p.target = respawn > 0.0 ? 7200.0 : 86400.0;
                Model const model{(mask & 1) != 0, (mask & 2) != 0, (mask & 4) != 0};
                double const L = totalLStar(run, p, model);
                double reach = 1.0, attempt = 0.0, lastTime = 0.0;
                int lastNumber = 0;
                for (auto const& input : run) {
                    double const t = respawn + input.time;
                    double sigma = 0.5 * input.window * L;
                    if (model.nerve) sigma *= std::exp(-0.0016520833717346 * t);
                    if (model.fatigue) sigma *= std::exp(-0.0002727763242154 * input.number);
                    double dt = (t - lastTime) / (input.number - lastNumber);
                    if (dt == 0.0) dt = 1.0;
                    if (model.cps) sigma *= 1.0 / (std::pow(0.25, 0.2784421686721826) *
                        std::max(1.0, std::pow(2.0 / dt, 0.2784421686721826)));
                    double const pass = std::erf(sigma / std::sqrt(2.0));
                    attempt += t * reach * (1.0 - pass);
                    reach *= pass;
                    lastTime = t;
                    lastNumber = input.number;
                }
                attempt += lastTime * reach;
                assert(std::abs(attempt / reach - p.target) / p.target < 1e-3);
            }
        }
        // A target shorter than the level has no answer and does not hang.
        Parameters impossible;
        impossible.target = 1.0;
        assert(std::isfinite(totalLStar(run, impossible)));
        assert(totalLStar({}, Parameters{}) == 0.0);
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
