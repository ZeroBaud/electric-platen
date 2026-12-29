/* The color scheme Platen. Both tables were worked out by the C++ version: the sixteen colors it loads on a VGA
 * screen with the numbers it uses for each part, and its stand-ins for screens with fixed colors. */
#include "colors.h"
#include "color_model.h"
#include <string.h>

#define PAIR(letter, background) ((letter) | (background) << 4)

uint8_t wanted_colors[16][3] = {
    {0x00, 0x00, 0x00}, {0xFF, 0xFF, 0xFF}, {0x00, 0x87, 0x87}, {0x5F, 0x5F, 0xAF},
    {0x5F, 0xAF, 0xD7}, {0x00, 0x00, 0x87}, {0xD0, 0xD0, 0xD0}, {0x00, 0x5F, 0xAF},
    {0xD7, 0x00, 0x00}, {0xFF, 0xFF, 0x00}, {0x80, 0x80, 0x00}, {0x00, 0xFF, 0x00},
    {0xFF, 0xFF, 0xAF}, {0x80, 0x80, 0x80}, {0xFF, 0x00, 0xFF}, {0xFF, 0xD7, 0x5F}
};

/* In the order of the COLOR_ names: with the wanted colors, and with a PC's own. */
static uint8_t pairs[2][COLOR_USES] = {
    {PAIR(7, 1), PAIR(15, 3), PAIR(7, 5), PAIR(3, 1), PAIR(0, 7), PAIR(15, 1), PAIR(8, 7), PAIR(4, 7),
     PAIR(14, 1), PAIR(0, 7), PAIR(15, 3), PAIR(0, 7), PAIR(15, 1), PAIR(4, 7), PAIR(14, 1),
     PAIR(0, 15), PAIR(0, 7), PAIR(7, 4), PAIR(7, 0), PAIR(0, 7), PAIR(0, 7),
     PAIR(8, 15), PAIR(1, 15), PAIR(1, 15), PAIR(1, 7),
     PAIR(3, 1), PAIR(6, 1), PAIR(10, 1), PAIR(3, 1), PAIR(14, 1), PAIR(6, 1), PAIR(10, 1),
     PAIR(12, 1), PAIR(3, 1), PAIR(8, 1), PAIR(13, 1)},
    {PAIR(6, 5), PAIR(1, 2), PAIR(1, 3), PAIR(1, 2), PAIR(0, 6), PAIR(1, 7), PAIR(13, 6), PAIR(8, 6),
     PAIR(9, 7), PAIR(0, 6), PAIR(1, 2), PAIR(0, 6), PAIR(1, 7), PAIR(8, 6), PAIR(9, 7),
     PAIR(0, 1), PAIR(0, 13), PAIR(1, 8), PAIR(13, 0), PAIR(1, 6), PAIR(3, 6),
     PAIR(13, 1), PAIR(10, 1), PAIR(7, 1), PAIR(7, 6),
     PAIR(2, 5), PAIR(10, 5), PAIR(11, 5), PAIR(4, 5), PAIR(12, 5), PAIR(15, 5), PAIR(11, 5),
     PAIR(13, 5), PAIR(2, 5), PAIR(13, 5), PAIR(14, 5)}
};
/* With one color there are only normal (7), bright (15), underlined (1), both (9) and dark on light (0x70). What is dark on light
   can't be bright or underlined too. The user's color scheme changes nothing here. */
enum { NORMAL = 0x07, BRIGHT = 0x0F, LETTER = 0x09, UNDERLINED = 0x01, LIGHT = 0x70 };
static const uint8_t one_color[COLOR_USES] = {
    NORMAL, LIGHT, NORMAL, NORMAL, NORMAL, LIGHT, NORMAL, LETTER,
    LIGHT, LIGHT, LIGHT, NORMAL, LIGHT, LETTER, LIGHT,
    NORMAL, NORMAL, NORMAL, NORMAL, NORMAL, NORMAL,
    NORMAL, NORMAL, NORMAL, NORMAL,
    NORMAL, NORMAL, BRIGHT, BRIGHT, BRIGHT, UNDERLINED, UNDERLINED,
    BRIGHT, BRIGHT, BRIGHT, BRIGHT
};
static int chosen;
Palette active_palette;
uint8_t color_attributes, color_inherited = 3;

/* Only the chosen screen tables remain in memory between boxes. */
void colors_install(const uint8_t rgb[16][3], const uint8_t choices[2][COLOR_USES]) {
    memcpy(wanted_colors, rgb, sizeof wanted_colors);
    memcpy(pairs, choices, sizeof pairs);
}

void colors_choose(int kind) { chosen = kind; }

int color_is_single(void) { return chosen == ONE_COLOR; }

Colors color_for(int use) { return color_is_single() ? one_color[use] : pairs[chosen][use]; }

Colors color_solid(int use) { return color_is_single() ? LIGHT : color_for(use); }

Colors color_entry(int use) { return color_is_single() ? UNDERLINED : color_for(use); }

Colors color_reversed(Colors colors) {
    return (Colors)((colors & ~0xFF) | (colors >> 4 & 15) | (colors & 15) << 4);
}

int color_has_desk(void) {
    enum { CLEAR_DIFFERENCE = 36 }; /* Of 255, in red, green or blue. */
    const int page = color_for(COLOR_PAGE) >> 4 & 15;
    int part;
    if (color_attributes || !page || color_is_single()) return 0;
    if (!chosen) return 1;
    for (part = 0; part < 3; ++part) if (wanted_colors[page][part] - wanted_colors[0][part] >= CLEAR_DIFFERENCE) return 1;
    return 0;
}
