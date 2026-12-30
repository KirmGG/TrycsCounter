#pragma once
// Trials of a count that were already run: the same clicks give the same run, so it is not simulated again.

#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace tc {

// How a trial ended: died, was still alive at `tick`, or was back on the path at `tick`.
struct RunOutcome {
    enum class End { Died, Lived, Rejoined };
    End end = End::Lived;
    int tick = 0;
    bool player2 = false;   // who died
    uint64_t path = 0;      // the way there (Session::trialPath)
    uintptr_t killer = 0;   // what it died on
};

class KnownRuns {
public:
    // What sets a trial apart from the recorded run.
    using Key = std::vector<int>;

    void clear() { m_runs.clear(); }
    size_t size() const { return m_runs.size(); }

    // `strict`: only an exact return onto the path ended the run early.
    void note(Key const& key, bool strict, RunOutcome outcome) {
        auto& known = m_runs[key][strict ? 1 : 0];
        // Alive at some tick says less than how the run really ended.
        if (known && known->end != RunOutcome::End::Lived && outcome.end == RunOutcome::End::Lived) return;
        known = outcome;
    }

    // How this trial ends when it is checked up to `endTick`; empty: it has to run.
    std::optional<RunOutcome> find(Key const& key, bool strict, int endTick) const {
        auto const it = m_runs.find(key);
        if (it == m_runs.end()) return std::nullopt;
        if (auto const known = until(it->second[strict ? 1 : 0], endTick)) return known;
        // A run that never came near the path did not come back onto it exactly either.
        auto const& loose = it->second[0];
        if (strict && loose && loose->end != RunOutcome::End::Rejoined) return until(loose, endTick);
        return std::nullopt;
    }

private:
    // Too close to the end of the check to say which comes first.
    static constexpr int kMargin = 2;

    static std::optional<RunOutcome> until(std::optional<RunOutcome> const& known, int endTick) {
        using End = RunOutcome::End;
        if (!known) return std::nullopt;
        if (known->end == End::Lived) return known->tick >= endTick ? known : std::nullopt;
        if (endTick > known->tick + kMargin) return known;
        if (endTick < known->tick - kMargin) return RunOutcome{End::Lived, endTick, false};
        return std::nullopt;
    }

    std::map<Key, std::array<std::optional<RunOutcome>, 2>> m_runs;
};

} // namespace tc
