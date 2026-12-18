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

int main() {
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
