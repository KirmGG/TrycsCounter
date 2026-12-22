#pragma once
// The path of a recorded attempt as bytes: the file next to a kept or saved run.

#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>
#include <vector>

namespace tc {

namespace tracefile {

// Another number when what is written, or the meaning of the flags, changes: old files are left out then.
inline constexpr std::string_view kMagic = "TCP1";
// A longer trace than any level has: a broken file must not take all memory.
inline constexpr int kMaxTick = 4'000'000;

template <class T>
void put(std::vector<uint8_t>& out, T value) {
    auto const at = out.size();
    out.resize(at + sizeof(T));
    std::memcpy(out.data() + at, &value, sizeof(T));
}

struct Reader {
    std::vector<uint8_t> const& in;
    size_t at = 0;
    bool ok = true;

    template <class T>
    void get(T& value) {
        if (!ok || in.size() - at < sizeof(T)) {
            ok = false;
            return;
        }
        std::memcpy(&value, in.data() + at, sizeof(T));
        at += sizeof(T);
    }
};

enum : uint8_t { kDual = 1, kPositionsOnly = 2, kTick = 4 };
enum : uint8_t { kX = 1, kY = 2, kVelocity = 4, kRotation = 8, kLook = 16 };

// Only what changed since the state before is written.
template <class Player>
void putPlayer(std::vector<uint8_t>& out, Player const& p, Player& last) {
    uint8_t mask = 0;
    if (p.x != last.x) mask |= kX;
    if (p.y != last.y) mask |= kY;
    if (p.yVel != last.yVel) mask |= kVelocity;
    if (p.rotation != last.rotation) mask |= kRotation;
    if (p.size != last.size || p.speed != last.speed || p.flags != last.flags) mask |= kLook;
    put(out, mask);
    if (mask & kX) put(out, p.x);
    if (mask & kY) put(out, p.y);
    if (mask & kVelocity) put(out, p.yVel);
    if (mask & kRotation) put(out, p.rotation);
    if (mask & kLook) {
        put(out, p.size);
        put(out, p.speed);
        put(out, static_cast<uint32_t>(p.flags));
    }
    last = p;
}

template <class Player>
void getPlayer(Reader& in, Player& last) {
    uint8_t mask = 0;
    in.get(mask);
    if (mask & kX) in.get(last.x);
    if (mask & kY) in.get(last.y);
    if (mask & kVelocity) in.get(last.yVel);
    if (mask & kRotation) in.get(last.rotation);
    if (mask & kLook) {
        uint32_t flags = 0;
        in.get(last.size);
        in.get(last.speed);
        in.get(flags);
        last.flags = flags;
    }
}

} // namespace tracefile

template <class State>
std::vector<uint8_t> traceToBytes(std::vector<State> const& trace) {
    using namespace tracefile;
    std::vector<uint8_t> out(kMagic.begin(), kMagic.end());
    State last{};
    int lastTick = 0;
    for (size_t t = 0; t < trace.size() && t < static_cast<size_t>(kMaxTick); ++t) {
        auto const& state = trace[t];
        if (!state.valid) continue;
        int const tick = static_cast<int>(t);
        // A physics step is two raw ticks.
        bool const jump = tick != lastTick + 2;
        put(out, static_cast<uint8_t>((state.dual ? kDual : 0) | (state.positionsOnly ? kPositionsOnly : 0) | (jump ? kTick : 0)));
        if (jump) put(out, static_cast<int32_t>(tick));
        putPlayer(out, state.p1, last.p1);
        if (state.dual) putPlayer(out, state.p2, last.p2);
        lastTick = tick;
    }
    return out;
}

// Empty when the bytes are not a whole trace.
template <class State>
std::vector<State> traceFromBytes(std::vector<uint8_t> const& bytes) {
    using namespace tracefile;
    if (bytes.size() < kMagic.size() || std::memcmp(bytes.data(), kMagic.data(), kMagic.size()) != 0) return {};
    Reader in{bytes, kMagic.size()};
    std::vector<State> trace;
    State last{};
    int32_t tick = 0;
    while (in.ok && in.at < bytes.size()) {
        uint8_t head = 0;
        in.get(head);
        if (head & kTick) in.get(tick);
        else tick += 2;
        getPlayer(in, last.p1);
        if (head & kDual) getPlayer(in, last.p2);
        if (!in.ok || tick < 0 || tick >= kMaxTick || static_cast<size_t>(tick) < trace.size()) return {};
        trace.resize(static_cast<size_t>(tick) + 1);
        auto& state = trace.back();
        state.p1 = last.p1;
        if (head & kDual) state.p2 = last.p2;
        state.dual = head & kDual;
        state.positionsOnly = head & kPositionsOnly;
        state.valid = true;
    }
    return trace;
}

} // namespace tc
