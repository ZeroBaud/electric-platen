/* Compare every saved colour and its sixteen-colour mapping with the local C++ library. */
#include "../archive/cpp/src/core/settings.hpp"
extern "C" {
#include "../src/color_model.h"
#include "../src/settings.h"
#include "../src/view_settings.h"
}
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

/* Copy choices without depending on C or C++ structure padding. */
static ep::Palette reference_palette(const Palette& palette) {
    auto reference = ep::color_scheme(static_cast<ep::ColorScheme>(palette.scheme));
    reference.monochrome = palette.monochrome;
    for (int part = 0; part < COLOR_PARTS; ++part) {
        reference.parts[part].foreground = static_cast<ep::Color>(palette.parts[part].foreground);
        reference.parts[part].background = static_cast<ep::Color>(palette.parts[part].background);
    }
    return reference;
}

/* Check exact RGB slots, part numbers, readability and settings names. */
static void check_palette(const Palette& palette) {
    const auto reference = reference_palette(palette);
    const auto wanted = ep::choose_screen_colors(reference);
    ColorValue screen[16];
    color_screen(&palette,screen);
    for (int number = 0; number < 16; ++number) {
        if (screen[number] != static_cast<ColorValue>(wanted[number])) {
            std::fprintf(stderr,"scheme %d slot %d: %lx != %lx\n",palette.scheme,number,(unsigned long)screen[number],(unsigned long)wanted[number]);
            std::abort();
        }
    }
    for (int part = 0; part < COLOR_PARTS; ++part) {
        const auto chosen = ep::effective_color(reference,static_cast<ep::ColorPart>(part));
        const auto numbers = ep::screen_color_numbers(wanted,chosen);
        assert(color_numbers(screen,color_effective(&palette,part)) == (numbers.first | numbers.second << 4));
        assert(ep::color_part_name(static_cast<ep::ColorPart>(part)) == color_part_name(part));
        assert(ep::color_part_label(static_cast<ep::ColorPart>(part)) == color_part_label(part));
        assert(color_hard_to_read(color_effective(&palette,part)) == ep::hard_to_read(chosen));
    }
}

/* Round-trip reference INI inputs through C, then compare C++'s interpretation of the result. */
static void check_settings(const char *home) {
    const std::filesystem::path directory = std::filesystem::path(home)/"electric-platen";
    std::filesystem::create_directories(directory);
    assert(!setenv("HOME",home,1)); assert(!setenv("XDG_CONFIG_HOME",home,1));
    const char *const inputs[] = {
        "# Future comment\nfuture_choice = preserved\ncolor_scheme = Nord\nmouse = false\nlayout = on\nprinted_breaks = 1\n"
        "color_text = rgb:dbeef1 on rgb:112233\ncolor_menu_letter = bright magenta\ncolor_bold = bright yellow\n",
        "color_scheme = Future scheme\ncolor_text = bright cyan on page blue\nshow_all = on\nruler = on\n",
        "color_scheme = Dracula\ncolor_scheme = Future scheme\ncolor_hidden = red on blue\n",
        "color_scheme = platen\ncolor_scheme = Future scheme\ncolor_attributes = on\n",
        "color_text = white on blue\ncolor_section_break = green\ncolor_double_underline = green\n"
        "color_combination = magenta\ncolor_strike = red\ncolor_hidden = black\n",
        "menu = off\nmenu = invalid\ncolor_scheme = black_and_white\ncolor_attributes = off\n"
        "color_text = black on black\ncolor_italic = rgb:ff0000\n"
    };
    for (const auto bytes : inputs) {
        { std::ofstream output(directory/"ep.ini"); output << bytes; }
        const auto expected = ep::parse_settings(bytes);
        assert(settings_begin("ep")); view_load(); color_load();
        const auto actual = reference_palette(active_palette);
        assert(actual == expected.palette);
        assert(actual.scheme == expected.palette.scheme);
        assert(view_save()); settings_end();
        std::ifstream input(directory/"ep.ini");
        const std::string written((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        const auto reread = ep::parse_settings(written);
        assert(reread.view == expected.view);
        assert(reread.palette == expected.palette);
        assert(reread.unknown_scheme == expected.unknown_scheme);
        if (std::string(bytes).find("future_choice") != std::string::npos)
            assert(written.find("future_choice = preserved") != std::string::npos);
    }
}

/* Exercise all schemes and custom choices so the merger itself is checked too. */
int main(int count, char **arguments) {
    assert(COLOR_SCHEMES == ep::kColorSchemeCount);
    for (int scheme = 0; scheme < COLOR_SCHEMES; ++scheme) {
        Palette palette;
        color_scheme(&palette,scheme);
        const auto reference = ep::color_scheme(static_cast<ep::ColorScheme>(scheme));
        assert(reference.monochrome == palette.monochrome);
        assert(ep::scheme_name(scheme) == color_scheme_name(scheme));
        for (int part = 0; part < COLOR_PARTS; ++part) {
            assert(palette.parts[part].foreground == static_cast<ColorValue>(reference.parts[part].foreground));
            assert(palette.parts[part].background == static_cast<ColorValue>(reference.parts[part].background));
        }
        check_palette(palette);
        palette.parts[PART_MENU_LETTER].foreground = 13;
        check_palette(palette);
        palette.parts[PART_DIALOG].background = 0x12c3348UL;
        palette.parts[PART_FIELD].foreground = 15;
        check_palette(palette);
    }
    assert(count == 2); check_settings(arguments[1]);
    std::puts("same");
}
