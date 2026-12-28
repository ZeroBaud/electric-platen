/* Reads and changes single properties in Word's format bytes.
 * Source: Microsoft Word 5.0 (PC) Binary File Format, 19 May 1989, appendices CHP and PAP. */
#include "properties.h"
#include <string.h>

enum { STYLED = 1 };

/* Where a letter property is kept: which byte, which bits of it, and how far left they stand. */
typedef struct { uint8_t place, mask, shift; } BitField;
static const BitField letter_fields[LETTER_PROPERTIES] = {
    {1, 0xFC, 2}, /* Font. */
    {2, 0xFF, 0}, /* Size. */
    {1, 0x01, 0}, /* Bold. */
    {1, 0x02, 1}, /* Italic. */
    {3, 0x01, 0}, /* Underline. */
    {3, 0x04, 2}, /* Double underline. */
    {3, 0x02, 1}, /* Strikethrough. */
    {3, 0x30, 4}, /* All capitals and small capitals share two bits. */
    {3, 0x30, 4},
    {3, 0x80, 7}, /* Hidden. */
    {5, 0xFF, 0}  /* Raised or lowered. */
};
enum { ALL_CAPITALS_BITS = 1, SMALL_CAPITALS_BITS = 3 };

/* Where a paragraph's measurements are kept, two bytes each, from INDENT_LEFT to SPACE_AFTER. */
static const uint8_t measurement_places[] = {6, 4, 8, 10, 12, 14};

/* The value of a byte that Word left out at the end of a letter's format: 12 points, all else off. */
static uint8_t letter_byte(const uint8_t *bytes, size_t length, size_t place) {
    if (place < length) return bytes[place];
    return place == 2 ? 24 : 0;
}

/* The same for a paragraph. Word's own plain paragraphs begin with 3C 00 1E (style Normal). */
static uint8_t paragraph_byte(const uint8_t *bytes, size_t length, size_t place) {
    if (place < length) return bytes[place];
    return place == 0 ? 60 : place == 2 ? 30 : place == 10 || place == 20 ? 240 : 0;
}

/* One property of letters, from Word's format bytes. */
int letter_property(const uint8_t *bytes, size_t length, int property) {
    const BitField field = letter_fields[property];
    const int stored = (letter_byte(bytes, length, field.place) & field.mask) >> field.shift;
    if (property == CAPITALS) return stored == ALL_CAPITALS_BITS;
    if (property == SMALL_CAPITALS) return stored == SMALL_CAPITALS_BITS;
    if (property == RAISED_HALF_POINTS && stored >= 128) return stored - 256;
    return stored;
}

/* One property of a paragraph, from Word's format bytes. */
int paragraph_property(const uint8_t *bytes, size_t length, int property) {
    const int flags = paragraph_byte(bytes, length, 1);
    int place;
    long value;
    if (property == ALIGNMENT) return flags & 3;
    if (property == KEEP_TOGETHER) return (flags & 4) != 0;
    if (property == KEEP_WITH_NEXT) return (flags & 8) != 0;
    place = measurement_places[property - INDENT_LEFT];
    value = paragraph_byte(bytes, length, (size_t)place) | (long)paragraph_byte(bytes, length, (size_t)place + 1) << 8;
    if ((property == INDENT_FIRST && value >= 32768L) || (property == LINE_SPACING && value == 65536L + SPACING_AUTO))
        value -= 65536L;
    return (int)value;
}

/* 1 if a property may have such a value. */
int letter_property_allowed(int property, int value) {
    if (property == FONT_NUMBER) return value >= 0 && value <= 63;
    if (property == SIZE_HALF_POINTS) return value >= 1 && value <= 255;
    if (property == RAISED_HALF_POINTS) return value >= -128 && value <= 127;
    return value == 0 || value == 1;
}

/* The same for paragraphs. */
int paragraph_property_allowed(int property, int value) {
    if (property == ALIGNMENT) return value >= 0 && value <= 3;
    if (property == KEEP_TOGETHER || property == KEEP_WITH_NEXT) return value == 0 || value == 1;
    if (property == INDENT_FIRST) return value >= -LONGEST_MEASUREMENT && value <= LONGEST_MEASUREMENT;
    if (property == LINE_SPACING && value == SPACING_AUTO) return 1;
    return value >= 0 && value <= LONGEST_MEASUREMENT;
}

/* Puts a letter property into the bytes. The caller has filled in all bytes that were left out. */
static void set_letter_property(uint8_t *bytes, int property, int value) {
    const BitField field = letter_fields[property];
    int stored = value;
    if (property == CAPITALS) stored = value ? ALL_CAPITALS_BITS : 0;
    if (property == SMALL_CAPITALS) stored = value ? SMALL_CAPITALS_BITS : 0;
    bytes[field.place] = (uint8_t)((bytes[field.place] & ~field.mask) | ((unsigned)stored << field.shift & field.mask));
}

/* The same for a paragraph. */
static void set_paragraph_property(uint8_t *bytes, int property, int value) {
    int place;
    if (property == ALIGNMENT) bytes[1] = (uint8_t)((bytes[1] & ~3) | value);
    else if (property == KEEP_TOGETHER) bytes[1] = (uint8_t)((bytes[1] & ~4) | (value ? 4 : 0));
    else if (property == KEEP_WITH_NEXT) bytes[1] = (uint8_t)((bytes[1] & ~8) | (value ? 8 : 0));
    else {
        place = measurement_places[property - INDENT_LEFT];
        bytes[place] = (uint8_t)((unsigned)value & 255);
        bytes[place + 1] = (uint8_t)((unsigned)value >> 8 & 255);
    }
}

