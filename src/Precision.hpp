#pragma once
// L*, the precision metric of NaN GD's NaNDL list (nandl.pages.dev, Formula): the base model, and with nerves,
// fatigue and clicks per second.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace tc::precision {

inline constexpr double kTargetSeconds = 86400.0;
// NaN GD's nerve constant: later clicks are harder by exp(-k t). "w/ Nerves" in the videos.
inline constexpr double kNerve = 0.0016520833717346;
// Fatigue: every input makes the next ones harder. CPS: faster than 2 clicks per second is harder, slower easier.
inline constexpr double kFatigue = 0.0002727763242154;
inline constexpr double kCps = 0.2784421686721826;

struct TimedWindow {
    double time = 0.0;     // seconds from the level start
    double window = 0.0;   // seconds
    int key = 0;           // what made the click (see InputEvent::key)
    int number = 0;        // which input of the run, from 1; easy ones that are left out count too
};

struct Parameters {
    double respawn = 0.0;              // seconds every attempt costs on top
    double target = kTargetSeconds;    // seconds the level is beaten in
    double nerve = kNerve;
    double fatigue = kFatigue;
    double cps = kCps;
};

// Which of the three make the clicks harder.
struct Model {
    bool nerve = false;
    bool fatigue = false;
    bool cps = false;
};

// The inputs as the model sees them: the respawn is part of every time, the multipliers are part of the windows.
inline std::vector<TimedWindow> modelInputs(std::vector<TimedWindow> inputs, Parameters const& p, Model model = {}) {
    double lastTime = 0.0;
    int lastNumber = 0;
    for (auto& input : inputs) {
        input.time += p.respawn;
        double factor = 1.0;
        if (model.nerve) factor *= std::exp(-p.nerve * input.time);
        if (model.fatigue) factor *= std::exp(-p.fatigue * input.number);
        if (model.cps) {
            int const steps = input.number - lastNumber;
            double gap = steps > 0 ? (input.time - lastTime) / steps : 1.0;
            if (gap <= 0.0) gap = 1.0;   // two inputs at once
            factor *= std::pow(4.0 / std::max(1.0, 2.0 / gap), p.cps);
        }
        input.window *= factor;
        lastTime = input.time;
        lastNumber = input.number;
    }
    return inputs;
}

// Expected time to beat the first n inputs at precision L (seconds).
inline double expectedCompletion(std::vector<TimedWindow> const& inputs, size_t n, double L) {
    if (n == 0 || L <= 0.0) return 1e300;
    double reach = 1.0;
    double failTime = 0.0;
    constexpr double kScale = 0.5 * 0.7071067811865475;
    for (size_t j = 0; j < n; ++j) {
        double const x = inputs[j].window * kScale * L;
        if (x > 6.0) continue;   // passes practically always
        double const q = std::erfc(x);
        double const p = std::max(1.0 - q, 1e-15);
        failTime += inputs[j].time * reach * q;
        reach *= p;
        if (reach < 1e-250) return 1e300;
    }
    double const tn = inputs[n - 1].time;
    return (tn * reach + failTime) / reach;
}

// The precision needed to beat the first n inputs within `target` seconds, at least `lo`.
inline double solveLStar(std::vector<TimedWindow> const& inputs, size_t n, double target, double lo = 1e-3) {
    // Not even a perfect player is faster than the level.
    if (n == 0 || inputs[n - 1].time >= target || expectedCompletion(inputs, n, lo) <= target) return lo;
    double hi = std::max(lo * 2.0, 1.0);
    for (int guard = 0; guard < 200 && expectedCompletion(inputs, n, hi) > target; ++guard) {
        lo = hi;
        hi *= 2.0;
    }
    for (int iter = 0; iter < 60 && (hi - lo) > 1e-6 * hi; ++iter) {
        double const mid = 0.5 * (lo + hi);
        if (expectedCompletion(inputs, n, mid) > target) lo = mid;
        else hi = mid;
    }
    return hi;
}

