#pragma once

#include <algorithm>
#include <string>

namespace tc {

// The name of a colour (0 to 1 each), as the title card of the hitborders writes it.
inline std::string colourName(float r, float g, float b) {
    float const high = std::max({r, g, b});
    float const low = std::min({r, g, b});
    if (high < 0.2f) return "Black";
    float const spread = high - low;
    float const saturation = spread / high;
    if (saturation < 0.15f) return high > 0.85f ? "White" : "Grey";

    float hue = high == r ? (g - b) / spread : high == g ? 2.f + (b - r) / spread : 4.f + (r - g) / spread;
    hue *= 60.f;
    if (hue < 0.f) hue += 360.f;
    std::string const name = hue < 15.f ? "red" : hue < 45.f ? "orange" : hue < 70.f ? "yellow" : hue < 165.f ? "green"
        : hue < 195.f ? "cyan" : hue < 255.f ? "blue" : hue < 290.f ? "purple" : hue < 345.f ? "pink" : "red";
    if (high < 0.5f) return "Dark " + name;
    if (saturation < 0.55f && high > 0.9f) return "Light " + name;
    return static_cast<char>(name[0] - 'a' + 'A') + name.substr(1);
}

} // namespace tc
