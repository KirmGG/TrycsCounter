// Tests of the macro readers.
#include "../src/Macro.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <tuple>

using namespace tc::macro;

namespace {

std::vector<uint8_t> bytes(std::initializer_list<int> list) {
    std::vector<uint8_t> out;
    for (int b : list) out.push_back(static_cast<uint8_t>(b));
    return out;
}

void str(std::vector<uint8_t>& out, char const* text) {
    size_t const n = std::strlen(text);
    out.push_back(static_cast<uint8_t>(0xa0 | n));
    out.insert(out.end(), text, text + n);
}

// {"framerate": 240.0, "level": {"id": 5, "name": "x"}, "bot": {"name": "xdBot"},
//  "frameFixes": [1, 2], "inputs": [{"frame": 300, "btn": 1, "2p": false, "down": true},
//  {"frame": -1, "btn": 9, "down": false}, {"frame": 70000, "btn": 2, "2p": true, "down": false}]}
std::vector<uint8_t> sample() {
    std::vector<uint8_t> out = bytes({0x85});
    str(out, "framerate");
    for (int b : {0xcb, 0x40, 0x6e, 0, 0, 0, 0, 0, 0}) out.push_back(static_cast<uint8_t>(b));
    str(out, "level");
    out.push_back(0x82);
    str(out, "id");
    out.push_back(5);
    str(out, "name");
    str(out, "x");
    str(out, "bot");
    out.push_back(0x81);
    str(out, "name");
    str(out, "xdBot");
    str(out, "frameFixes");
    for (int b : {0x92, 1, 2}) out.push_back(static_cast<uint8_t>(b));
    str(out, "inputs");
    out.push_back(0x93);
    out.push_back(0x84);
    str(out, "frame");
    for (int b : {0xcd, 0x01, 0x2c}) out.push_back(static_cast<uint8_t>(b));
    str(out, "btn");
    out.push_back(1);
    str(out, "2p");
    out.push_back(0xc2);
    str(out, "down");
    out.push_back(0xc3);
    out.push_back(0x83);
    str(out, "frame");
    out.push_back(0xff);
    str(out, "btn");
    out.push_back(9);
    str(out, "down");
    out.push_back(0xc2);
    out.push_back(0x84);
    str(out, "frame");
    for (int b : {0xce, 0, 0x01, 0x11, 0x70}) out.push_back(static_cast<uint8_t>(b));
    str(out, "btn");
    out.push_back(2);
    str(out, "2p");
    out.push_back(0xc3);
    str(out, "down");
    out.push_back(0xc2);
    return out;
}

// Little-endian bytes of a value.
template <class T>
void put(std::vector<uint8_t>& out, T value) {
    uint8_t raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    out.insert(out.end(), raw, raw + sizeof(T));
}

// A 16-byte ReplayEngine input: frame, hold, button, player flag (C struct padding).
void reAction(std::vector<uint8_t>& out, uint32_t frame, bool hold, int32_t button, bool flag) {
    put(out, frame);
    put<uint8_t>(out, hold);
    out.insert(out.end(), 3, 0);
    put(out, button);
    put<uint8_t>(out, flag);
    out.insert(out.end(), 3, 0);
}

Node map(std::vector<std::pair<std::string, Node>> fields) {
    Node node;
    node.kind = Node::Kind::Map;
    node.fields = std::move(fields);
    return node;
}

Node num(double value) {
    Node node;
    node.kind = Node::Kind::Float;
    node.f = value;
    return node;
}

Node flag(bool value) {
    Node node;
    node.kind = Node::Kind::Bool;
    node.b = value;
    return node;
}

Node list(std::vector<Node> items) {
    Node node;
    node.kind = Node::Kind::Array;
    node.items = std::move(items);
    return node;
}

} // namespace

void text(std::vector<uint8_t>& out, std::string const& value) { out.insert(out.end(), value.begin(), value.end()); }

