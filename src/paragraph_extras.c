/* Reads and changes tab stops, borders, positions and headers in a paragraph's format bytes.
 * Source: Microsoft Word 5.0 (PC) Binary File Format, 19 May 1989, appendix PAP. Inside and outside are as Word 5.5 writes them. */
#include "paragraph_extras.h"
#include <string.h>

enum { AT_FLAGS = 1, AT_BORDER = 16, AT_SIDES = 17, AT_SHADING = 18, AT_FROM = 19, AT_DISTANCE = 20, AT_TABS = 22, TAB_SIZE = 4,
       AT_ACROSS = 102, AT_DOWN = 104, AT_WIDTH = 106, POSITION_SIZE = 108, HEADER_SIZE = 17 };
enum { AT_MARGIN = 0x20 /* In AT_FLAGS: a header lines up with the margin, not with the edge of the paper. */,
       IS_FOOTER = 1, ON_ODD = 2, ON_EVEN = 4, ON_FIRST = 8, ON_PAGES = 14, HEADER_BITS = 15 };
enum { IN_LINE = -70, SOME_SIDES = 2 };

/* A paragraph's byte. For one that was left out: Word's own plain paragraphs begin with 3C 00 1E, have single spacing and
   1/6 inch around a frame, and stand at the left, in line, as wide as a column. */
static unsigned byte_at(const uint8_t *bytes, size_t length, size_t place) {
    static const uint8_t usual_position[] = {0xB0, 0xFF, 0xBA, 0xFF, 0xA6, 0xFF};
    if (place < length) return bytes[place];
    if (place == 0) return 60;
    if (place == 2) return 30;
    if (place == 10 || place == AT_DISTANCE) return 240;
    return place >= AT_ACROSS && place < POSITION_SIZE ? usual_position[place - AT_ACROSS] : 0;
}

unsigned paragraph_usual_byte(size_t place) { return byte_at(NULL, 0, place); }

/* Fills in bytes that were left out, up to a length. Returns the new length. */
static size_t extend(uint8_t *bytes, size_t length, size_t wanted) {
    for (; length < wanted; ++length) bytes[length] = (uint8_t)byte_at(bytes, length, length);
    return length;
}

/* A number of two bytes. */
static unsigned word_at(const uint8_t *bytes, size_t length, size_t place) {
    return byte_at(bytes, length, place) | byte_at(bytes, length, place + 1) << 8;
}

/* ---- Borders ---- */

/* One value of a paragraph's border, by its BORDER_ or SHADING_ number. */
static int border(const uint8_t *bytes, size_t length, int value) {
    const unsigned type = byte_at(bytes, length, AT_BORDER) >> 4 & 3, sides = byte_at(bytes, length, AT_SIDES);
    switch (value) {
    case BORDER_TYPE: return (int)type;
    case BORDER_STYLE: return (int)(byte_at(bytes, length, AT_BORDER) >> 6);
    case BORDER_SHADING: return (int)(byte_at(bytes, length, AT_SHADING) & 127);
    case BORDER_COLOR: return (int)(sides >> 4 & 7);
    case SHADING_COLOR: return (int)(byte_at(bytes, length, AT_FROM) >> 4 & 7);
    default: return type == 1 ? 1 : type == SOME_SIDES ? (int)(sides >> (value - BORDER_LEFT) & 1) : 0; /* A box has all four. */
    }
}

/* Changes some bits, and fills in bytes only as far as that needs. Returns the new length. */
static size_t put_bits(uint8_t *bytes, size_t length, size_t place, unsigned mask, int value) {
    if ((byte_at(bytes, length, place) & mask) == (unsigned)value) return length;
    length = extend(bytes, length, place + 1);
    bytes[place] = (uint8_t)((bytes[place] & ~mask) | (unsigned)value);
    return length;
}