// L* after every input: result[i] is the precision needed to beat inputs 0..i within `target` seconds.
inline std::vector<double> prefixLStar(std::vector<TimedWindow> const& inputs, double target = kTargetSeconds) {
    std::vector<double> result(inputs.size(), 0.0);
    double previous = 1e-3;
    for (size_t i = 0; i < inputs.size(); ++i) result[i] = previous = solveLStar(inputs, i + 1, target, previous);
    return result;
}

// L* of the whole run, 0 without inputs.
inline double totalLStar(std::vector<TimedWindow> const& inputs, Parameters const& p, Model model = {}) {
    return inputs.empty() ? 0.0 : solveLStar(modelInputs(inputs, p, model), inputs.size(), p.target);
}

// Linked L*: the same model, but the timing error carries over to the next clicks (rushing or dragging lasts),
// fading as exp(-dt / kLinkSeconds). Each click alone is as precise as in L*, so close clicks are easier together.
// Every key keeps its own error: in an alternate spam each hand is linked only to itself.
inline constexpr double kLinkSeconds = 0.25;

namespace detail {

inline constexpr double kRange = 6.0;   // sigmas covered
inline constexpr int kCells = 97;
inline constexpr double kCell = 2.0 * kRange / kCells;

inline double cellX(int k) { return -kRange + (k + 0.5) * kCell; }

inline double normalCdf(double x) { return 0.5 * std::erfc(-x * 0.7071067811865475); }

using Cells = std::array<double, kCells>;

inline Cells const& stationary() {
    static Cells const cells = [] {
        Cells c{};
        for (int k = 0; k < kCells; ++k) c[k] = normalCdf(cellX(k) + 0.5 * kCell) - normalCdf(cellX(k) - 0.5 * kCell);
        return c;
    }();
    return cells;
}

// Moves the error forward in time: x -> rho x + N(0, 1 - rho^2).
inline void drift(Cells& mass, double rho) {
    double total = 0.0;
    for (double m : mass) total += m;
    if (rho < 1e-6) {
        for (int k = 0; k < kCells; ++k) mass[k] = stationary()[k] * total;
        return;
    }
    double const sd = std::sqrt(1.0 - rho * rho);
    Cells next{};
    std::array<double, kCells> weight{};
    for (int l = 0; l < kCells; ++l) {
        if (mass[l] <= 0.0) continue;
        double const mu = rho * cellX(l);
        double const pos = (mu + kRange) / kCell - 0.5;
        int const centre = std::clamp(static_cast<int>(std::lround(pos)), 0, kCells - 1);
        if (sd < kCell) {
            int const k = std::clamp(static_cast<int>(std::floor(pos)), 0, kCells - 2);
            double const f = std::clamp(pos - k, 0.0, 1.0);
            next[k] += mass[l] * (1.0 - f);
            next[k + 1] += mass[l] * f;
            continue;
        }
        // exp(-(x - mu)^2 / 2sd^2) walked out from the centre with running ratios
        double const a = kCell / (sd * sd);
        double const d0 = cellX(centre) - mu;
        double const g0 = std::exp(-0.5 * d0 * d0 / (sd * sd));
        double const step = std::exp(-a * kCell);
        double sum = g0;
        weight[centre] = g0;
        int hi = centre, lo = centre;
        for (double g = g0, r = std::exp(-a * d0 - 0.5 * a * kCell); hi + 1 < kCells && g > 1e-16; r *= step) {
            g *= r;
            weight[++hi] = g;
            sum += g;
        }
        for (double g = g0, r = std::exp(a * d0 - 0.5 * a * kCell); lo > 0 && g > 1e-16; r *= step) {
            g *= r;
            weight[--lo] = g;
            sum += g;
        }
        double const scale = mass[l] / sum;
        for (int k = lo; k <= hi; ++k) next[k] += weight[k] * scale;
    }
    mass = next;
}

// Expected time to beat inputs 0..i at precision L, for every i.
inline void linkedCompletion(std::vector<TimedWindow> const& inputs, double L, double tau, std::vector<double>& out) {
    out.assign(inputs.size(), 1e300);
    struct Chain {
        int key;
        Cells mass;
        double reach;
        double last = -1.0;
    };
    std::vector<Chain> chains;
    double start = 0.0;
    for (double m : stationary()) start += m;
    double reach = 1.0;
    double failTime = 0.0;
    for (size_t i = 0; i < inputs.size(); ++i) {
        double const t = inputs[i].time;
        double const c = 0.5 * inputs[i].window * L;
        if (c < kRange) {
            auto chain = std::find_if(chains.begin(), chains.end(), [&](Chain const& h) { return h.key == inputs[i].key; });
            if (chain == chains.end()) chain = chains.insert(chains.end(), {inputs[i].key, stationary(), start});
            if (chain->last >= 0.0) drift(chain->mass, std::exp(-std::max(t - chain->last, 0.0) / tau));
            chain->last = t;
            double kept = 0.0;
            for (int k = 0; k < kCells; ++k) {
                double const x = cellX(k);
                double const inside = std::min(x + 0.5 * kCell, c) - std::max(x - 0.5 * kCell, -c);
                chain->mass[k] *= std::clamp(inside / kCell, 0.0, 1.0);
                kept += chain->mass[k];
            }
            chain->reach = kept;
            double const before = reach;
            reach = 1.0;
            for (auto const& h : chains) reach *= h.reach;
            failTime += t * (before - reach);
            if (reach < 1e-250) return;
        }
        out[i] = t + failTime / reach;
    }
}

} // namespace detail

