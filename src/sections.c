/* Reads and changes section settings.
 * Source: Microsoft Word 5.0 (PC) Binary File Format, 19 May 1989, appendix SEP. The last byte's flags are Word 5.5's. */
#include "sections.h"
#include "paragraph_extras.h"
#include <string.h>

/* Where things are in the bytes. */
enum { AT_STYLE = 0, AT_START = 1, AT_PAGE_HEIGHT = 2, AT_PAGE_WIDTH = 4, AT_FIRST_PAGE = 6, AT_TOP = 8, AT_TEXT_HEIGHT = 10,
       AT_LEFT = 12, AT_COLUMN_WIDTH = 14, AT_FLAGS = 16, AT_COLUMNS = 17, AT_HEADER = 18, AT_FOOTER = 20, AT_GAP = 22,
       AT_GUTTER = 24, AT_NUMBER_TOP = 26, AT_NUMBER_LEFT = 28, AT_LINE_DISTANCE = 30, AT_LINE_INTERVAL = 32, AT_LAST_FLAGS = 33 };
enum { NUMBER_ALIGNMENT_BITS = 0x18 };
enum { FLAG_NUMBERS = 0x40, FLAG_STYLED = 1, FLAG_MIRROR = 0x10, FLAG_LINE_NUMBERS = 0x20, FLAG_END_NOTES = 0x80, FLAG_NUMBER_AT_BOTTOM = 4 };
enum { LEAST_WIDTH = 144, LEAST_HEIGHT = 240, MOST_COLUMNS = 16 };

static const uint8_t usual_section[SECTION_SIZE] = {
    0, 0, 0xE0, 0x3D, 0xD0, 0x2F, 0xFF, 0xFF, 0xA0, 0x05, 0xA0, 0x32, 0x08, 0x07, 0xC0, 0x21, 0, 1,
    0xD0, 0x02, 0x10, 0x3B, 0xD0, 0x02, 0, 0, 0xD0, 0x02, 0xC8, 0x28, 0x40, 0x02, 1, 0
};

/* A number of two bytes, and its opposite. */
static int32_t number_at(const uint8_t *section, int place) { return section[place] | (int32_t)section[place + 1] << 8; }
static void put_number(uint8_t *section, int place, int32_t number) {
    section[place] = (uint8_t)(number & 255);
    section[place + 1] = (uint8_t)(number >> 8 & 255);
}

/* Puts a small number into some bits of a byte. */
static void put_bits(uint8_t *byte, unsigned mask, unsigned value) { *byte = (uint8_t)((*byte & ~mask) | (value & mask)); }

void section_expand(uint8_t *section, const uint8_t *bytes, size_t length) {
    memcpy(section, usual_section, SECTION_SIZE);
    if (length) memcpy(section, bytes, length < SECTION_SIZE ? length : SECTION_SIZE);
}

size_t section_shorten(const uint8_t *section) {
    /* Word writes the rest even when it is usual; only the line number settings and the last flags are left out. */
    enum { USUAL_LENGTH = 30 };
    if (!memcmp(section, usual_section, SECTION_SIZE)) return 0;
    return memcmp(section + USUAL_LENGTH, usual_section + USUAL_LENGTH, SECTION_SIZE - USUAL_LENGTH) ? SECTION_SIZE : USUAL_LENGTH;
}

/* A page measurement. The width of the text is stored for one column, not for the page. */
static int32_t margin(const uint8_t *section, int value) {
    const int32_t columns = section[AT_COLUMNS];
    switch (value) {
    case MARGIN_TOP: return number_at(section, AT_TOP);
    case MARGIN_BOTTOM: return number_at(section, AT_PAGE_HEIGHT) - number_at(section, AT_TOP) - number_at(section, AT_TEXT_HEIGHT);
    case MARGIN_LEFT: return number_at(section, AT_LEFT);
    case MARGIN_RIGHT: return number_at(section, AT_PAGE_WIDTH) - number_at(section, AT_LEFT) - number_at(section, AT_GUTTER) -
        columns * number_at(section, AT_COLUMN_WIDTH) - (columns > 1 ? columns - 1 : 0) * number_at(section, AT_GAP);
    case MARGIN_GUTTER: return number_at(section, AT_GUTTER);
    case MARGIN_MIRROR: return (section[AT_FLAGS] & FLAG_MIRROR) != 0;
    case PAGE_WIDTH: return number_at(section, AT_PAGE_WIDTH);
    default: return number_at(section, AT_PAGE_HEIGHT);
    }
}