/* How many bytes a format needs for a property. */
static size_t bytes_needed(int property, int is_letter) {
    if (is_letter) return (size_t)letter_fields[property].place + 1;
    if (property == ALIGNMENT || property == KEEP_TOGETHER || property == KEEP_WITH_NEXT) return 2;
    return (size_t)measurement_places[property - INDENT_LEFT] + 2;
}

size_t properties_change(uint8_t *bytes, size_t length, const int *values, int is_letter) {
    int property;
    for (property = 0; property < (is_letter ? (int)LETTER_PROPERTIES : (int)PARAGRAPH_PROPERTIES); ++property) {
        const int old = is_letter ? letter_property(bytes, length, property) : paragraph_property(bytes, length, property);
        if (values[property] == MIXED || values[property] == old) continue;
        for (; length < bytes_needed(property, is_letter); ++length)
            bytes[length] = is_letter ? letter_byte(bytes, length, length) : paragraph_byte(bytes, length, length);
        if (is_letter) set_letter_property(bytes, property, values[property]);
        else set_paragraph_property(bytes, property, values[property]);
    }
    return length;
}

int properties_use_style(const uint8_t *bytes, size_t length) { return length > 0 && (bytes[0] & STYLED); }

/* 1 if the text is this unit, in small or capital letters, with spaces around it. */
static int is_unit(const char *text, const char *unit) {
    while (*text == ' ') ++text;
    while (*unit && (*text | 0x20) == (*unit | 0x20)) { ++text; ++unit; }
    while (*text == ' ') ++text;
    return !*text && !*unit;
}

int measurement_read(const char *text, const char *usual_unit, int *twips) {
    /* Twips in one unit, as a fraction: a centimeter is 72000 / 127. */
    static const struct { const char *name; long above, below; } units[] = {
        {"\"", 1440, 1}, {"in", 1440, 1}, {"cm", 72000, 127}, {"pt", 20, 1}, {"li", 240, 1}, {"line", 240, 1}, {"lines", 240, 1}
    };
    long whole = 0, scale = 1;
    int negative = 0, digits = 0, point = 0;
    size_t unit;
    while (*text == ' ') ++text;
    if (*text == '-' || *text == '+') negative = *text++ == '-';
    for (; (*text >= '0' && *text <= '9') || (*text == '.' && !point); ++text) {
        if (*text == '.') { point = 1; continue; }
        ++digits;
        if (scale == 10000) continue; /* Finer than a twip. */
        if (whole > 9999999) return 0;
        whole = whole * 10 + (*text - '0');
        if (point) scale *= 10;
    }
    if (!digits) return 0;
    while (*text == ' ') ++text;
    if (!*text) text = usual_unit;
    for (unit = 0; unit < sizeof units / sizeof *units; ++unit) {
        int64_t result;
        if (!is_unit(text, units[unit].name)) continue;
        result = ((int64_t)whole * units[unit].above + scale * units[unit].below / 2) / ((int64_t)scale * units[unit].below);
        if (result > LONGEST_MEASUREMENT) return 0;
        *twips = negative ? -(int)result : (int)result;
        return 1;
    }
    return 0;
}

/* Writes a number of `scale`ths (a power of ten), without zeros at the end, and then the unit. */
static void decimal_write(char *text, long value, long scale, const char *unit) {
    char digits[12];
    int count = 0;
    long whole = value / scale, rest = value % scale;
    do { digits[count++] = (char)('0' + whole % 10); whole /= 10; } while (whole);
    while (count) *text++ = digits[--count];
    if (rest) *text++ = '.';
    while (rest) {
        scale /= 10;
        *text++ = (char)('0' + rest / scale);
        rest %= scale;
    }
    strcpy(text, unit);
}

void inches_write(char *text, int twips) {
    if (twips < 0) { *text++ = '-'; twips = -twips; }
    decimal_write(text, ((long)twips * 10000 + 720) / 1440, 10000, "\"");
}

void points_write(char *text, int twips) {
    if (twips < 0) { *text++ = '-'; twips = -twips; }
    decimal_write(text, (long)twips * 5, 100, " pt");
}

/* Word 5.0 file format, 19 May 1989, appendix CHP: byte 1 holds bold and italic, byte 3 the rest. */
unsigned letter_look(const uint8_t *bytes, size_t length) {
    const unsigned weight = length > 1 ? bytes[1] : 0;
    const unsigned marks = length > 3 ? bytes[3] : 0;
    unsigned look = 0;
    if (weight & 0x01) look |= LOOK_BOLD;
    if (weight & 0x02) look |= LOOK_ITALIC;
    if (marks & 0x01) look |= LOOK_UNDERLINE;
    if (marks & 0x04) look |= LOOK_DOUBLE_UNDERLINE;
    if (marks & 0x02) look |= LOOK_STRIKE;
    if (marks & 0x80) look |= LOOK_HIDDEN;
    if (marks & 0x10) look |= LOOK_CAPITALS;
    if ((marks & 0x30) == 0x30 || (length > 5 && bytes[5])) look |= LOOK_RAISED_OR_SMALL;
    return look;
}
