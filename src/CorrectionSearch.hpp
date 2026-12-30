#pragma once
// A moved click that dies only after the next clicks: which of them are re-timed, and in which order.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tc {

// One re-timed click of a correction chain.
struct AdaptLevel {
    size_t index = 0;     // the re-timed click
    int baseShift = 0;    // shift the candidates are built from (correctionShift)
    int attempt = 1;      // candidate being tried
    int deathTick = 0;    // the run died here before this click was re-timed
    int correction = 0;   // shift of the current candidate
    int rejoin = 0;       // free flight: the shift that undoes the height change of the clicks before (steerShift)
    bool fixed = false;   // `correction` worked at another shift of the click and is taken as it is
};

using CorrectionChain = std::vector<AdaptLevel>;

// What the corrections of the current trial come from, in this order.
enum class CorrectionStage {
    Known,   // the ones that saved the click at another shift
    Fine,    // WindowFinder: the last release in ship, wave or swing, only for the anti-CBF check
    First,   // depth first, around the shift of the moved click
    Wide     // WideSearch
};

// How much is tried for one moved click.
struct CorrectionEffort {
    int first = 40;       // trials of the first search
    int depth = 3;        // clicks re-timed one after another
    int reach = 4;        // frames
    bool anyMove = false; // the whole reach even for a small move
    int wide = 0;         // trials of the wide search, 0: none
    int wideDepth = 5;
    int wideReach = 6;
    int parts = 1;        // down to 1/parts of a frame
};

// Goes on from the run that came furthest. The first search can use up its trials on the clicks after a bad correction.
class WideSearch {
public:
    void clear() {
        m_open.clear();
        m_seen.clear();
        m_last = 0;
    }

    // A chain whose last click can be re-timed, `attempt` one before its first candidate. `run` is the run that led there,
    // 0 if not known. Many corrections change nothing (a release in the air): the same run is followed once.
    void add(CorrectionChain chain, uint64_t run = 0) {
        if (chain.empty() || (run != 0 && !m_seen.insert(run).second)) return;
        m_open.push_back(std::move(chain));
    }

    // The chain to try now, with its next candidate; nullptr when none is left.
    CorrectionChain const* next() {
        if (m_open.empty()) return nullptr;
        auto const best = std::max_element(m_open.begin(), m_open.end(), [](auto const& a, auto const& b) {
            return a.back().deathTick < b.back().deathTick;
        });
        m_last = static_cast<size_t>(best - m_open.begin());
        ++best->back().attempt;
        return &*best;
    }

    // The chain of the last next() has no candidates left.
    void drop() {
        if (m_last < m_open.size()) m_open.erase(m_open.begin() + static_cast<std::ptrdiff_t>(m_last));
    }

private:
    std::vector<CorrectionChain> m_open;
    std::unordered_set<uint64_t> m_seen;
    size_t m_last = 0;
};

// Keeps the corrections that saved a click, newest first: they often work at its next shift too.
inline void keepCorrections(std::vector<CorrectionChain>& known, CorrectionChain chain, int noDeath) {
    for (auto& level : chain) level = {level.index, 0, 0, noDeath, level.correction, 0, true};
    std::erase_if(known, [&](CorrectionChain const& other) {
        return std::equal(chain.begin(), chain.end(), other.begin(), other.end(), [](AdaptLevel const& a, AdaptLevel const& b) {
            return a.index == b.index && a.correction == b.correction;
        });
    });
    known.insert(known.begin(), std::move(chain));
    if (known.size() > 6) known.resize(6);
}

} // namespace tc