// An input as "frame, button, player 2, down".
std::string listed(Macro const& macro) {
    std::string out;
    for (auto const& i : macro.inputs)
        out += std::to_string(i.frame) + (i.player2 ? "b" : "a") + std::to_string(i.button) + (i.down ? "+" : "-") + " ";
    return out;
}

void silicate() {
    std::vector<uint8_t> two;
    text(two, "SILL");
    put<double>(two, 240.0);
    put<uint64_t>(two, 3);          // extra data
    text(two, "abc");
    put<uint64_t>(two, 4);          // inputs, groups
    put<uint64_t>(two, 2);
    for (uint64_t v : {1, 0, 2, 2, 2, 2}) put<uint64_t>(two, v);
    put<uint8_t>(two, 5 << 5 | 1 << 2 | 1);
    put<uint8_t>(two, 3 << 5 | 1 << 2);
    put<uint16_t>(two, 100 << 5 | 3 << 2 | 2 | 1);
    put<uint16_t>(two, 200 << 5 | 3 << 2 | 2);
    text(two, "EOM");
    auto const [macro, error] = readSlc2(two);
    assert(macro && error.empty() && macro->framerate == 240.0);
    assert(listed(*macro) == "5a1+ 8a1- 108b3+ 308b3- ");
    two.resize(two.size() - 6);
    assert(!readSlc2(two).first);

    std::vector<uint8_t> data;
    put<uint64_t>(data, 11);
    put<uint16_t>(data, 2 << 14 | 3 << 10);         // TPS 480, before the first input
    put<uint8_t>(data, 0);
    put<double>(data, 480.0);
    put<uint16_t>(data, 1 << 12 | 1 << 8);          // two inputs of two bytes
    put<uint16_t>(data, 300 << 4 | 1 << 2 | 1);
    put<uint16_t>(data, 20 << 4 | 1 << 2);
    put<uint16_t>(data, 1 << 14 | 1 << 8 | 1 << 3); // two inputs of one byte, twice
    put<uint8_t>(data, 4 << 4 | 2 << 2 | 1);
    put<uint8_t>(data, 5 << 4 | 2 << 2);
    put<uint16_t>(data, 0);                         // a press and release on one frame
    put<uint8_t>(data, 7 << 4 | 2 | 1);
    put<uint16_t>(data, 2 << 14 | 2 << 10);         // a death with its seed
    put<uint8_t>(data, 9);
    put<uint64_t>(data, 77);
    put<uint16_t>(data, 0);
    put<uint8_t>(data, 1 << 4 | 1 << 2 | 1);
    std::vector<uint8_t> three;
    text(three, "SLC3RPLY");
    put<uint16_t>(three, 64);
    put<double>(three, 240.0);
    three.resize(three.size() + 56);
    put<uint32_t>(three, 2);                        // a block to skip
    put<uint64_t>(three, 5);
    text(three, "hello");
    put<uint32_t>(three, 1);
    put<uint64_t>(three, data.size());
    three.insert(three.end(), data.begin(), data.end());
    three.push_back(0xcc);
    auto const [newer, newerError] = readSlc3(three);
    assert(newer && newerError.empty() && newer->framerate == 480.0);
    assert(listed(*newer) == "300a1+ 320a1- 324a2+ 329a2- 333a2+ 338a2- 345b1+ 345b1- 355a1+ ");
    three.resize(three.size() - 4);
    assert(!readSlc3(three).first);
}

