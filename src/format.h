#ifndef EP_FORMAT_H
#define EP_FORMAT_H
/* What Word's format bytes say, one property at a time. A property is a number: 0 or 1 for off and on,
   twips (1440 to the inch) for paragraph measurements. */
#include "document.h"

enum { FONT_NUMBER, SIZE_HALF_POINTS, BOLD, ITALIC, UNDERLINE, DOUBLE_UNDERLINE, STRIKE, CAPITALS, SMALL_CAPITALS,
       HIDDEN, RAISED_HALF_POINTS, /* Below zero is lowered. */
       LETTER_PROPERTIES };
enum { ALIGNMENT, INDENT_LEFT, INDENT_RIGHT, INDENT_FIRST, LINE_SPACING, SPACE_BEFORE, SPACE_AFTER,
       KEEP_TOGETHER, KEEP_WITH_NEXT, PARAGRAPH_PROPERTIES };
enum { ALIGN_LEFT, ALIGN_CENTER, ALIGN_RIGHT, ALIGN_JUSTIFIED };
enum { SPACING_AUTO = -80, ONE_LINE = 240 };
/* Text that hasn't got one single value; in a change: leave this property alone. */
#define MIXED (-100000)
/* A list of new values has room for either kind. */
enum { MOST_PROPERTIES = 11 };

int letter_property(const uint8_t *bytes, size_t length, int property);
int paragraph_property(const uint8_t *bytes, size_t length, int property);
int letter_property_allowed(int property, int value);
int paragraph_property_allowed(int property, int value);
/* The number of a format with the changed values, added to its table if new; -1 when there is no
   memory. All other bytes stay as they are. */
int letter_format_changed(Document *document, unsigned format, const int *values);
int paragraph_format_changed(Document *document, unsigned format, const int *values);
int format_uses_style(const FormatTable *table, unsigned format); /* 1 if a style sheet decides its looks. */

/* Measurements as people write them: 1.5", 2 cm, 12 pt, 1.5 li. `usual_unit` ("in", "cm", "pt" or "li")
   goes with a bare number. Returns 0 if it can't be read. */
int measurement_read(const char *text, const char *usual_unit, int *twips);
/* Room for at least 16 letters. Inches keep every twip; points do too. */
void inches_write(char *text, int twips);
void points_write(char *text, int twips);
#endif
