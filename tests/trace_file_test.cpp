#include "../src/TraceFile.hpp"

#include <cassert>
#include <iostream>

namespace {

struct Player {
    float x = 0.f, y = 0.f;
    double yVel = 0.0;
    float rotation = 0.f, size = 1.f, speed = 0.f;
    unsigned flags = 0;
    bool operator==(Player const&) const = default;
};

struct State {
    Player p1, p2;
    bool dual = false, valid = false, positionsOnly = false;
    bool operator==(State const&) const = default;
};

} // namespace

int main() {
    std::vector<State> trace(4001);
    for (int t = 0; t <= 4000; t += 2) {
        if (t > 1000 && t < 1100) continue;   // a gap
        auto& s = trace[static_cast<size_t>(t)];
        s.valid = true;
        s.positionsOnly = t > 3900;
        s.p1 = {t * 0.52f, t % 7 ? 105.f : 105.f + t * 0.01f, t % 5 ? 0.0 : 1.0 / 3.0, t * 0.3f, t > 2000 ? 0.6f : 1.f, 0.9f,
            static_cast<unsigned>(t / 500)};
        s.dual = t > 1500 && t < 2500;
        if (s.dual) s.p2 = {t * 0.52f, 300.f - t * 0.1f, -2.5, 0.f, 1.f, 0.9f, 4u};
    }
    auto const bytes = tc::traceToBytes(trace);
    assert(tc::traceFromBytes<State>(bytes) == trace);

    // A cut or foreign file gives nothing, or only whole states.
    assert(tc::traceFromBytes<State>({}).empty());
    assert(tc::traceFromBytes<State>({1, 2, 3, 4, 5, 6}).empty());
    auto cut = bytes;
    cut.pop_back();
    assert(tc::traceFromBytes<State>(cut).empty());
    std::vector<uint8_t> huge(bytes.begin(), bytes.begin() + 4);
    tc::tracefile::put(huge, static_cast<uint8_t>(4));
    tc::tracefile::put(huge, static_cast<int32_t>(2'000'000'000));
    huge.push_back(0);
    assert(tc::traceFromBytes<State>(huge).empty());
    assert(tc::traceFromBytes<State>(tc::traceToBytes(std::vector<State>{})).empty());
    std::cout << "trace file: ok, " << bytes.size() << " bytes\n";
}