/* A setting of Insert > Page Numbers. Word stores the distance from the top even for a number at the bottom. */
static int32_t number_setting(const uint8_t *section, int value) {
    const int is_bottom = (section[AT_LAST_FLAGS] & FLAG_NUMBER_AT_BOTTOM) != 0;
    switch (value) {
    case NUMBER_PLACE: return !(section[AT_FLAGS] & FLAG_NUMBERS) ? 0 : is_bottom ? 2 : 1;
    case NUMBER_DISTANCE: return is_bottom ? number_at(section, AT_PAGE_HEIGHT) - number_at(section, AT_NUMBER_TOP) : number_at(section, AT_NUMBER_TOP);
    case NUMBER_ALIGNMENT: return section[AT_LAST_FLAGS] >> 3 & 3;
    case NUMBER_LEFT: return number_at(section, AT_NUMBER_LEFT);
    case NUMBER_STYLE: return section[AT_START] >> 3 & 7;
    default: return number_at(section, AT_FIRST_PAGE);
    }
}

int section_value_count(int group) {
    return group == MARGIN_SETTINGS ? (int)MARGIN_VALUES : group == NUMBER_SETTINGS ? (int)NUMBER_VALUES : (int)SECTION_VALUES;
}

void section_follow(uint8_t *section, int start) {
    put_bits(section + AT_START, 7, (unsigned)start);
    put_number(section, AT_FIRST_PAGE, SECTION_CONTINUES);
}

int32_t section_setting(const uint8_t *section, int group, int value) {
    if (group == MARGIN_SETTINGS) return margin(section, value);
    if (group == NUMBER_SETTINGS) return number_setting(section, value);
    switch (value) {
    case SECTION_START: return section[AT_START] & 7;
    case SECTION_COLUMNS: return section[AT_COLUMNS];
    case SECTION_GAP: return number_at(section, AT_GAP);
    case SECTION_FIRST_PAGE: return number_at(section, AT_FIRST_PAGE);
    case SECTION_PAGE_STYLE: return section[AT_START] >> 3 & 7;
    case SECTION_LINE_NUMBERS: return (section[AT_FLAGS] & FLAG_LINE_NUMBERS) != 0;
    case SECTION_LINE_RESTART: return section[AT_START] >> 6;
    case SECTION_LINE_INTERVAL: return section[AT_LINE_INTERVAL];
    case SECTION_LINE_DISTANCE: return number_at(section, AT_LINE_DISTANCE);
    default: return (section[AT_FLAGS] & FLAG_END_NOTES) != 0;
    }
}

int32_t header_distance(const uint8_t *section, int is_footer) {
    return is_footer ? number_at(section, AT_PAGE_HEIGHT) - number_at(section, AT_FOOTER) : number_at(section, AT_HEADER);
}

/* Works out the text's height from the wanted margins. */
static int change_height(uint8_t *section, const int32_t *wanted) {
    const int32_t height = wanted[PAGE_HEIGHT] - wanted[MARGIN_TOP] - wanted[MARGIN_BOTTOM];
    if (height < LEAST_HEIGHT || height > 65535L) return PROBLEM_NO_HEIGHT;
    /* Word stores a number at the bottom by its distance from the top; it stays near the bottom. */
    if (section[AT_LAST_FLAGS] & FLAG_NUMBER_AT_BOTTOM) {
        const int32_t place = number_at(section, AT_NUMBER_TOP) + wanted[PAGE_HEIGHT] - number_at(section, AT_PAGE_HEIGHT);
        put_number(section, AT_NUMBER_TOP, place > 0 ? place : 0);
    }
    put_number(section, AT_PAGE_HEIGHT, wanted[PAGE_HEIGHT]);
    put_number(section, AT_TOP, wanted[MARGIN_TOP]);
    put_number(section, AT_TEXT_HEIGHT, height);
    return 1;
}