// Linked L* after every input, next to `independent` (prefixLStar of the same inputs).
inline std::vector<double> prefixLinkedLStar(std::vector<TimedWindow> const& inputs, std::vector<double> const& independent,
                                             double tau = kLinkSeconds, double target = kTargetSeconds) {
    size_t const n = inputs.size();
    std::vector<double> result(n, 0.0);
    if (n == 0 || independent.size() != n || independent.back() <= 0.0) return result;

    // A ladder of precisions below the top, each solved for every prefix at once.
    constexpr double kStep = 1.1;
    constexpr int kSteps = 42;   // down to 1/50 of the top
    std::vector<double> times;
    double top = independent.back() * 1.02;
    for (int guard = 0; guard < 20; ++guard) {
        detail::linkedCompletion(inputs, top, tau, times);
        if (times.back() <= target) break;
        top *= 1.25;
    }
    std::vector<std::vector<double>> ladder(kSteps);
    std::vector<double> precision(kSteps);
    for (int k = 0; k < kSteps; ++k) {
        precision[k] = top / std::pow(kStep, kSteps - 1 - k);
        if (k == kSteps - 1) ladder[k] = times;
        else detail::linkedCompletion(inputs, precision[k], tau, ladder[k]);
    }

    double const logTarget = std::log(target);
    for (size_t i = 0; i < n; ++i) {
        int k = 0;
        while (k < kSteps && ladder[k][i] > target) ++k;
        double value;
        if (k == 0) value = std::min(independent[i], precision[0]);   // the easy start, below the ladder
        else if (k == kSteps) value = top;
        else if (ladder[k - 1][i] >= 1e299) value = precision[k];
        else {
            double const above = std::log(ladder[k - 1][i]), below = std::log(ladder[k][i]);
            double const f = above > below ? (above - logTarget) / (above - below) : 1.0;
            value = precision[k - 1] * std::pow(kStep, std::clamp(f, 0.0, 1.0));
        }
        result[i] = i > 0 ? std::max(value, result[i - 1]) : value;
    }
    return result;
}

} // namespace tc::precision
