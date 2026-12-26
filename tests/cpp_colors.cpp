/* Writes src/color_schemes.inc's tables from the C++ version's settings. The file holds the output of a C++ build for DOS and of
 * one for Linux. A number below 38 is a color with a name; from 38 on it counts in the scheme's own part of scheme_colors. */
#include "core/settings.hpp"
#include <algorithm>
#include <cstdio>
#include <vector>

static std::vector<unsigned long> colors; /* Of all schemes, one after the other. */

/* The number for a color, which joins the list if it is new since `first`. */
static unsigned long number_of(ep::Color color, std::size_t first) {
    const auto value = static_cast<unsigned long>(color);
    if (value < 38) return value;
    auto place = std::find(colors.begin() + static_cast<long>(first), colors.end(), value);
    if (place == colors.end()) place = colors.insert(place, value);
    return 38 + static_cast<unsigned long>(place - colors.begin()) - first;
}

/* Prints the schemes' names and numbers after the colors that they share. */
int main() {
    std::vector<std::string> rows;
    for (int scheme = 0; scheme < ep::kColorSchemeCount; ++scheme) {
        const auto palette = ep::color_scheme(static_cast<ep::ColorScheme>(scheme));
        const auto first = colors.size();
        std::string row = "{\"" + std::string(ep::scheme_name(scheme)) + "\",\"" + std::string(ep::scheme_group(scheme)) + "\"," +
                          (palette.monochrome ? "1," : "0,") + std::to_string(first) + ",{";
        const auto add = [&](ep::Color color, bool last) { row += std::to_string(number_of(color, first)) + (last ? "},{" : ","); };
        for (std::size_t part = 0; part < 24; ++part) add(palette.parts[part].foreground, part == 23);
        for (std::size_t part = 0; part < 13; ++part) add(palette.parts[part].background, part == 12);
        add(ep::scheme_shade(palette, ep::Color::ShadowInk), false);
        add(ep::scheme_shade(palette, ep::Color::ShadowBack), true);
        const auto screen = ep::choose_screen_colors(palette);
        for (std::size_t number = 0; number < 16; ++number) add(screen[number], number == 15);
        row.replace(row.size() - 2, 2, "},"); /* Instead of the next part's start. */
        row.erase(row.size() - 1);
        rows.push_back(row + ",");
    }
    std::puts("static const uint8_t scheme_colors[][3] = {");
    for (std::size_t number = 0; number < colors.size(); ++number)
        std::printf("{%lu,%lu,%lu},%s", colors[number] >> 16 & 255, colors[number] >> 8 & 255, colors[number] & 255,
                    number % 8 == 7 || number + 1 == colors.size() ? "\n" : "");
    std::puts("};\nstatic const Scheme schemes[COLOR_SCHEMES] = {");
    for (const auto& row : rows) std::puts(row.c_str());
    std::puts("};");
}
