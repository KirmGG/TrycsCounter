#include "../src/ColourName.hpp"

#include <cassert>
#include <iostream>

int main() {
    using tc::colourName;
    // Colours of the hitborder presets.
    assert(colourName(0.92f, 0.18f, 0.18f) == "Red");
    assert(colourName(1.f, 0.59f, 0.12f) == "Orange");
    assert(colourName(1.f, 0.5f, 0.f) == "Orange");
    assert(colourName(1.f, 0.93f, 0.93f) == "White");
    assert(colourName(0.3f, 0.72f, 1.f) == "Blue");
    assert(colourName(0.35f, 0.95f, 0.45f) == "Green");
    assert(colourName(0.f, 0.f, 0.f) == "Black");
    assert(colourName(0.3f, 0.95f, 1.f) == "Cyan");
    assert(colourName(0.79f, 0.11f, 0.094f) == "Red");
    assert(colourName(0.93f, 0.25f, 0.28f) == "Red");
    assert(colourName(0.5f, 0.78f, 0.53f) == "Green");
    assert(colourName(0.93f, 0.56f, 0.46f) == "Light red");
    assert(colourName(0.f, 0.325f, 1.f) == "Blue");

    // Colours a player can pick.
    assert(colourName(1.f, 1.f, 0.f) == "Yellow");
    assert(colourName(0.6f, 0.1f, 1.f) == "Purple");
    assert(colourName(1.f, 0.2f, 0.7f) == "Pink");
    assert(colourName(0.4f, 0.f, 0.f) == "Dark red");
    assert(colourName(0.5f, 0.5f, 0.5f) == "Grey");
    std::cout << "colour_name_test ok\n";
}