/* The same for the columns' width. They are equally wide; twips left over go to the right margin. */
static int change_width(uint8_t *section, const int32_t *wanted) {
    const int32_t columns = section[AT_COLUMNS];
    int32_t width;
    if (columns < 1 || columns > MOST_COLUMNS) return PROBLEM_MANY_COLUMNS;
    width = wanted[PAGE_WIDTH] - wanted[MARGIN_LEFT] - wanted[MARGIN_RIGHT] - wanted[MARGIN_GUTTER] - (columns - 1) * number_at(section, AT_GAP);
    if (width < columns * LEAST_WIDTH) return PROBLEM_NO_WIDTH;
    put_number(section, AT_PAGE_WIDTH, wanted[PAGE_WIDTH]);
    put_number(section, AT_LEFT, wanted[MARGIN_LEFT]);
    put_number(section, AT_GUTTER, wanted[MARGIN_GUTTER]);
    put_number(section, AT_COLUMN_WIDTH, width / columns);
    return 1;
}

/* Changes page size and margins. */
static int change_margins(uint8_t *section, const int32_t *values) {
    int32_t wanted[MARGIN_VALUES];
    int value, heights = 0, widths = 0, result = 1;
    for (value = 0; value < MARGIN_VALUES; ++value) {
        const int32_t old = margin(section, value);
        wanted[value] = values[value] == SECTION_MIXED ? old : values[value];
        if (values[value] != SECTION_MIXED && (values[value] < 0 || values[value] > (value == MARGIN_MIRROR ? 1 : 65535L))) return PROBLEM_RANGE;
        if (wanted[value] == old || value == MARGIN_MIRROR) continue;
        if (value == MARGIN_TOP || value == MARGIN_BOTTOM || value == PAGE_HEIGHT) heights = 1; else widths = 1;
    }
    put_bits(section + AT_FLAGS, FLAG_MIRROR, wanted[MARGIN_MIRROR] ? FLAG_MIRROR : 0);
    if (heights) result = change_height(section, wanted);
    if (widths && result == 1) result = change_width(section, wanted);
    return result;
}

/* Divides the text's width among a new number of columns, or with another distance between them. */
static int divide_columns(uint8_t *section, int32_t old_columns, int32_t old_gap) {
    const int32_t columns = section[AT_COLUMNS];
    int32_t width;
    if (old_columns < 1 || old_columns > MOST_COLUMNS) return PROBLEM_MANY_COLUMNS;
    width = old_columns * number_at(section, AT_COLUMN_WIDTH) + (old_columns - 1) * old_gap - (columns - 1) * number_at(section, AT_GAP);
    if (width < columns * LEAST_WIDTH) return PROBLEM_COLUMNS_NO_ROOM;
    put_number(section, AT_COLUMN_WIDTH, width / columns);
    return 1;
}

/* Stores one setting of Format Section. */
static void put_setting(uint8_t *section, int value, int32_t number) {
    const unsigned small = (unsigned)(number & 255);
    switch (value) {
    case SECTION_START: put_bits(section + AT_START, 7, small); break;
    case SECTION_COLUMNS: section[AT_COLUMNS] = (uint8_t)small; break;
    case SECTION_GAP: put_number(section, AT_GAP, number); break;
    case SECTION_FIRST_PAGE: put_number(section, AT_FIRST_PAGE, number); break;
    case SECTION_PAGE_STYLE: put_bits(section + AT_START, 0x38, small << 3); break;
    case SECTION_LINE_NUMBERS: put_bits(section + AT_FLAGS, FLAG_LINE_NUMBERS, small ? FLAG_LINE_NUMBERS : 0); break;
    case SECTION_LINE_RESTART: put_bits(section + AT_START, 0xC0, small << 6); break;
    case SECTION_LINE_INTERVAL: section[AT_LINE_INTERVAL] = (uint8_t)small; break;
    case SECTION_LINE_DISTANCE: put_number(section, AT_LINE_DISTANCE, number); break;
    default: put_bits(section + AT_FLAGS, FLAG_END_NOTES, small ? FLAG_END_NOTES : 0); break;
    }
}

