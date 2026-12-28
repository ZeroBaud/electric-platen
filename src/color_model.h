#ifndef EP_COLOR_MODEL_H
#define EP_COLOR_MODEL_H
/* Exact saved colors are independent of screen color numbers. */
#include "colors.h"
typedef uint32_t ColorValue;
typedef struct { ColorValue foreground, background; } PartColor;
enum { PART_TEXT, PART_FRAME, PART_RIBBON, PART_RULER, PART_MENU, PART_MENU_HIGHLIGHT,
       PART_MENU_LETTER, PART_STATUS, PART_MESSAGE, PART_DIALOG, PART_FIELD, PART_DIALOG_HIGHLIGHT,
       PART_HIGHLIGHTED_LETTER, PART_AUTO_BREAK, PART_USER_BREAK, PART_SECTION_BREAK,
       PART_ITALIC, PART_DOUBLE_UNDERLINE, PART_STRIKE, PART_CAPITALS_BASELINE, PART_HIDDEN,
       PART_COMBINATION, PART_BOLD, PART_UNDERLINE, COLOR_PARTS, COLOR_SCHEMES = 23, COLOR_INHERIT = 16 };
/* The colors the user chose. */
typedef struct {
    PartColor parts[COLOR_PARTS];
    uint8_t scheme;          /* The number of the scheme that they began as. */
    uint8_t monochrome;      /* 1 if formatting shows as bold and underline instead of in colors. */
    uint8_t scheme_selected; /* 1 once the user chose a scheme. */
} Palette;
extern Palette active_palette;
void color_scheme(Palette *palette, int scheme);
const char *color_scheme_name(int scheme);
const char *color_scheme_group(int scheme);
const char *color_part_name(int part);
const char *color_part_label(int part);
const char *color_name(ColorValue color, char *text);
ColorValue color_parse(const char *text, ColorValue fallback);
ColorValue color_exact(ColorValue color);
ColorValue color_terminal(int entry);
PartColor color_effective(const Palette *palette, int part);
int color_invisible(const Palette *palette);
int color_hard_to_read(PartColor pair);
int color_contrast(ColorValue first, ColorValue second);
void color_screen(const Palette *palette, ColorValue screen[16]);
uint8_t color_numbers(const ColorValue screen[16], PartColor pair);
void color_apply(const Palette *palette);
void color_load(void);
int color_save(void);
int color_matches(const Palette *palette);
int color_part_use(int part);
/* Copies chosen tables into resident storage; arithmetic remains loaded. */
void colors_install(const uint8_t rgb[16][3], const uint8_t pairs[2][COLOR_USES]);
#endif