/* Taking one side off a box leaves the other three. */
static size_t change_borders(uint8_t *bytes, size_t length, const int *values) {
    const int old_type = border(bytes, length, BORDER_TYPE);
    int sides = 0, side_changed = 0, side;
    for (side = BORDER_LEFT; side <= BORDER_BELOW; ++side) {
        const int old = border(bytes, length, side);
        if (values[side] != MIXED && values[side] != old) side_changed = 1;
        if (values[side] == MIXED ? old : values[side]) sides |= 1 << (side - BORDER_LEFT);
    }
    if (values[BORDER_TYPE] != MIXED) length = put_bits(bytes, length, AT_BORDER, 0x30, values[BORDER_TYPE] << 4);
    if (values[BORDER_STYLE] != MIXED) length = put_bits(bytes, length, AT_BORDER, 0xC0, values[BORDER_STYLE] << 6);
    if (side_changed || (values[BORDER_TYPE] == SOME_SIDES && old_type != SOME_SIDES)) {
        length = put_bits(bytes, length, AT_SIDES, 15, sides);
        if (values[BORDER_TYPE] == MIXED || values[BORDER_TYPE] == SOME_SIDES) length = put_bits(bytes, length, AT_BORDER, 0x30, SOME_SIDES << 4);
    }
    if (values[BORDER_SHADING] != MIXED) length = put_bits(bytes, length, AT_SHADING, 127, values[BORDER_SHADING]);
    if (values[BORDER_COLOR] != MIXED) length = put_bits(bytes, length, AT_SIDES, 0x70, values[BORDER_COLOR] << 4);
    if (values[SHADING_COLOR] != MIXED) length = put_bits(bytes, length, AT_FROM, 0x70, values[SHADING_COLOR] << 4);
    return length;
}

/* 1 if all values are ones Word knows. */
static int borders_allowed(const int *values) {
    static const uint8_t largest[BORDER_VALUES] = {2, 3, 1, 1, 1, 1, 100, 7, 7};
    int value;
    for (value = 0; value < BORDER_VALUES; ++value)
        if (values[value] != MIXED && (values[value] < 0 || values[value] > largest[value])) return 0;
    return 1;
}

/* ---- Position ---- */

/* Where a position's number is stored. */
static size_t position_place(int value) {
    return value == POSITION_ACROSS ? AT_ACROSS : value == POSITION_DOWN ? AT_DOWN : value == POSITION_WIDTH ? AT_WIDTH : AT_DISTANCE;
}

/* One value of a paragraph's position on the page, by its POSITION_ number. */
static int position(const uint8_t *bytes, size_t length, int value) {
    if (value == POSITION_ACROSS_FROM) return (int)(byte_at(bytes, length, AT_FROM) >> 2 & 3);
    if (value == POSITION_DOWN_FROM) return (int)(byte_at(bytes, length, AT_FROM) & 3);
    return (int16_t)word_at(bytes, length, position_place(value));
}

int position_allowed(int value, int number) {
    if (value == POSITION_ACROSS_FROM) return number >= 0 && number <= 2;
    if (value == POSITION_DOWN_FROM) return number >= 0 && number <= 1;
    if (number >= 0) return 1;
    if (value == POSITION_ACROSS) return number >= -84 && number <= -80;
    if (value == POSITION_DOWN) return number >= -73 && number <= IN_LINE;
    return value == POSITION_WIDTH && number >= -93 && number <= -90;
}

int is_positioned(const uint8_t *bytes, size_t length) {
    if (length < POSITION_SIZE || properties_use_style(bytes, length) || (bytes[AT_BORDER] & HEADER_BITS)) return 0;
    return position(bytes, length, POSITION_DOWN) != IN_LINE;
}

/* Returns the new length or a PROBLEM_. */
static int change_position(uint8_t *bytes, size_t length, const int *values) {
    int value;
    for (value = 0; value < POSITION_VALUES; ++value)
        if (values[value] != MIXED && !position_allowed(value, values[value])) return PROBLEM_RANGE;
    if (byte_at(bytes, length, AT_BORDER) & HEADER_BITS) return PROBLEM_IS_HEADER;
    for (value = 0; value < POSITION_VALUES; ++value) {
        if (values[value] == MIXED || values[value] == position(bytes, length, value)) continue;
        length = extend(bytes, length, POSITION_SIZE); /* Word stores a position whole. */
        if (value == POSITION_ACROSS_FROM) length = put_bits(bytes, length, AT_FROM, 12, values[value] << 2);
        else if (value == POSITION_DOWN_FROM) length = put_bits(bytes, length, AT_FROM, 3, values[value]);
        else {
            const size_t place = position_place(value);
            bytes[place] = (uint8_t)((unsigned)values[value] & 255);
            bytes[place + 1] = (uint8_t)((unsigned)values[value] >> 8 & 255);
        }
    }
    return (int)length;
}

/* ---- Headers and footers ---- */

/* One value that makes a paragraph a header or footer, by its HEADER_ number. */
static int header(const uint8_t *bytes, size_t length, int value) {
    const unsigned flags = byte_at(bytes, length, AT_BORDER) & HEADER_BITS;
    switch (value) {
    case HEADER_KIND: return !flags ? 0 : flags & IS_FOOTER ? 2 : 1;
    case HEADER_FIRST: return (flags & ON_FIRST) != 0;
    case HEADER_ODD: return (flags & ON_ODD) != 0;
    case HEADER_EVEN: return (flags & ON_EVEN) != 0;
    default: return flags && !(byte_at(bytes, length, AT_FLAGS) & AT_MARGIN);
    }
}

