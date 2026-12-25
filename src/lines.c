/* Breaks a paragraph into screen lines for Draft view. */
#include "lines.h"
#include "format.h"

/* A column is a tenth of an inch; Word measures in twips, 1440 to the inch. */
enum { TWIPS_PER_COLUMN = 144, COLUMNS_PER_TAB = 5, NARROWEST_LINE = 10 };

/* Twips to the nearest whole column. */
static int columns_from(int twips) {
    return twips < 0 ? -((-twips + TWIPS_PER_COLUMN / 2) / TWIPS_PER_COLUMN)
                     : (twips + TWIPS_PER_COLUMN / 2) / TWIPS_PER_COLUMN;
}

static int within(int value, int lowest, int highest) {
    return value < lowest ? lowest : value > highest ? highest : value;
}

/* Finds a line's first column and the column where it must stop. */
static void find_edges(const Document *document, const Paragraph *paragraph, int first_line, int columns,
                       int *left_edge, int *right_edge) {
    size_t length;
    const uint8_t *bytes = format_bytes(&document->paragraph_formats, paragraph->paragraph_format, &length);
    int left = paragraph_property(bytes, length, INDENT_LEFT);
    if (first_line) left += paragraph_property(bytes, length, INDENT_FIRST);
    /* A very deep indent still leaves room for some text. */
    *left_edge = within(columns_from(left), 0, columns - NARROWEST_LINE);
    *right_edge = within(columns - columns_from(paragraph_property(bytes, length, INDENT_RIGHT)), *left_edge + NARROWEST_LINE, columns);
}

int column_after(uint32_t letter, int column) {
    if (letter == LETTER_TAB) return (column / COLUMNS_PER_TAB + 1) * COLUMNS_PER_TAB;
    return letter == LETTER_SOFT_HYPHEN ? column : column + 1;
}

/* Cuts one line off the text, as if it were aligned left. */
static TextLine left_line_from(const Document *document, const Paragraph *paragraph, size_t start, int columns) {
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

/* Moves a centered or right-aligned line to the right by the room it leaves. A line with a tab stays, since
   its tab stops wouldn't move along; a justified one is shown aligned left. */
static void align_line(const Document *document, const Paragraph *paragraph, int columns, TextLine *line) {
    size_t length, letter_size, place;
    const uint8_t *bytes = format_bytes(&document->paragraph_formats, paragraph->paragraph_format, &length);
    const int alignment = paragraph_property(bytes, length, ALIGNMENT);
    int left_edge, right_edge, column = line->indent, text_end = line->indent;
    if (alignment != ALIGN_CENTER && alignment != ALIGN_RIGHT) return;
    for (place = line->start; place < line->end; place += letter_size) {
        const uint32_t letter = letter_at(paragraph_text(paragraph), paragraph->text_length, place, &letter_size);
        if (letter == LETTER_TAB || letter == LETTER_BREAK) return;
        column = column_after(letter, column);
        if (letter != ' ') text_end = column;
    }
    find_edges(document, paragraph, line->start == 0, columns, &left_edge, &right_edge);
    if (text_end < right_edge) line->indent += (right_edge - text_end) / (alignment == ALIGN_CENTER ? 2 : 1);
}

TextLine line_from(const Document *document, const Paragraph *paragraph, size_t start, int columns) {
    TextLine line = left_line_from(document, paragraph, start, columns);
    align_line(document, paragraph, columns, &line);
    return line;
}
