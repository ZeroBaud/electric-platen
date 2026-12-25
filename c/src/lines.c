/* Breaks a paragraph into screen lines for Draft view. */
#include "lines.h"

/* A column is a tenth of an inch; Word measures in twips, 1440 to the inch. */
enum { TWIPS_PER_COLUMN = 144, COLUMNS_PER_TAB = 5, NARROWEST_LINE = 10 };

/* A 16-bit measurement from a paragraph's format; bytes that were left out are zero. */
static int measurement(const uint8_t *bytes, size_t length, size_t place) {
    const int low = place < length ? bytes[place] : 0;
    const int high = place + 1 < length ? bytes[place + 1] : 0;
    return low | high << 8;
}

/* Twips to the nearest whole column. */
static int columns_from(int twips) {
    return twips < 0 ? -((-twips + TWIPS_PER_COLUMN / 2) / TWIPS_PER_COLUMN)
                     : (twips + TWIPS_PER_COLUMN / 2) / TWIPS_PER_COLUMN;
}

static int within(int value, int lowest, int highest) {
    return value < lowest ? lowest : value > highest ? highest : value;
}

/* Finds a line's first column and the column where it must stop. Word 5.0 file format, 19 May 1989,
   appendix PAP: right indent at byte 4, left at 6, the first line's extra indent (signed) at 8. */
static void find_edges(const Document *document, const Paragraph *paragraph, int first_line, int columns,
                       int *left_edge, int *right_edge) {
    size_t length;
    const uint8_t *bytes = format_bytes(&document->paragraph_formats, paragraph->paragraph_format, &length);
    int left = measurement(bytes, length, 6);
    int extra = measurement(bytes, length, 8);
    if (extra >= 32768) extra -= 65536;
    if (first_line) left += extra;
    /* A very deep indent still leaves room for some text. */
    *left_edge = within(columns_from(left), 0, columns - NARROWEST_LINE);
    *right_edge = within(columns - columns_from(measurement(bytes, length, 4)), *left_edge + NARROWEST_LINE, columns);
}

int column_after(uint32_t letter, int column) {
    if (letter == LETTER_TAB) return (column / COLUMNS_PER_TAB + 1) * COLUMNS_PER_TAB;
    return letter == LETTER_SOFT_HYPHEN ? column : column + 1;
}

TextLine line_from(const Document *document, const Paragraph *paragraph, size_t start, int columns) {
    const char *text = paragraph_text(paragraph);
    const size_t length = paragraph->text_length;
    size_t place = start, letter_size;
    size_t word_start = start; /* Where the line can be cut without breaking a word. */
    int column, right_edge;
    TextLine line;
    find_edges(document, paragraph, start == 0, columns, &column, &right_edge);
    line.start = start;
    line.indent = column;
    line.last = 0;
    while (place < length) {
        const uint32_t letter = letter_at(text, length, place, &letter_size);
        const int next_column = column_after(letter, column);
        if (letter == LETTER_NEW_LINE) {
            /* Even at the end of the text an empty line follows, so `last` stays 0. */
            line.end = place;
            line.next = place + letter_size;
            return line;
        }
        if (letter == LETTER_BREAK) {
            /* A break has a line to itself. */
            if (place == start) {
                line.indent = 0;
                place += letter_size;
            }
            line.end = line.next = place;
            line.last = place == length;
            return line;
        }
        if (next_column > right_edge && letter != ' ') {
            /* Spaces may hang over the edge; anything else starts the next line. */
            line.end = line.next = word_start > start ? word_start : place > start ? place : place + letter_size;
            line.last = line.next == length;
            return line;
        }
        place += letter_size;
        column = next_column;
        if (letter == ' ' || letter == '-' || letter == LETTER_TAB) word_start = place;
    }
    line.end = line.next = length;
    line.last = 1;
    return line;
}
