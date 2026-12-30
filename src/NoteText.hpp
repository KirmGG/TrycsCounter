#pragma once
// The text of notes, without the game: its lines and the numbers in them.

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace tc {

inline constexpr size_t kMaxNoteLines = 12;
inline constexpr size_t kMaxNoteChars = 120;

// The lines of a written note without empty ones. Runs from other players come through here too: only what GD's font
// has, and not without end.
inline std::vector<std::string> noteLines(std::string const& note) {
    std::vector<std::string> lines;
    std::string line;
    auto const end = [&] {
        if (line.find_first_not_of(' ') != std::string::npos && lines.size() < kMaxNoteLines) lines.push_back(line);
        line.clear();
    };
    for (char const c : note) {
        if (c == '\n') end();
        else if (c >= ' ' && c <= '~' && line.size() < kMaxNoteChars) line += c;
    }
    end();
    return lines;
}

// A note with nothing in it is kept as a space: it hides the note of the count.
inline std::string noteOfLines(std::vector<std::string> const& lines) {
    std::string note;
    for (auto const& line : lines) note += (note.empty() ? "" : "\n") + line;
    return note.empty() ? " " : note;
}

// A piece of a line. "(2.2)" is a window, the number is what is between the brackets.
struct NotePart {
    std::string text;
    size_t at = 0;
    bool number = false;
    bool window = false;

    std::string value() const { return window ? text.substr(1, text.size() - 2) : text; }
};

inline std::vector<NotePart> noteParts(std::string const& line) {
    auto const digit = [&](size_t i) { return i < line.size() && std::isdigit(static_cast<unsigned char>(line[i])); };
    std::vector<NotePart> parts;
    size_t done = 0;
    auto const add = [&](size_t from, size_t to, bool number, bool window) {
        if (to > from) parts.push_back({line.substr(from, to - from), from, number, window});
        done = to;
    };
    for (size_t i = 0; i < line.size();) {
        if (!digit(i)) {
            ++i;
            continue;
        }
        size_t end = i;
        while (digit(end)) ++end;
        if (end < line.size() && line[end] == '.' && digit(end + 1)) {
            ++end;
            while (digit(end)) ++end;
        }
        bool const window = i > done && line[i - 1] == '(' && end < line.size() && line[end] == ')';
        add(done, window ? i - 1 : i, false, false);
        add(done, window ? end + 1 : end, true, window);
        i = done;
    }
    add(done, line.size(), false, false);
    return parts;
}

// The line with another number in place of the one in `part`.
inline std::string withNumber(std::string line, NotePart const& part, std::string const& number) {
    return line.replace(part.at, part.text.size(), part.window ? "(" + number + ")" : number);
}

} // namespace tc