/* The flags of a header after a change, or a PROBLEM_. */
static int header_flags(int flags, const int *values) {
    static const uint8_t bits[] = {ON_FIRST, ON_ODD, ON_EVEN};
    const int kind = values[HEADER_KIND] != MIXED ? values[HEADER_KIND] : !flags ? 0 : flags & IS_FOOTER ? 2 : 1;
    int page;
    if (!kind) return 0;
    /* A new one is on all pages if none were chosen. */
    if (!flags && values[HEADER_KIND] != MIXED && values[HEADER_FIRST] == MIXED && values[HEADER_ODD] == MIXED && values[HEADER_EVEN] == MIXED)
        flags = ON_PAGES;
    flags = (flags & ~IS_FOOTER) | (kind == 2 ? IS_FOOTER : 0);
    for (page = 0; page < 3; ++page)
        if (values[HEADER_FIRST + page] != MIXED) flags = (flags & ~bits[page]) | (values[HEADER_FIRST + page] ? bits[page] : 0);
    return flags & ON_PAGES ? flags : PROBLEM_NO_PAGES;
}

/* Returns the new length or a PROBLEM_. A new header lines up with the margin, as in Word; one there already stays. */
static int change_header(uint8_t *bytes, size_t length, const int *values) {
    const int before = (int)(byte_at(bytes, length, AT_BORDER) & HEADER_BITS), was_from_edge = header(bytes, length, HEADER_FROM_EDGE);
    const int flags = header_flags(before, values);
    int at_margin;
    if (flags < 0) return flags;
    if (!flags) at_margin = 0;
    else if (values[HEADER_FROM_EDGE] != MIXED) at_margin = !values[HEADER_FROM_EDGE];
    else at_margin = !before || !was_from_edge;
    if (flags == before && (!flags || at_margin == !was_from_edge)) return (int)length;
    length = extend(bytes, length, HEADER_SIZE);
    bytes[AT_BORDER] = (uint8_t)((bytes[AT_BORDER] & ~HEADER_BITS) | flags);
    bytes[AT_FLAGS] = (uint8_t)((bytes[AT_FLAGS] & ~AT_MARGIN) | (at_margin ? AT_MARGIN : 0));
    return (int)length;
}

/* ---- Tab stops ---- */

/* Copies the stored stops, four bytes each: place, flags, and a byte that isn't used. Returns how many or a PROBLEM_. */
static int copy_stops(const uint8_t *bytes, size_t length, uint8_t *stops) {
    int count = 0, other;
    size_t part;
    for (;; ++count) {
        const size_t place = AT_TABS + (size_t)count * TAB_SIZE;
        const unsigned twips = word_at(bytes, length, place);
        if (!twips) return count;
        if (count == MOST_TAB_STOPS) return PROBLEM_TABS_DAMAGED;
        for (other = 0; other < count; ++other) if (word_at(stops, MOST_TAB_STOPS * TAB_SIZE, (size_t)other * TAB_SIZE) == twips) return PROBLEM_TABS_DAMAGED;
        for (part = 0; part < TAB_SIZE; ++part) stops[(size_t)count * TAB_SIZE + part] = (uint8_t)byte_at(bytes, length, place + part);
    }
}

/* The number of the stop at a place, or -1. */
static int find_stop(const uint8_t *stops, int count, int twips) {
    int number;
    for (number = 0; number < count; ++number)
        if ((stops[number * TAB_SIZE] | (unsigned)stops[number * TAB_SIZE + 1] << 8) == (unsigned)twips) return number;
    return -1;
}

/* Takes a stop out of the list. Returns how many are left. */
static int remove_stop(uint8_t *stops, int count, int number) {
    memmove(stops + number * TAB_SIZE, stops + (number + 1) * TAB_SIZE, (size_t)(count - number - 1) * TAB_SIZE);
    return count - 1;
}