/* Changes what Format Section shows. */
static int change_settings(uint8_t *section, const int32_t *values) {
    static const int32_t largest[SECTION_VALUES] = {4, MOST_COLUMNS, 65535L, 65535L, 4, 1, 2, 255, 65535L, 1};
    const int32_t old_columns = section[AT_COLUMNS], old_gap = number_at(section, AT_GAP);
    int value;
    for (value = 0; value < SECTION_VALUES; ++value) {
        if (values[value] == SECTION_MIXED) continue;
        if (values[value] < (value == SECTION_COLUMNS) || values[value] > largest[value]) return PROBLEM_RANGE;
        put_setting(section, value, values[value]);
    }
    if (section[AT_COLUMNS] == old_columns && number_at(section, AT_GAP) == old_gap) return 1;
    return divide_columns(section, old_columns, old_gap);
}

/* Changes how and where page numbers are printed. */
static int change_numbers(uint8_t *section, const int32_t *values) {
    const int32_t height = number_at(section, AT_PAGE_HEIGHT);
    int32_t largest[NUMBER_VALUES] = {2, 0, 3, 0, 4, 65535L};
    int32_t wanted[NUMBER_VALUES];
    int value, is_bottom;
    largest[NUMBER_DISTANCE] = height;
    largest[NUMBER_LEFT] = number_at(section, AT_PAGE_WIDTH);
    for (value = 0; value < NUMBER_VALUES; ++value) {
        wanted[value] = values[value] == SECTION_MIXED ? number_setting(section, value) : values[value];
        if (values[value] != SECTION_MIXED && (values[value] < 0 || values[value] > largest[value])) return PROBLEM_RANGE;
    }
    is_bottom = wanted[NUMBER_PLACE] ? wanted[NUMBER_PLACE] == 2 : (section[AT_LAST_FLAGS] & FLAG_NUMBER_AT_BOTTOM) != 0;
    put_bits(section + AT_FLAGS, FLAG_NUMBERS, wanted[NUMBER_PLACE] ? FLAG_NUMBERS : 0);
    put_bits(section + AT_LAST_FLAGS, FLAG_NUMBER_AT_BOTTOM, is_bottom ? FLAG_NUMBER_AT_BOTTOM : 0);
    put_bits(section + AT_LAST_FLAGS, NUMBER_ALIGNMENT_BITS, (unsigned)wanted[NUMBER_ALIGNMENT] << 3);
    put_number(section, AT_NUMBER_TOP, is_bottom ? height - wanted[NUMBER_DISTANCE] : wanted[NUMBER_DISTANCE]);
    put_number(section, AT_NUMBER_LEFT, wanted[NUMBER_LEFT]);
    put_bits(section + AT_START, 0x38, (unsigned)wanted[NUMBER_STYLE] << 3);
    put_number(section, AT_FIRST_PAGE, wanted[NUMBER_START]);
    return 1;
}

int section_change(uint8_t *section, int group, const int32_t *values) {
    const int count = section_value_count(group);
    uint8_t changed[SECTION_SIZE];
    int value, result;
    for (value = 0; value < count && values[value] == SECTION_MIXED; ++value) {}
    if (value == count) return 1;
    if (section[AT_STYLE] & FLAG_STYLED) return PROBLEM_SECTION_STYLED;
    memcpy(changed, section, SECTION_SIZE);
    result = group == MARGIN_SETTINGS ? change_margins(changed, values) :
        group == NUMBER_SETTINGS ? change_numbers(changed, values) : change_settings(changed, values);
    if (result == 1) memcpy(section, changed, SECTION_SIZE);
    return result;
}
