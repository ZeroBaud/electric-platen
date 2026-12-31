/* Lists every color scheme as the program shows it, and what it makes of settings files. tests/looks.txt has the sum of this list.
   Argument: a folder for the settings. */
#include "../src/color_model.h"
#include "../src/settings.h"
#include "../src/view_settings.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <string.h>
#include "on_windows.h"

/* Lists the parts of a palette, its sixteen screen colors, and how each part shows with those. */
static void list_palette(const char *title, const Palette *palette) {
    ColorValue screen[16];
    int number;
    printf("%s: scheme %d, monochrome %d\n", title, palette->scheme, palette->monochrome);
    color_screen(palette, screen);
    for (number = 0; number < 16; ++number) printf(" %lx", (unsigned long)screen[number]);
    puts("");
    for (number = 0; number < COLOR_PARTS; ++number) {
        const PartColor shown = color_effective(palette, number);
        printf(" %s (%s): %lx on %lx, shown as %02x%s\n", color_part_name(number), color_part_label(number),
               (unsigned long)palette->parts[number].foreground, (unsigned long)palette->parts[number].background,
               color_numbers(screen, shown), color_hard_to_read(shown) ? ", hard to read" : "");
    }
}

/* Lists all schemes, also with a few colors changed, so that the choice of the sixteen colors is checked too. */
static void list_schemes(void) {
    int scheme;
    for (scheme = 0; scheme < COLOR_SCHEMES; ++scheme) {
        Palette palette;
        color_scheme(&palette, scheme);
        list_palette(color_scheme_name(scheme), &palette);
        palette.parts[PART_MENU_LETTER].foreground = 13;
        palette.parts[PART_DIALOG].background = 0x12c3348UL;
        palette.parts[PART_FIELD].foreground = 15;
        list_palette("changed", &palette);
    }
}

/* Reads settings, lists the result, saves them and lists the file. */
static void list_settings(const char *path, const char *text) {
    FILE *file = fopen(path, "wb");
    char line[256];
    int hidden_settings = 0;
    assert(file && fputs(text, file) >= 0 && !fclose(file));
    assert(settings_begin("ep"));
    view_load();
    color_load();
    list_palette("read", &active_palette);
    assert(view_save());
    settings_end();
    file = fopen(path, "rb");
    assert(file);
    /* The new preference has its own assertions; keep the existing color golden output stable. */
    while (fgets(line, sizeof line, file)) {
        if (!strncmp(line, "hidden_text = ", 14)) {
            assert(!strcmp(line, "hidden_text = on\n")); ++hidden_settings;
        } else fputs(line, stdout);
    }
    assert(hidden_settings == 1);
    fclose(file);
}

int main(int count, char **arguments) {
    static const char *const inputs[] = {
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
    char path[512];
    size_t number;
    assert(count == 2);
    mkdir(arguments[1], 0700);
    snprintf(path, sizeof path, "%s/electric-platen", arguments[1]);
    mkdir(path, 0700);
    snprintf(path, sizeof path, "%s/electric-platen/ep.ini", arguments[1]);
    assert(!setenv("HOME", arguments[1], 1) && !setenv("XDG_CONFIG_HOME", arguments[1], 1));
    list_schemes();
    for (number = 0; number < sizeof inputs / sizeof *inputs; ++number) list_settings(path, inputs[number]);
    return 0;
}
