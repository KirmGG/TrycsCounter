#pragma once
// Bot macros: GDR, GDR2, zBot, Mega Hack, ReplayEngine, TASBot, Silicate and CML. The layouts follow the readers of
// ZCB3, Silicate's slc library and, for CML, hyper-5's Frame Window Counter (MIT).

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tc::macro {

// A decoded value: what GDR needs of MessagePack and JSON.
struct Node {
    enum class Kind { Nil, Bool, Int, Float, Str, Array, Map, Other };
    Kind kind = Kind::Nil;
    bool b = false;
    int64_t i = 0;
    double f = 0.0;
    std::string s;
    std::vector<Node> items;
    std::vector<std::pair<std::string, Node>> fields;

    Node const* get(std::string const& key) const {
        for (auto const& [k, v] : fields) {
            if (k == key) return &v;
        }
        return nullptr;
    }
    std::optional<double> number() const {
        if (kind == Kind::Int) return static_cast<double>(i);
        if (kind == Kind::Float) return f;
        return std::nullopt;
    }
    bool truthy() const { return kind == Kind::Bool ? b : (kind == Kind::Int && i != 0); }
};

namespace detail {

class Reader {
public:
    Reader(uint8_t const* data, size_t size) : m_data(data), m_size(size) {}

    // Nothing on malformed or truncated data.
    std::optional<Node> value(int depth = 0) {
        if (depth > 64 || m_pos >= m_size) return std::nullopt;
        uint8_t const tag = m_data[m_pos++];
        Node node;
        if (tag <= 0x7f) return integer(tag);
        if (tag >= 0xe0) return integer(static_cast<int8_t>(tag));
        if ((tag & 0xf0) == 0x80) return map(tag & 0x0f, depth);
        if ((tag & 0xf0) == 0x90) return array(tag & 0x0f, depth);
        if ((tag & 0xe0) == 0xa0) return string(tag & 0x1f);
        switch (tag) {
            case 0xc0: return node;
            case 0xc2: case 0xc3:
                node.kind = Node::Kind::Bool;
                node.b = tag == 0xc3;
                return node;
            case 0xc4: return skipped(uint(1));
            case 0xc5: return skipped(uint(2));
            case 0xc6: return skipped(uint(4));
            case 0xc7: return skipped(uint(1), 1);
            case 0xc8: return skipped(uint(2), 1);
            case 0xc9: return skipped(uint(4), 1);
            case 0xca: {
                auto bits = uint(4);
                if (!bits) return std::nullopt;
                uint32_t const raw = static_cast<uint32_t>(*bits);
                float value;
                std::memcpy(&value, &raw, sizeof value);
                node.kind = Node::Kind::Float;
                node.f = value;
                return node;
            }
            case 0xcb: {
                auto bits = uint(8);
                if (!bits) return std::nullopt;
                double value;
                std::memcpy(&value, &*bits, sizeof value);
                node.kind = Node::Kind::Float;
                node.f = value;
                return node;
            }
            case 0xcc: return unsignedOf(1);
            case 0xcd: return unsignedOf(2);
            case 0xce: return unsignedOf(4);
            case 0xcf: return unsignedOf(8);
            case 0xd0: return signedOf(1);
            case 0xd1: return signedOf(2);
            case 0xd2: return signedOf(4);
            case 0xd3: return signedOf(8);
            case 0xd4: return skipped(size_t{1}, 1);
            case 0xd5: return skipped(size_t{2}, 1);
            case 0xd6: return skipped(size_t{4}, 1);
            case 0xd7: return skipped(size_t{8}, 1);
            case 0xd8: return skipped(size_t{16}, 1);
            case 0xd9: return lengthThen(1, [this](size_t n) { return string(n); });
            case 0xda: return lengthThen(2, [this](size_t n) { return string(n); });
            case 0xdb: return lengthThen(4, [this](size_t n) { return string(n); });
            case 0xdc: return lengthThen(2, [this, depth](size_t n) { return array(n, depth); });
            case 0xdd: return lengthThen(4, [this, depth](size_t n) { return array(n, depth); });
            case 0xde: return lengthThen(2, [this, depth](size_t n) { return map(n, depth); });
            case 0xdf: return lengthThen(4, [this, depth](size_t n) { return map(n, depth); });
            default: return std::nullopt;
        }
    }

private:
    uint8_t const* m_data;
    size_t m_size;
    size_t m_pos = 0;

    // Big-endian unsigned of `bytes` bytes.
    std::optional<uint64_t> uint(size_t bytes) {
        if (m_size - m_pos < bytes) return std::nullopt;
        uint64_t value = 0;
        for (size_t k = 0; k < bytes; ++k) value = (value << 8) | m_data[m_pos++];
        return value;
    }

    static Node integer(int64_t value) {
        Node node;
        node.kind = Node::Kind::Int;
        node.i = value;
        return node;
    }

    std::optional<Node> unsignedOf(size_t bytes) {
        auto value = uint(bytes);
        if (!value) return std::nullopt;
        return integer(static_cast<int64_t>(*value));
    }

    std::optional<Node> signedOf(size_t bytes) {
        auto value = uint(bytes);
        if (!value) return std::nullopt;
        int const shift = static_cast<int>(64 - 8 * bytes);
        return integer(static_cast<int64_t>(*value << shift) >> shift);
    }

    // Binary and extension data: not needed, stepped over.
    std::optional<Node> skipped(std::optional<uint64_t> length, size_t extra = 0) {
        if (!length || m_size - m_pos < *length + extra) return std::nullopt;
        m_pos += static_cast<size_t>(*length) + extra;
        Node node;
        node.kind = Node::Kind::Other;
        return node;
    }

    template <class Then>
    std::optional<Node> lengthThen(size_t bytes, Then then) {
        auto length = uint(bytes);
        if (!length) return std::nullopt;
        return then(static_cast<size_t>(*length));
    }

    std::optional<Node> string(size_t length) {
        if (m_size - m_pos < length) return std::nullopt;
        Node node;
        node.kind = Node::Kind::Str;
        node.s.assign(reinterpret_cast<char const*>(m_data + m_pos), length);
        m_pos += length;
        return node;
    }

    std::optional<Node> array(size_t count, int depth) {
        if (count > m_size - m_pos) return std::nullopt;   // every element takes a byte at least
        Node node;
        node.kind = Node::Kind::Array;
        node.items.reserve(count);
        for (size_t k = 0; k < count; ++k) {
            auto item = value(depth + 1);
            if (!item) return std::nullopt;
            node.items.push_back(std::move(*item));
        }
        return node;
    }

    std::optional<Node> map(size_t count, int depth) {
        if (count > m_size - m_pos) return std::nullopt;
        Node node;
        node.kind = Node::Kind::Map;
        node.fields.reserve(count);
        for (size_t k = 0; k < count; ++k) {
            auto key = value(depth + 1);
            auto item = key ? value(depth + 1) : std::nullopt;
            if (!item) return std::nullopt;
            node.fields.emplace_back(key->kind == Node::Kind::Str ? key->s : std::string(), std::move(*item));
        }
        return node;
    }
};

} // namespace detail

inline std::optional<Node> decodeMsgpack(std::vector<uint8_t> const& bytes) {
    return detail::Reader(bytes.data(), bytes.size()).value();
}

// One input of a macro: a press or release of `button` on physics frame `frame`.
struct Input {
    int frame = 0;
    int button = 1;
    bool player2 = false;
    bool down = false;
    double frac = 0.0;   // part of the frame it was made at, for macros that keep it
};

// xdBot's "Frame Fixes": where the players were on a frame.
struct FrameFix {
    int frame = 0;
    float x1 = 0.f, y1 = 0.f;
    bool hasP2 = false;
    float x2 = 0.f, y2 = 0.f;
};

struct Macro {
    double framerate = 240.0;
    int levelID = 0;
    std::string levelName;
    std::string bot;
    std::vector<Input> inputs;
    std::vector<FrameFix> fixes;
};

// A frame rate read from a float: 239.99998 is 240.
inline double cleanRate(double rate) {
    double const whole = std::round(rate);
    return std::abs(rate - whole) < 0.01 ? whole : rate;
}

inline std::pair<std::optional<Macro>, std::string> finish(Macro macro) {
    std::stable_sort(macro.inputs.begin(), macro.inputs.end(), [](Input const& a, Input const& b) {
        return a.frame != b.frame ? a.frame < b.frame : a.frac < b.frac;
    });
    if (macro.inputs.empty()) return {std::nullopt, "the macro has no inputs"};
    if (!(macro.framerate > 0.0)) return {std::nullopt, "the macro has no framerate"};
    return {std::move(macro), {}};
}

// Mega Hack JSON (.mhr.json): {"meta": {"fps"}, "events": [{"frame", "down", "p2"}]}.
inline std::pair<std::optional<Macro>, std::string> mhrFromNode(Node const& root) {
    Macro macro;
    macro.bot = "Mega Hack";
    auto const* fps = root.get("meta")->get("fps");
    if (!fps || !fps->number()) return {std::nullopt, "the Mega Hack macro has no fps"};
    macro.framerate = cleanRate(*fps->number());
    auto const* events = root.get("events");
    if (!events || events->kind != Node::Kind::Array) return {std::nullopt, "the Mega Hack macro has no events"};
    for (auto const& item : events->items) {
        auto const* frame = item.get("frame");
        auto const* down = item.get("down");
        if (!frame || !frame->number() || !down) continue;
        Input input;
        input.frame = static_cast<int>(*frame->number());
        input.down = down->truthy();
        if (auto const* p2 = item.get("p2")) input.player2 = p2->truthy();
        macro.inputs.push_back(input);
    }
    return finish(std::move(macro));
}

// TASBot (.json): {"fps", "macro": [{"frame", "player_1": {"click"}, "player_2": {"click"}}]}, click 1 press, 2 release.
inline std::pair<std::optional<Macro>, std::string> tasbotFromNode(Node const& root) {
    Macro macro;
    macro.bot = "TASBot";
    macro.framerate = cleanRate(*root.get("fps")->number());
    auto const* events = root.get("macro");
    if (!events || events->kind != Node::Kind::Array) return {std::nullopt, "the TASBot macro has no inputs"};
    int last[2] = {0, 0};
    for (auto const& item : events->items) {
        auto const* frame = item.get("frame");
        if (!frame || !frame->number()) continue;
        for (int p = 0; p < 2; ++p) {
            auto const* player = item.get(p == 0 ? "player_1" : "player_2");
            auto const* click = player ? player->get("click") : nullptr;
            int const value = click && click->number() ? static_cast<int>(*click->number()) : 0;
            if (value == 1 || value == 2) {
                Input input;
                input.frame = static_cast<int>(*frame->number());
                input.player2 = p == 1;
                // Two presses in a row: TASBot left out the release between them.
                if (value == 1 && last[p] == 1) macro.inputs.push_back(input);
                input.down = value == 1;
                macro.inputs.push_back(input);
            }
            last[p] = value;
        }
    }
    return finish(std::move(macro));
}

// The macro in a decoded GDR document (or Mega Hack / TASBot JSON), or an error.
inline std::pair<std::optional<Macro>, std::string> macroFromNode(Node const& root) {
    if (root.kind != Node::Kind::Map) return {std::nullopt, "not a GDR macro"};
    if (auto const* meta = root.get("meta"); meta && meta->kind == Node::Kind::Map && meta->get("fps") && root.get("events"))
        return mhrFromNode(root);
    if (auto const* fps = root.get("fps"); fps && fps->number() && root.get("macro")) return tasbotFromNode(root);
    auto const* inputs = root.get("inputs");
    if (!inputs || inputs->kind != Node::Kind::Array) return {std::nullopt, "the macro has no inputs"};

    Macro macro;
    if (auto const* rate = root.get("framerate"); rate && rate->number()) macro.framerate = *rate->number();
    if (auto const* level = root.get("level"); level && level->kind == Node::Kind::Map) {
        if (auto const* id = level->get("id"); id && id->number()) macro.levelID = static_cast<int>(*id->number());
        if (auto const* name = level->get("name"); name && name->kind == Node::Kind::Str) macro.levelName = name->s;
    }
    if (auto const* bot = root.get("bot"); bot && bot->kind == Node::Kind::Map) {
        if (auto const* name = bot->get("name"); name && name->kind == Node::Kind::Str) macro.bot = name->s;
    }
    if (auto const* fixes = root.get("frameFixes"); fixes && fixes->kind == Node::Kind::Array) {
        auto point = [](Node const* player, float& x, float& y) {
            if (!player || player->kind != Node::Kind::Map) return false;
            auto const* px = player->get("x");
            auto const* py = player->get("y");
            if (!px || !py || !px->number() || !py->number()) return false;
            x = static_cast<float>(*px->number());
            y = static_cast<float>(*py->number());
            return true;
        };
        for (auto const& item : fixes->items) {
            auto const* frame = item.get("frame");
            FrameFix fix;
            if (!frame || !frame->number() || !point(item.get("p1"), fix.x1, fix.y1)) continue;
            fix.frame = static_cast<int>(*frame->number());
            fix.hasP2 = point(item.get("p2"), fix.x2, fix.y2);
            macro.fixes.push_back(fix);
        }
    }

    for (auto const& item : inputs->items) {
        auto const* frame = item.get("frame");
        if (!frame || !frame->number()) return {std::nullopt, "an input of the macro has no frame"};
        Input input;
        input.frame = static_cast<int>(*frame->number());
        if (auto const* button = item.get("btn"); button && button->number()) input.button = static_cast<int>(*button->number());
        if (auto const* p2 = item.get("2p")) input.player2 = p2->truthy();
        if (auto const* down = item.get("down")) input.down = down->truthy();
        if (input.button < 1 || input.button > 3) continue;
        macro.inputs.push_back(input);
    }
    if (macro.inputs.empty()) return {std::nullopt, "the macro has no inputs"};
    if (!(macro.framerate > 0.0)) return {std::nullopt, "the macro has no framerate"};
    return {std::move(macro), {}};
}

// GDR2: "GDR", varint version, then metadata and the inputs of player 1 followed by those of player 2.
inline std::pair<std::optional<Macro>, std::string> readGdr2(std::vector<uint8_t> const& bytes) {
    size_t pos = 0;
    bool ok = true;
    auto varint = [&]() -> uint64_t {
        uint64_t value = 0;
        for (int shift = 0; shift < 64; shift += 7) {
            if (pos >= bytes.size()) break;
            uint8_t const b = bytes[pos++];
            value |= static_cast<uint64_t>(b & 0x7f) << shift;
            if (!(b & 0x80)) return value;
        }
        ok = false;
        return 0;
    };
    auto raw = [&](size_t count) -> uint8_t const* {
        if (bytes.size() - pos < count) {
            ok = false;
            pos = bytes.size();
            return nullptr;
        }
        auto const* at = bytes.data() + pos;
        pos += count;
        return at;
    };
    auto text = [&]() {
        uint64_t const length = varint();
        auto const* at = raw(static_cast<size_t>(std::min<uint64_t>(length, bytes.size())));
        return at ? std::string(reinterpret_cast<char const*>(at), static_cast<size_t>(length)) : std::string();
    };
    auto bigEndian = [&](size_t count) -> uint64_t {
        auto const* at = raw(count);
        uint64_t value = 0;
        for (size_t k = 0; at && k < count; ++k) value = (value << 8) | at[k];
        return value;
    };

    auto const* magic = raw(3);
    if (!magic || std::memcmp(magic, "GDR", 3) != 0) return {std::nullopt, "not a GDR2 macro"};
    if (varint() != 2) return {std::nullopt, "unknown GDR2 version"};
    bool const inputExtension = !text().empty();
    Macro macro;
    text();                         // author
    text();                         // description
    bigEndian(4);                   // duration (seconds, float)
    varint();                       // game version
    uint64_t const rate = bigEndian(8);
    std::memcpy(&macro.framerate, &rate, sizeof rate);
    // Some Eclipse versions wrote the display FPS here while the frames count physics steps at 240.
    if (!(macro.framerate >= 120.0)) macro.framerate = 240.0;
    varint();                       // seed
    varint();                       // coins
    raw(1);                         // low detail mode
    auto const* platformer = raw(1);
    macro.bot = text();
    varint();                       // bot version
    macro.levelID = static_cast<int>(varint());
    macro.levelName = text();
    raw(static_cast<size_t>(varint()));            // replay extension
    for (uint64_t deaths = varint(); ok && deaths > 0; --deaths) varint();
    varint();                       // input count of both players
    uint64_t const firstPlayer = varint();
    if (!ok) return {std::nullopt, "the GDR2 header is broken"};

    bool const isPlatformer = platformer && *platformer;
    int64_t frame[2] = {0, 0};
    for (uint64_t index = 0; pos < bytes.size(); ++index) {
        uint64_t const packed = varint();
        if (inputExtension) raw(static_cast<size_t>(varint()));
        if (!ok) return {std::nullopt, "the inputs of the GDR2 macro are broken"};
        bool const second = index >= firstPlayer;
        Input input;
        input.player2 = second;
        input.down = packed & 1;
        input.button = isPlatformer ? static_cast<int>((packed >> 1) & 3) : 1;
        frame[second] += static_cast<int64_t>(packed >> (isPlatformer ? 3 : 1));
        input.frame = static_cast<int>(frame[second]);
        if (input.button >= 1) macro.inputs.push_back(input);
    }
    std::stable_sort(macro.inputs.begin(), macro.inputs.end(),
        [](Input const& a, Input const& b) { return a.frame < b.frame; });
    if (macro.inputs.empty()) return {std::nullopt, "the macro has no inputs"};
    return {std::move(macro), {}};
}

// Little-endian fields of a binary macro.
class Reader {
    std::vector<uint8_t> const& m_bytes;
    size_t m_pos = 0;

public:
    explicit Reader(std::vector<uint8_t> const& bytes, size_t pos = 0) : m_bytes(bytes), m_pos(pos) {}
    bool ok = true;

    size_t left() const { return m_bytes.size() - std::min(m_pos, m_bytes.size()); }
    void skip(size_t count) {
        if (left() < count) ok = false;
        m_pos += count;
    }
    template <class T>
    T read() {
        T value{};
        if (left() < sizeof(T)) {
            ok = false;
            m_pos = m_bytes.size();
            return value;
        }
        std::memcpy(&value, m_bytes.data() + m_pos, sizeof(T));
        m_pos += sizeof(T);
        return value;
    }
    // An unsigned number of `size` bytes.
    uint64_t bits(size_t size) {
        uint64_t value = 0;
        for (size_t i = 0; i < size; ++i) value |= static_cast<uint64_t>(read<uint8_t>()) << (8 * i);
        return value;
    }
};

// Later frames mean the file was not read right (over 100 hours at 240 TPS).
inline constexpr uint64_t kMaxFrame = 100000000;

inline constexpr char const* kMacroRestarts = "the macro restarts the level after its first inputs. Save one attempt without respawns";

// A TPS the macro switches to: only as its first step, or to the one it has.
inline std::string changeTps(Macro& macro, double tps) {
    if (macro.inputs.empty()) macro.framerate = tps;
    if (tps == macro.framerate) return {};
    return "the macro changes its TPS on the way, only one TPS can be counted";
}

// zBot (.zbf): float delta, float speed, then per input: int32 frame, '1' down, '1' player 1.
inline std::pair<std::optional<Macro>, std::string> readZbf(std::vector<uint8_t> const& bytes) {
    if (bytes.size() < 8 || (bytes.size() - 8) % 6 != 0) return {std::nullopt, "not a zBot macro"};
    Reader in(bytes);
    float const delta = in.read<float>();
    float speed = in.read<float>();
    if (speed == 0.f) speed = 1.f;
    if (!(delta > 0.f)) return {std::nullopt, "the zBot macro has no frame time"};
    Macro macro;
    macro.bot = "zBot";
    macro.framerate = cleanRate(1.0 / delta / speed);
    while (in.left() >= 6) {
        Input input;
        input.frame = in.read<int32_t>();
        input.down = in.read<uint8_t>() == 0x31;
        input.player2 = in.read<uint8_t>() != 0x31;
        macro.inputs.push_back(input);
    }
    return finish(std::move(macro));
}

// Mega Hack binary (.mhr): "HACK", the fps at 12, the input count at 28, then 32 bytes per input.
inline std::pair<std::optional<Macro>, std::string> readMhr(std::vector<uint8_t> const& bytes) {
    if (bytes.size() < 32 || std::memcmp(bytes.data(), "HACK", 4) != 0) return {std::nullopt, "not a Mega Hack macro"};
    Reader in(bytes, 12);
    Macro macro;
    macro.bot = "Mega Hack";
    macro.framerate = in.read<uint32_t>();
    Reader count(bytes, 28);
    uint32_t const inputs = count.read<uint32_t>();
    if (static_cast<uint64_t>(inputs) * 32 > bytes.size() - 32) return {std::nullopt, "the Mega Hack macro is cut off"};
    Reader at(bytes, 32);
    for (uint32_t i = 0; i < inputs; ++i) {
        at.skip(2);
        Input input;
        input.down = at.read<uint8_t>() == 1;
        input.player2 = at.read<uint8_t>() != 0;
        input.frame = static_cast<int>(at.read<uint32_t>());
        at.skip(24);
        macro.inputs.push_back(input);
    }
    return finish(std::move(macro));
}

// ReplayEngine: .re (two versions), .re2, .re3 and .re4. Positions are not used: only the inputs.
inline std::pair<std::optional<Macro>, std::string> readReplayEngine(std::vector<uint8_t> const& bytes) {
    Macro macro;
    macro.bot = "ReplayEngine";
    auto button = [](int32_t value) { return value == 2 || value == 3 ? static_cast<int>(value) : 1; };
    // frame, hold, button, player flag: as C structs, 16 bytes. `player2`: the section says it, not the flag.
    auto action16 = [&](Reader& in, std::optional<bool> player2) {
        Input input;
        input.frame = static_cast<int>(in.read<uint32_t>());
        input.down = in.read<uint8_t>() != 0;
        in.skip(3);
        input.button = button(in.read<int32_t>());
        bool const flag = in.read<uint8_t>() != 0;
        in.skip(3);
        input.player2 = player2.value_or(flag);
        return input;
    };
    if (bytes.size() >= 3 && std::memcmp(bytes.data(), "RE2", 3) == 0) {
        Reader in(bytes, 3);
        macro.framerate = 240.0;
        uint32_t const count = in.read<uint32_t>();
        if (static_cast<uint64_t>(count) * 16 > in.left()) return {std::nullopt, "the ReplayEngine macro is cut off"};
        for (uint32_t i = 0; i < count; ++i) macro.inputs.push_back(action16(in, std::nullopt));
        return finish(std::move(macro));
    }
    if (bytes.size() >= 3 && std::memcmp(bytes.data(), "RE4", 3) == 0) {
        Reader in(bytes, 3);
        macro.framerate = cleanRate(in.read<float>());
        uint64_t const physics = in.read<uint64_t>();
        if (physics > in.left() / 25) return {std::nullopt, "the ReplayEngine macro is cut off"};
        in.skip(static_cast<size_t>(physics) * 25);
        uint64_t const count = in.read<uint64_t>();
        if (count > in.left() / 14) return {std::nullopt, "the ReplayEngine macro is cut off"};
        for (uint64_t i = 0; i < count; ++i) {
            Input input;
            input.frame = static_cast<int>(in.read<uint64_t>());
            input.down = in.read<uint8_t>() != 0;
            input.button = button(in.read<int32_t>());
            input.player2 = in.read<uint8_t>() != 0;
            macro.inputs.push_back(input);
        }
        return finish(std::move(macro));
    }
    if (bytes.size() < 12) return {std::nullopt, "not a ReplayEngine macro"};
    Reader head(bytes);
    macro.framerate = cleanRate(head.read<float>());
    // .re3: four counts, then the positions of both players (32 bytes each) and their inputs (16 bytes each).
    {
        Reader in(bytes, 4);
        uint64_t const p1 = in.read<uint32_t>(), p2 = in.read<uint32_t>(), i1 = in.read<uint32_t>(), i2 = in.read<uint32_t>();
        if (in.ok && 20 + (p1 + p2) * 32 + (i1 + i2) * 16 == bytes.size()) {
            in.skip(static_cast<size_t>((p1 + p2) * 32));
            for (uint64_t i = 0; i < i1 + i2; ++i) macro.inputs.push_back(action16(in, i >= i1));
            return finish(std::move(macro));
        }
    }
    // .re: frame count, input count, the positions (32 bytes each), then inputs of 16 bytes or (older) 8 bytes.
    Reader in(bytes, 4);
    uint64_t const frames = in.read<uint32_t>();
    uint64_t const inputs = in.read<uint32_t>();
    if (!inputs || 12 + frames * 32 > bytes.size()) return {std::nullopt, "not a ReplayEngine macro"};
    uint64_t const rest = bytes.size() - 12 - frames * 32;
    if (rest != inputs * 16 && rest != inputs * 8) return {std::nullopt, "not a ReplayEngine macro"};
    in.skip(static_cast<size_t>(frames * 32));
    for (uint64_t i = 0; i < inputs; ++i) {
        if (rest == inputs * 16) {
            macro.inputs.push_back(action16(in, std::nullopt));
            continue;
        }
        Input input;
        input.frame = static_cast<int>(in.read<uint32_t>());
        input.down = in.read<uint8_t>() != 0;
        input.player2 = in.read<uint8_t>() != 0;
        in.skip(2);
        macro.inputs.push_back(input);
    }
    return finish(std::move(macro));
}

// Silicate (.slc), version 2: "SILL", the tps, the size of extra data, the input count, then groups of inputs that take
// the same number of bytes each. An input is frames since the last one << 5 | type << 2 | player 2 << 1 | down.
inline std::pair<std::optional<Macro>, std::string> readSlc2(std::vector<uint8_t> const& bytes) {
    std::pair<std::optional<Macro>, std::string> const cut{std::nullopt, "the Silicate macro is cut off"};
    Reader in(bytes, 4);
    Macro macro;
    macro.bot = "Silicate";
    macro.framerate = cleanRate(in.read<double>());
    uint64_t const extra = in.read<uint64_t>();
    if (extra > in.left()) return cut;
    in.skip(static_cast<size_t>(extra));
    uint64_t const total = in.read<uint64_t>();
    uint64_t const groups = in.read<uint64_t>();
    if (!in.ok || total > in.left() || groups > in.left() / 24) return cut;
    struct Group { uint64_t size, first, count; };
    std::vector<Group> list;
    for (uint64_t i = 0; i < groups; ++i) {
        Group group{};
        group.size = in.read<uint64_t>();
        group.first = in.read<uint64_t>();
        group.count = in.read<uint64_t>();
        list.push_back(group);
    }
    uint64_t frame = 0;
    for (auto const& group : list) {
        if (group.size == 0 || group.size > 8 || group.count > total) return cut;
        for (uint64_t i = 0; i < group.count; ++i) {
            uint64_t const state = in.bits(static_cast<size_t>(group.size));
            if (!in.ok) return cut;
            frame += state >> 5;
            if (frame > kMaxFrame) return cut;
            int const type = static_cast<int>(state >> 2 & 7);
            if (type == 7) {
                double const tps = cleanRate(in.read<double>());
                if (auto const error = changeTps(macro, tps); !error.empty()) return {std::nullopt, error};
            } else if (type >= 1 && type <= 3) {
                macro.inputs.push_back({static_cast<int>(frame), type, (state & 2) != 0, (state & 1) != 0});
            } else if ((type == 4 || type == 5) && !macro.inputs.empty()) {
                return {std::nullopt, kMacroRestarts};
            }
        }
    }
    return finish(std::move(macro));
}

// Silicate (.slc), version 3: "SLC3RPLY", 64 bytes about the replay, then blocks: id, size, data. Block 1 has the inputs,
// in sections with a header of 16 bits.
inline std::pair<std::optional<Macro>, std::string> readSlc3(std::vector<uint8_t> const& bytes) {
    std::pair<std::optional<Macro>, std::string> const cut{std::nullopt, "the Silicate macro is cut off"};
    Reader in(bytes, 8);
    uint16_t const metaSize = in.read<uint16_t>();
    if (metaSize < 8 || metaSize > in.left()) return cut;
    Macro macro;
    macro.bot = "Silicate";
    macro.framerate = cleanRate(in.read<double>());
    in.skip(metaSize - 8u);
    uint64_t frame = 0;
    // One input of 2^n bytes: frames since the last one << 4 | button << 2 | player 2 << 1 | down.
    // Button 0 is a press and its release on the same frame.
    auto apply = [&](uint64_t state) -> uint64_t {
        frame += state >> 4;
        if (frame > kMaxFrame) return 0;
        int const button = static_cast<int>(state >> 2 & 3);
        bool const player2 = (state & 2) != 0;
        if (button != 0) {
            macro.inputs.push_back({static_cast<int>(frame), button, player2, (state & 1) != 0});
            return 1;
        }
        macro.inputs.push_back({static_cast<int>(frame), 1, player2, true});
        macro.inputs.push_back({static_cast<int>(frame), 1, player2, false});
        return 2;
    };
    // The last byte of the file is its footer.
    while (in.left() > 12) {
        uint32_t const id = in.read<uint32_t>();
        uint64_t const size = in.read<uint64_t>() & ~(0xffull << 56);
        if (size > in.left()) return cut;
        if (id != 1) {
            in.skip(static_cast<size_t>(size));
            continue;
        }
        size_t const end = in.left() - static_cast<size_t>(size);
        uint64_t const count = in.read<uint64_t>();
        uint64_t done = 0;
        while (done < count) {
            uint16_t const header = in.read<uint16_t>();
            if (!in.ok || in.left() < end) return cut;
            int const kind = header >> 14;
            if (kind == 2) {
                frame += in.bits(size_t{1} << (header >> 8 & 3));
                int const type = header >> 10 & 15;
                if (type == 3) {
                    double const tps = cleanRate(in.read<double>());
                    if (auto const error = changeTps(macro, tps); !error.empty()) return {std::nullopt, error};
                } else if (type <= 2) {
                    in.skip(8);
                    if (type != 2 && !macro.inputs.empty()) return {std::nullopt, kMacroRestarts};
                }
                ++done;
                continue;
            }
            if (kind == 3) return {std::nullopt, "the Silicate macro has inputs this mod does not know"};
            size_t const width = size_t{1} << (header >> 12 & 3);
            size_t const length = size_t{1} << (header >> 8 & 15);
            uint64_t const repeats = kind == 1 ? uint64_t{1} << (header >> 3 & 31) : 1;
            if (length * width > in.left()) return cut;
            std::vector<uint64_t> states;
            for (size_t i = 0; i < length; ++i) states.push_back(in.bits(width));
            for (uint64_t r = 0; r < repeats && done < count; ++r) {
                for (uint64_t const state : states) {
                    uint64_t const made = apply(state);
                    if (made == 0) return cut;
                    done += made;
                }
            }
        }
        if (in.left() < end) return cut;
        in.skip(in.left() - end);
    }
    return finish(std::move(macro));
}

namespace detail {

// CML version 7 is a stream of bits, the older ones of bytes.
class CmlReader {
    std::vector<uint8_t> const& m_bytes;
    size_t m_bit = 0;
    bool m_packed = false;

public:
    CmlReader(std::vector<uint8_t> const& bytes, size_t pos, bool packed) : m_bytes(bytes), m_bit(pos * 8), m_packed(packed) {}
    bool ok = true;

    size_t pos() const { return m_bit / 8; }
    uint64_t bits(int count) {
        if (m_bytes.size() * 8 - m_bit < static_cast<size_t>(count)) {
            ok = false;
            m_bit = m_bytes.size() * 8;
            return 0;
        }
        uint64_t value = 0;
        for (int i = 0; i < count; ++i, ++m_bit) value = value << 1 | (m_bytes[m_bit / 8] >> (7 - m_bit % 8) & 1);
        return value;
    }
    uint8_t byte() { return static_cast<uint8_t>(bits(8)); }
    bool flag() { return m_packed ? bits(1) != 0 : byte() != 0; }
    // 7 bits at a time, the lowest first; the bit before them says whether more follow.
    uint64_t number() {
        uint64_t value = 0;
        for (int shift = 0; shift < 64 && ok; shift += 7) {
            uint8_t const part = byte();
            value |= static_cast<uint64_t>(part & 0x7f) << shift;
            if (!(part & 0x80)) return value;
        }
        ok = false;
        return 0;
    }
    int64_t signedNumber() {
        uint64_t const value = number();
        return static_cast<int64_t>(value >> 1 ^ (~(value & 1) + 1));
    }
    float real() {
        uint32_t raw = static_cast<uint32_t>(bits(32));
        if (!m_packed) raw = raw >> 24 | (raw >> 8 & 0xff00) | (raw << 8 & 0xff0000) | raw << 24;
        float value;
        std::memcpy(&value, &raw, sizeof value);
        return value;
    }
    void skipText() {
        for (uint64_t left = number(); left > 0 && ok; --left) byte();
    }
};

} // namespace detail

// CML (.cml), versions 1-3 and 5-7. `inflate` unpacks gzip data (versions 5 and up), empty when it cannot.
template <class Inflate>
std::pair<std::optional<Macro>, std::string> readCml(std::vector<uint8_t> const& bytes, Inflate inflate) {
    std::pair<std::optional<Macro>, std::string> const broken{std::nullopt, "the CML macro is broken"};
    detail::CmlReader head(bytes, 4, false);
    uint64_t const version = head.number();
    if (!head.ok) return broken;
    if (version < 1 || version > 7 || version == 4)
        return {std::nullopt, "CML version " + std::to_string(version) + " is not known"};
    std::vector<uint8_t> unpacked;
    if (version >= 5) {
        head.number();   // the unpacked size
        if (!head.ok) return broken;
        unpacked = inflate(std::vector<uint8_t>(bytes.begin() + static_cast<std::ptrdiff_t>(head.pos()), bytes.end()));
        if (unpacked.empty()) return broken;
    }
    detail::CmlReader in(version >= 5 ? unpacked : bytes, version >= 5 ? 0 : head.pos(), version == 7);
    Macro macro;
    macro.bot = "CML";
    in.skipText();   // author
    in.skipText();   // description
    for (int i = 0; i < 3; ++i) in.real();
    macro.framerate = cleanRate(in.real());
    in.signedNumber();
    in.signedNumber();
    in.flag();
    in.signedNumber();   // the last frame
    in.skipText();   // bot
    in.skipText();   // its version
    in.number();     // seed
    in.skipText();   // name of the macro
    uint64_t const count = in.number();
    // From version 5 on times are in millionths of a frame.
    int64_t const scale = version >= 5 ? 1000000 : 1;
    int64_t time = 0;
    for (uint64_t i = 0; i < count; ++i) {
        int64_t const step = version == 7 && in.flag() ? scale : in.signedNumber();
        uint8_t const flags = in.byte();
        int64_t const limit = static_cast<int64_t>(kMaxFrame) * scale;
        if (!in.ok || step > limit || step < -limit) return broken;
        time = std::max<int64_t>(0, time + step);
        if (time > limit) return broken;
        Input input;
        input.frame = static_cast<int>(time / scale);
        input.frac = static_cast<double>(time % scale) / static_cast<double>(scale);
        // A rounded whole frame.
        if (input.frac > 0.999) ++input.frame;
        if (input.frac < 0.001 || input.frac > 0.999) input.frac = 0.0;
        input.down = (flags & 1) != 0;
        input.player2 = (flags & 2) != 0;
        macro.inputs.push_back(input);
    }
    return finish(std::move(macro));
}

} // namespace tc::macro