// Writes CML the way its reader expects it: bytes, or bits for version 7.
struct CmlWriter {
    std::vector<uint8_t> out;
    int used = 0;
    void bits(uint64_t value, int count) {
        for (int i = count - 1; i >= 0; --i) {
            if (used % 8 == 0) out.push_back(0);
            out.back() |= static_cast<uint8_t>((value >> i & 1) << (7 - used % 8));
            ++used;
        }
    }
    void number(uint64_t value) {
        for (; value > 0x7f; value >>= 7) bits(0x80 | (value & 0x7f), 8);
        bits(value, 8);
    }
    void signedNumber(int64_t value) { number(value < 0 ? static_cast<uint64_t>(-value) * 2 - 1 : static_cast<uint64_t>(value) * 2); }
    void words(char const* value) {
        number(std::strlen(value));
        for (; *value; ++value) bits(static_cast<uint8_t>(*value), 8);
    }
    void real(float value, bool packed) {
        uint32_t raw;
        std::memcpy(&raw, &value, 4);
        if (packed) bits(raw, 32);
        else for (int i = 0; i < 4; ++i) bits(raw >> (8 * i) & 0xff, 8);
    }
    void header(bool packed) {
        words("me");
        words("a macro");
        for (float v : {1.f, 2.f, 3.f, 240.f}) real(v, packed);
        signedNumber(-3);
        signedNumber(4);
        bits(1, packed ? 1 : 8);
        signedNumber(900);
        words("bot");
        words("1");
        number(123456789);
        words("name");
    }
};

void cml() {
    auto same = [](std::vector<uint8_t> packed) { return packed; };
    CmlWriter old;
    for (int b : {0x43, 0x4d, 0x4c, 0, 3}) old.bits(static_cast<uint64_t>(b), 8);
    old.header(false);
    old.number(2);
    old.signedNumber(500);
    old.bits(1, 8);
    old.signedNumber(-20);
    old.bits(2, 8);
    auto const [macro, error] = readCml(old.out, same);
    assert(macro && error.empty() && macro->framerate == 240.0);
    assert(listed(*macro) == "480b1- 500a1+ ");

    CmlWriter body;
    body.header(true);
    body.number(4);
    body.bits(0, 1);
    body.signedNumber(100250000);
    body.bits(1, 8);
    body.bits(1, 1);               // one frame later
    body.bits(0, 8);
    body.bits(0, 1);
    body.signedNumber(1749999);    // 102.999999: a rounded whole frame
    body.bits(3, 8);
    body.bits(1, 1);
    body.bits(2, 8);
    std::vector<uint8_t> seven{0xd7, 0x8a, 0x3e, 0x91, 7, 0};
    seven.insert(seven.end(), body.out.begin(), body.out.end());
    auto const [newer, newerError] = readCml(seven, same);
    assert(newer && newerError.empty());
    assert(listed(*newer) == "100a1+ 101a1- 103b1+ 104b1- ");
    assert(std::abs(newer->inputs[0].frac - 0.25) < 1e-9 && newer->inputs[2].frac == 0.0);
    seven.resize(seven.size() - 3);
    assert(!readCml(seven, same).first);
}