/* Sets or moves a stop, which keeps the flags nobody asked about. Returns how many there are now, or a PROBLEM_. */
static int set_stop(uint8_t *stops, int count, const int *values) {
    const int place = values[TAB_PLACE], source = values[TAB_BEFORE] == MIXED ? place : values[TAB_BEFORE];
    const int found = find_stop(stops, count, source);
    uint8_t stop[TAB_SIZE] = {0, 0, 0, 0};
    int slot;
    if (source != place && find_stop(stops, count, place) >= 0) return PROBLEM_TAB_TAKEN;
    if (found >= 0) memcpy(stop, stops + found * TAB_SIZE, TAB_SIZE);
    stop[0] = (uint8_t)(place & 255);
    stop[1] = (uint8_t)(place >> 8);
    if (values[TAB_KIND] != MIXED) stop[2] = (uint8_t)((stop[2] & ~7) | values[TAB_KIND]);
    if (values[TAB_LEADER] != MIXED) stop[2] = (uint8_t)((stop[2] & ~24) | values[TAB_LEADER] << 3);
    if (found >= 0 && source == place) {
        memcpy(stops + found * TAB_SIZE, stop, TAB_SIZE);
        return count;
    }
    if (found >= 0) count = remove_stop(stops, count, found);
    if (count >= MOST_TAB_STOPS) return PROBLEM_TABS_FULL;
    for (slot = 0; slot < count && (stops[slot * TAB_SIZE] | (unsigned)stops[slot * TAB_SIZE + 1] << 8) < (unsigned)place; ++slot) {}
    memmove(stops + (slot + 1) * TAB_SIZE, stops + slot * TAB_SIZE, (size_t)(count - slot) * TAB_SIZE);
    memcpy(stops + slot * TAB_SIZE, stop, TAB_SIZE);
    return count + 1;
}

/* 1 if a change of a stop makes sense. */
static int tab_allowed(const int *values) {
    if (values[TAB_ACTION] == TAB_CLEAR_ALL) return 1;
    return values[TAB_PLACE] > 0 && (values[TAB_BEFORE] == MIXED || values[TAB_BEFORE] > 0) &&
        (values[TAB_KIND] == MIXED || (values[TAB_KIND] >= 0 && values[TAB_KIND] <= 3)) &&
        (values[TAB_LEADER] == MIXED || (values[TAB_LEADER] >= 0 && values[TAB_LEADER] <= 3));
}

/* Returns the new length or a PROBLEM_. */
static int change_tab(uint8_t *bytes, size_t length, const int *values) {
    uint8_t stops[MOST_TAB_STOPS * TAB_SIZE], before[MOST_TAB_STOPS * TAB_SIZE];
    int count = copy_stops(bytes, length, stops), old_count = count, found;
    size_t end;
    if (count < 0) return count;
    if (!tab_allowed(values)) return PROBLEM_RANGE;
    memcpy(before, stops, (size_t)count * TAB_SIZE);
    if (values[TAB_ACTION] == TAB_CLEAR_ALL) count = 0;
    else if (values[TAB_ACTION] == TAB_SET) count = set_stop(stops, count, values);
    else if ((found = find_stop(stops, count, values[TAB_PLACE])) >= 0) count = remove_stop(stops, count, found);
    if (count < 0) return count;
    if (count == old_count && !memcmp(stops, before, (size_t)count * TAB_SIZE)) return (int)length;
    end = AT_TABS + (size_t)count * TAB_SIZE;
    length = extend(bytes, length, end + 2); /* A place of 0 ends the list. */
    memcpy(bytes + AT_TABS, stops, (size_t)count * TAB_SIZE);
    bytes[end] = bytes[end + 1] = 0;
    return (int)length;
}

int tab_stops(const uint8_t *bytes, size_t length, TabStop *stops) {
    uint8_t stored[MOST_TAB_STOPS * TAB_SIZE];
    const int count = copy_stops(bytes, length, stored);
    int number;
    for (number = 0; number < count; ++number) {
        const uint8_t *stop = stored + number * TAB_SIZE;
        stops[number].place = (int)(stop[0] | (unsigned)stop[1] << 8);
        stops[number].kind = stop[2] & 7;
        stops[number].leader = stop[2] >> 3 & 3;
    }
    return count;
}

/* ---- All kinds ---- */

int paragraph_extra(const uint8_t *bytes, size_t length, int kind, int value) {
    if (kind == CHANGE_BORDERS) return border(bytes, length, value);
    if (kind == CHANGE_POSITION) return position(bytes, length, value);
    if (kind == CHANGE_HEADER) return header(bytes, length, value);
    return paragraph_property(bytes, length, value);
}

int paragraph_change(uint8_t *bytes, size_t length, const FormatChange *change) {
    switch (change->kind) {
    case CHANGE_BORDERS: return borders_allowed(change->values) ? (int)change_borders(bytes, length, change->values) : PROBLEM_RANGE;
    case CHANGE_POSITION: return change_position(bytes, length, change->values);
    case CHANGE_HEADER: return change_header(bytes, length, change->values);
    case CHANGE_TAB: return change_tab(bytes, length, change->values);
    default: return (int)properties_change(bytes, length, change->values, 0);
    }
}
