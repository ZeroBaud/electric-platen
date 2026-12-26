#ifndef EP_SECTIONS_H
#define EP_SECTIONS_H
/* The settings of a section, in the 34 bytes Word has for them. Bytes left out at the end have their usual value. */
#include <stddef.h>
#include <stdint.h>

enum { SECTION_SIZE = 34 };
/* Measurements are in twips and can need 16 bits without a sign, so section values are 32 bits wide. */
#define SECTION_MIXED (-0x7FFFFFFFL)
enum { MARGIN_TOP, MARGIN_BOTTOM, MARGIN_LEFT, MARGIN_RIGHT, MARGIN_GUTTER, MARGIN_MIRROR, PAGE_WIDTH, PAGE_HEIGHT, MARGIN_VALUES };
enum { SECTION_START /* 0 same page, 1 new column, 2 new, 3 odd, 4 even page */, SECTION_COLUMNS, SECTION_GAP,
       SECTION_FIRST_PAGE /* 65535 goes on counting */, SECTION_PAGE_STYLE, SECTION_LINE_NUMBERS, SECTION_LINE_RESTART,
       SECTION_LINE_INTERVAL, SECTION_LINE_DISTANCE, SECTION_END_NOTES, SECTION_VALUES };
/* Insert > Page Numbers. The distance is from the edge the number is at; the alignment is as Word stores it: 0 from the left
   edge, 1 right margin, 2 center, 3 left margin. */
enum { NUMBER_PLACE /* 0 none, 1 top, 2 bottom */, NUMBER_DISTANCE, NUMBER_ALIGNMENT, NUMBER_LEFT, NUMBER_STYLE, NUMBER_START, NUMBER_VALUES };
/* Which of these groups the functions below, and those of edit.h, work on. */
enum { SECTION_SETTINGS, MARGIN_SETTINGS, NUMBER_SETTINGS };
enum { MOST_SECTION_VALUES = SECTION_VALUES };
enum { SECTION_CONTINUES = 65535L };

void section_expand(uint8_t *section, const uint8_t *bytes, size_t length); /* To all SECTION_SIZE bytes. */
size_t section_shorten(const uint8_t *section); /* How many of them Word stores; 0 for a usual section. */
int section_value_count(int group);
int32_t section_setting(const uint8_t *section, int group, int value);
/* Changes the settings that aren't SECTION_MIXED. Returns 1, or a PROBLEM_ of paragraph_extras.h with nothing changed. */
int section_change(uint8_t *section, int group, const int32_t *values);
/* Makes a section one that follows another: with this SECTION_START, and its page numbers going on. */
void section_follow(uint8_t *section, int start);
/* The distance of headers from the top edge, or of footers from the bottom edge. */
int32_t header_distance(const uint8_t *section, int is_footer);
#endif
