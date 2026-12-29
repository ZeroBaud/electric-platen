#ifndef EP_COLORS_H
#define EP_COLORS_H
/* The colors of everything on the screen, by what they are for. */
#include <stdint.h>

/* The low byte is a color byte as on a PC text screen: the letter's color in the low four bits, the background in
   the high four. The LOOK_ bits above it ask for real bold, italic or underlined letters from a screen that has them. */
typedef uint16_t Colors;
enum { LOOK_SHIFT = 8 };

enum { COLOR_PAGE, COLOR_FRAME, COLOR_RIBBON, COLOR_RULER, COLOR_MENU, COLOR_MENU_CHOSEN, COLOR_MENU_GRAYED, COLOR_MENU_LETTER,
       COLOR_MENU_CHOSEN_LETTER, COLOR_STATUS, COLOR_MESSAGE, COLOR_BOX, COLOR_BOX_CHOSEN, COLOR_BOX_LETTER, COLOR_BOX_CHOSEN_LETTER,
       COLOR_FIELD, COLOR_BUTTON, COLOR_CLOSE_MARK, COLOR_SHADOW, COLOR_EDGE_LIGHT, COLOR_EDGE_DARK,
       COLOR_FIELD_SOFT, COLOR_FIELD_ICON, COLOR_FIELD_ACCENT, COLOR_BOX_ACCENT,
       /* On the page: */
       COLOR_RULE, COLOR_PAGE_BREAK, COLOR_SECTION_BREAK, COLOR_BOLD, COLOR_ITALIC, COLOR_UNDERLINE, COLOR_DOUBLE_UNDERLINE,
       COLOR_STRIKE, COLOR_RAISED_OR_SMALL, COLOR_HIDDEN, COLOR_COMBINED, COLOR_USES };

Colors color_for(int use); /* The colors of a part of the screen, by its COLOR_ number. */
Colors color_reversed(Colors colors); /* For selected text. */

/* The sixteen colors that Electric Platen would like, as red, green and blue from 0 to 255. */
extern uint8_t wanted_colors[16][3];
enum { DESK_COLORS = 0x07 }; /* Of the surface around the sheets in Layout view: the first color is the darkest. */
int color_has_desk(void); /* 1 if that looks clearly different from the page. */
extern uint8_t color_attributes, color_inherited; /* Monochrome scheme and inherited bold/underline bits. */
/* What a screen can show: only a PC's usual sixteen colors, the wanted ones, or one color (MDA, Hercules). */
enum { USUAL_COLORS, WANTED_COLORS, ONE_COLOR };
void colors_choose(int kind); /* Each screen file calls this when it opens. */
int color_is_single(void);    /* 1 with ONE_COLOR. */
Colors color_solid(int use);  /* For what only a background shows: a light area with ONE_COLOR, otherwise as color_for(). */
Colors color_entry(int use);  /* For a line to type in, which ONE_COLOR shows underlined, otherwise as color_for(). */
#endif
