#include "../src/NoteText.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace tc;
    // Lines: empty ones are left out, only characters GD's font has.
    assert((noteLines("one\n\n  \ntwo\t!") == std::vector<std::string>{"one", "two!"}));
    assert(noteLines("").empty() && noteLines(" ").empty());
    assert(noteLines(std::string(500, 'a')).front().size() == kMaxNoteChars);
    std::string many;
    for (int i = 0; i < 50; ++i) many += "a\n";
    assert(noteLines(many).size() == kMaxNoteLines);
    assert(noteOfLines({}) == " ");
    assert((noteLines(noteOfLines({"a", "b"})) == std::vector<std::string>{"a", "b"}));

    // Numbers: a window is one number between brackets.
    auto parts = noteParts("Can be from (0.418) to (2)");
    assert(parts.size() == 4);
    assert(parts[0].text == "Can be from " && !parts[0].number);
    assert(parts[1].text == "(0.418)" && parts[1].window && parts[1].value() == "0.418");
    assert(parts[3].window && parts[3].value() == "2");
    assert(withNumber("Can be from (0.418) to (2)", parts[1], "0.5") == "Can be from (0.5) to (2)");

    parts = noteParts("(0.001, 0.003) U (1.004, 1.999) w/ 0.001");
    std::string joined;
    int numbers = 0;
    for (auto const& part : parts) {
        joined += part.text;
        assert(!part.window);
        numbers += part.number;
    }
    assert(joined == "(0.001, 0.003) U (1.004, 1.999) w/ 0.001" && numbers == 5);
    assert(withNumber(joined, parts[1], "0") == "(0, 0.003) U (1.004, 1.999) w/ 0.001");

    // Not only numbers: the dot at the end of a sentence, brackets that are not closed.
    parts = noteParts("Hold 5.");
    assert(parts.size() == 3 && parts[1].text == "5" && parts[2].text == ".");
    parts = noteParts("(3");
    assert(parts.size() == 2 && !parts[1].window);
    assert(noteParts("").empty());
    assert(noteParts("just text").size() == 1);
    std::cout << "note_text_test ok\n";
}
