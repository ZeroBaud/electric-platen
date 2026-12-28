#ifndef EP_PROPERTIES_H
#define EP_PROPERTIES_H
/* What Word's format bytes say, one property at a time. A property is a number: 0 or 1 for off and on,
   twips (1440 to the inch) for paragraph measurements. */
#include <stddef.h>
#include <stdint.h>

enum { FONT_NUMBER, SIZE_HALF_POINTS, BOLD, ITALIC, UNDERLINE, DOUBLE_UNDERLINE, STRIKE, CAPITALS, SMALL_CAPITALS,
       HIDDEN, RAISED_HALF_POINTS, /* Below zero is lowered. */
       LETTER_PROPERTIES };
enum { ALIGNMENT, INDENT_LEFT, INDENT_RIGHT, INDENT_FIRST, LINE_SPACING, SPACE_BEFORE, SPACE_AFTER,
       KEEP_TOGETHER, KEEP_WITH_NEXT, PARAGRAPH_PROPERTIES };
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT, ALIGN_JUSTIFIED };
enum { SPACING_AUTO = -80, ONE_LINE = 240 };
/* Text that hasn't got one single value; in a change: leave this property alone. */
#define MIXED (-32767)
/* 22 inches, the largest page Word knows. Numbers have 16 bits on DOS. */
enum { LONGEST_MEASUREMENT = 31680 };
/* A list of new values has room for either kind. */
enum { MOST_PROPERTIES = 11 };

/* One property out of a format's bytes. Those that Word left out have their usual value. */
int letter_property(const uint8_t *bytes, size_t length, int property);
int paragraph_property(const uint8_t *bytes, size_t length, int property);
/* 1 if Word can store this value for a property. */
int letter_property_allowed(int property, int value);
int paragraph_property_allowed(int property, int value);
/* Changes a format's own bytes, for which there must be room for 255, and returns their new length. Bytes are only
   added as far as a changed property needs them, so that an untouched format keeps the length Word gave it. */
size_t properties_change(uint8_t *bytes, size_t length, const int *values, int is_letter);
/* How letters look on a text screen: some of these together. */
enum { LOOK_BOLD = 1, LOOK_ITALIC = 2, LOOK_UNDERLINE = 4, LOOK_DOUBLE_UNDERLINE = 8, LOOK_STRIKE = 16, LOOK_HIDDEN = 32,
       LOOK_RAISED_OR_SMALL = 64, LOOK_CAPITALS = 128 /* All or small capitals. */ };
unsigned letter_look(const uint8_t *bytes, size_t length);
int properties_use_style(const uint8_t *bytes, size_t length); /* 1 if a style sheet decides its looks. */

/* Measurements as people write them: 1.5", 2 cm, 12 pt, 1.5 li. `usual_unit` ("in", "cm", "pt" or "li")
   goes with a bare number. Returns 0 if it can't be read. */
int measurement_read(const char *text, const char *usual_unit, int *twips);
/* Room for at least 16 letters. Inches keep every twip; points do too. */
void inches_write(char *text, int twips);
void points_write(char *text, int twips);
#endif