int main() {
    silicate();
    cml();
    auto const node = decodeMsgpack(sample());
    assert(node);
    auto const [macro, error] = macroFromNode(*node);
    assert(macro && error.empty());
    assert(macro->framerate == 240.0);
    assert(macro->levelID == 5 && macro->levelName == "x");
    assert(macro->bot == "xdBot");
    // Fixes without positions are left out.
    assert(macro->fixes.empty());
    // The input with button 9 is not a GD button and is left out.
    assert(macro->inputs.size() == 2);
    assert(macro->inputs[0].frame == 300 && macro->inputs[0].button == 1 && !macro->inputs[0].player2 &&
        macro->inputs[0].down);
    assert(macro->inputs[1].frame == 70000 && macro->inputs[1].button == 2 && macro->inputs[1].player2 &&
        !macro->inputs[1].down);

    // Negative fixint and int16.
    assert(decodeMsgpack(bytes({0xff}))->i == -1);
    assert(decodeMsgpack(bytes({0xd1, 0xff, 0x38}))->i == -200);

    // Truncated data is rejected, not read past its end.
    auto cut = sample();
    cut.resize(cut.size() - 3);
    assert(!decodeMsgpack(cut));
    assert(!decodeMsgpack(bytes({0xdd, 0xff, 0xff, 0xff, 0xff})));

    // Not a macro.
    assert(!macroFromNode(*decodeMsgpack(bytes({0x05}))).first);
    assert(!macroFromNode(*decodeMsgpack(bytes({0x80}))).first);

    // GDR2: header, then P1 inputs (delta << 1 | down), then P2.
    {
        std::vector<uint8_t> g = bytes({'G', 'D', 'R', 2, 0, 1, 'a', 0, 0x43, 0, 0, 0, 0,
            0x40, 0x4d, 0x80, 0, 0, 0, 0, 0,      // framerate 59: taken as 240
            0, 0, 0, 0, 3, 'b', 'o', 't', 1, 5, 1, 'x', 0, 0,
            3, 2,                                  // 3 inputs, 2 of player 1
            0x83, 0x05,                            // P1: frame 321, press
            0x58,                                  // P1: frame 365, release
            0x81, 0x01});                          // P2: frame 64, press
        auto const [m, error] = readGdr2(g);
        assert(m && error.empty());
        assert(m->framerate == 240.0 && m->levelID == 5 && m->levelName == "x" && m->bot == "bot");
        assert(m->inputs.size() == 3);
        assert(m->inputs[0].frame == 64 && m->inputs[0].player2 && m->inputs[0].down);
        assert(m->inputs[1].frame == 321 && !m->inputs[1].player2 && m->inputs[1].down);
        assert(m->inputs[2].frame == 365 && !m->inputs[2].down);
        g.pop_back();
        assert(!readGdr2(g).first);
    }

    // zBot: delta 1/240, speed 1, then frame, '1' down, '1' player 1.
    {
        std::vector<uint8_t> z;
        put(z, 1.f / 240.f);
        put(z, 1.f);
        put<int32_t>(z, 100); z.push_back(0x31); z.push_back(0x31);
        put<int32_t>(z, 130); z.push_back(0x30); z.push_back(0x30);
        auto const [m, error] = readZbf(z);
        assert(m && m->framerate == 240.0 && m->inputs.size() == 2);
        assert(m->inputs[0].frame == 100 && m->inputs[0].down && !m->inputs[0].player2);
        assert(m->inputs[1].frame == 130 && !m->inputs[1].down && m->inputs[1].player2);
        z.pop_back();
        assert(!readZbf(z).first);
    }

    // Mega Hack binary: "HACK", fps at 12, count at 28, 32 bytes per input.
    {
        std::vector<uint8_t> h = bytes({'H', 'A', 'C', 'K'});
        h.resize(12, 0);
        put<uint32_t>(h, 240);
        h.resize(28, 0);
        put<uint32_t>(h, 2);
        for (auto [frame, down, p2] : {std::tuple{50u, 1, 0}, std::tuple{90u, 0, 1}}) {
            h.insert(h.end(), 2, 0);
            h.push_back(static_cast<uint8_t>(down));
            h.push_back(static_cast<uint8_t>(p2));
            put<uint32_t>(h, frame);
            h.insert(h.end(), 24, 0);
        }
        auto const [m, error] = readMhr(h);
        assert(m && m->framerate == 240.0 && m->inputs.size() == 2);
        assert(m->inputs[0].frame == 50 && m->inputs[0].down && !m->inputs[0].player2);
        assert(m->inputs[1].frame == 90 && !m->inputs[1].down && m->inputs[1].player2);
        h.resize(h.size() - 1);
        assert(!readMhr(h).first);
    }

    // ReplayEngine 2: "RE2", count, 16-byte inputs at 240.
    {
        std::vector<uint8_t> r = bytes({'R', 'E', '2'});
        put<uint32_t>(r, 2);
        reAction(r, 10, true, 1, false);
        reAction(r, 20, false, 3, true);
        auto const [m, error] = readReplayEngine(r);
        assert(m && m->framerate == 240.0 && m->inputs.size() == 2);
        assert(m->inputs[0].frame == 10 && m->inputs[0].down && m->inputs[0].button == 1 && !m->inputs[0].player2);
        assert(m->inputs[1].frame == 20 && !m->inputs[1].down && m->inputs[1].button == 3 && m->inputs[1].player2);
    }

    // ReplayEngine 3: fps, four counts, positions (32 bytes), P1 inputs, P2 inputs (their flag is not the player).
    {
        std::vector<uint8_t> r;
        put(r, 240.f);
        for (uint32_t n : {1u, 0u, 1u, 1u}) put(r, n);
        r.insert(r.end(), 32, 0);
        reAction(r, 30, true, 1, true);
        reAction(r, 40, true, 1, false);
        auto const [m, error] = readReplayEngine(r);
        assert(m && m->inputs.size() == 2);
        assert(m->inputs[0].frame == 30 && !m->inputs[0].player2);
        assert(m->inputs[1].frame == 40 && m->inputs[1].player2);
    }

    // ReplayEngine 1: fps, frame count, input count, positions, then old 8-byte inputs.
    {
        std::vector<uint8_t> r;
        put(r, 240.f);
        put<uint32_t>(r, 1);
        put<uint32_t>(r, 1);
        r.insert(r.end(), 32, 0);
        put<uint32_t>(r, 77);
        r.push_back(1);
        r.push_back(0);
        r.insert(r.end(), 2, 0);
        auto const [m, error] = readReplayEngine(r);
        assert(m && m->inputs.size() == 1 && m->inputs[0].frame == 77 && m->inputs[0].down && !m->inputs[0].player2);
    }

    // ReplayEngine 4: "RE4", fps, positions (25 bytes), then 14-byte inputs.
    {
        std::vector<uint8_t> r = bytes({'R', 'E', '4'});
        put(r, 240.f);
        put<uint64_t>(r, 1);
        r.insert(r.end(), 25, 0);
        put<uint64_t>(r, 1);
        put<uint64_t>(r, 500);
        r.push_back(1);
        put<int32_t>(r, 1);
        r.push_back(1);
        auto const [m, error] = readReplayEngine(r);
        assert(m && m->inputs.size() == 1 && m->inputs[0].frame == 500 && m->inputs[0].down && m->inputs[0].player2);
    }

    // Mega Hack JSON and TASBot JSON.
    {
        auto const mhr = map({{"meta", map({{"fps", num(240)}})},
            {"events", list({map({{"frame", num(5)}, {"down", flag(true)}}), map({{"frame", num(9)}, {"down", flag(false)},
                {"p2", flag(true)}}), map({{"frame", num(12)}})})}});
        auto const [m, error] = macroFromNode(mhr);
        assert(m && m->bot == "Mega Hack" && m->inputs.size() == 2 && m->inputs[1].player2 && !m->inputs[1].down);

        auto click = [](int p1, int p2) {
            return std::vector<std::pair<std::string, Node>>{{"player_1", map({{"click", num(p1)}})},
                {"player_2", map({{"click", num(p2)}})}};
        };
        auto event = [&](int frame, int p1, int p2) {
            auto fields = click(p1, p2);
            fields.push_back({"frame", num(frame)});
            return map(fields);
        };
        auto const tas = map({{"fps", num(60)}, {"macro", list({event(1, 1, 0), event(2, 1, 0), event(3, 2, 0)})}});
        auto const [t, terror] = macroFromNode(tas);
        // Two presses in a row: the release between them is put back.
        assert(t && t->bot == "TASBot" && t->framerate == 60.0 && t->inputs.size() == 4);
        assert(t->inputs[1].frame == 2 && !t->inputs[1].down && t->inputs[2].frame == 2 && t->inputs[2].down);
        assert(t->inputs[3].frame == 3 && !t->inputs[3].down);
    }

    std::puts("macro tests passed");
}
