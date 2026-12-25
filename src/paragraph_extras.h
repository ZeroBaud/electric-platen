#ifndef EP_PARAGRAPH_EXTRAS_H
#define EP_PARAGRAPH_EXTRAS_H
/* Tab stops, borders, position on the page, and headers and footers in a paragraph's format bytes. What a change does
 * can depend on what the paragraph has already, so changes are kept as they were asked for. */
#include <stddef.h>
#include <stdint.h>
#include "properties.h"

/* What a change is about, and what its values mean. A value that is MIXED leaves that property alone. */
enum { CHANGE_VALUES, /* The properties of properties.h. */
       CHANGE_BORDERS, CHANGE_POSITION, CHANGE_HEADER, CHANGE_TAB,
       CHANGE_REFERENCE, /* The whole format becomes the one with the number in value 0. */
       CHANGE_STYLES     /* Styles are written out: value 0 is the sheet, 1 the letters of the paragraph's style. See styles.h. */ };
typedef struct { int kind; int values[MOST_PROPERTIES]; } FormatChange;

enum { BORDER_TYPE /* 0 none, 1 box, 2 some sides */, BORDER_STYLE, BORDER_LEFT, BORDER_RIGHT, BORDER_ABOVE, BORDER_BELOW,
       BORDER_SHADING /* Percent. */, BORDER_COLOR, SHADING_COLOR, BORDER_VALUES };
/* Below zero are Word's codes: -80 left, -81 center, -82 right, -83 inside, -84 outside; -70 in line, -71 top, -72 center,
   -73 bottom; width -90 one column, -91 two columns, -92 between margins, -93 as wide as the picture. */
enum { POSITION_ACROSS, POSITION_ACROSS_FROM /* 0 column, 1 margins, 2 page */, POSITION_DOWN, POSITION_DOWN_FROM /* 0 margins, 1 page */,
       POSITION_WIDTH, POSITION_DISTANCE, POSITION_VALUES };
/* HEADER_DISTANCE belongs to the section; only edit_header_footer() changes it. */
enum { HEADER_KIND /* 0 body text, 1 header, 2 footer */, HEADER_FIRST, HEADER_ODD, HEADER_EVEN, HEADER_DISTANCE,
       HEADER_FROM_EDGE, HEADER_VALUES };
/* One stop. TAB_BEFORE is where it stood, if it moves. A kind or leader left MIXED stays as it was, or is 0 for a new stop. */
enum { TAB_ACTION, TAB_PLACE, TAB_BEFORE, TAB_KIND /* 0 left, 1 center, 2 right, 3 decimal */,
       TAB_LEADER /* 0 none, 1 dots, 2 dashes, 3 line */, TAB_VALUES };
enum { TAB_SET, TAB_CLEAR, TAB_CLEAR_ALL };

typedef struct { int place, kind, leader; } TabStop; /* Kind and leader are MIXED if paragraphs differ or some lack it. */
enum { MOST_TAB_STOPS = 19 }; /* Of one paragraph. */

/* Why a change isn't possible. They go with the EDIT_ results of edit.h. */
enum { PROBLEM_TABS_FULL = -10, PROBLEM_TAB_TAKEN = -11, PROBLEM_TABS_DAMAGED = -12, PROBLEM_NO_PAGES = -13,
       PROBLEM_IS_HEADER = -14, PROBLEM_NOT_HEADER = -15, PROBLEM_LAST_EMPTY = -16, PROBLEM_HEADER_DISTANCE = -17,
       PROBLEM_NO_HEIGHT = -18, PROBLEM_NO_WIDTH = -19, PROBLEM_MANY_COLUMNS = -20, PROBLEM_COLUMNS_NO_ROOM = -21,
       PROBLEM_RANGE = -22, PROBLEM_SECTION_STYLED = -23 };

int paragraph_extra(const uint8_t *bytes, size_t length, int kind, int value); /* Not for CHANGE_TAB or HEADER_DISTANCE. */
int position_allowed(int value, int number);
int is_positioned(const uint8_t *bytes, size_t length); /* 1 if the paragraph has a frame of its own. */
/* Changes a paragraph's bytes, for which there must be room for 255. Returns the new length, or a PROBLEM_ with nothing
   changed. CHANGE_VALUES works too. */
int paragraph_change(uint8_t *bytes, size_t length, const FormatChange *change);
/* Lists a paragraph's own stops in the order Word stored them; returns how many, or PROBLEM_TABS_DAMAGED. */
unsigned paragraph_usual_byte(size_t place); /* What Word takes for a byte left out at the end. */
int tab_stops(const uint8_t *bytes, size_t length, TabStop *stops);
#endif
