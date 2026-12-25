/* A constant-memory draft viewer. Positions are paragraph numbers and byte offsets. */
#include "viewer.h"
#include "screen.h"
#include "lines.h"
#include <string.h>

typedef struct { size_t paragraph, start; } Position;

/* Use at least the width promised to the line breaker, even in a tiny terminal. */
static int wrap_width(int columns)
{
    return columns < 10 ? 10 : columns;
}

/* Advance one displayed line, leaving the position unchanged at the end. */
static int forward(const Document *document, Position *position, int columns)
{
    const Paragraph *paragraph = document->paragraphs[position->paragraph];
    const TextLine line = line_from(document, paragraph, position->start, columns);
    if (!line.last && line.next > position->start) {
        position->start = line.next;
        return 1;
    }
    if (position->paragraph + 1 >= document->paragraph_count) return 0;
    ++position->paragraph;
    position->start = 0;
    return 1;
}

/* Find the preceding wrapped line by rescanning only its paragraph. */
static int backward(const Document *document, Position *position, int columns)
{
    Position scan = *position, previous;
    if (!scan.start) {
        if (!scan.paragraph) return 0;
        --scan.paragraph;
        scan.start = 0;
        previous = scan;
        while (forward(document, &scan, columns) && scan.paragraph == previous.paragraph)
            previous = scan;
    } else {
        scan.start = 0;
        previous = scan;
        while (forward(document, &scan, columns) &&
               scan.paragraph == position->paragraph && scan.start < position->start)
            previous = scan;
    }
    *position = previous;
    return 1;
}

/* Give each requested kind of character formatting a distinct ink. */
static uint8_t letter_colors(unsigned look)
{
    int ink = LIGHT_GRAY;
    if (look & LOOK_BOLD) ink = WHITE;
    if (look & LOOK_ITALIC) ink = YELLOW;
    if (look & LOOK_UNDERLINE) ink = LIGHT_CYAN;
    if (look & LOOK_STRIKE) ink = LIGHT_RED;
    if (look & LOOK_HIDDEN) ink = DARK_GRAY;
    return COLORS(ink, BLUE);
}

/* Paint one text line, walking the formatting runs without allocating a lookup. */
static void draw_line(const Document *document, Position position, int row, int columns)
{
    const Paragraph *paragraph = document->paragraphs[position.paragraph];
    const LetterRun *runs = paragraph_runs(paragraph);
    const char *text = paragraph_text(paragraph);
    TextLine line;
    size_t place, run_end = 0, run_number = 0;
    int column;
    line = line_from(document, paragraph, position.start, wrap_width(columns));
    column = line.indent;
    for (place = line.start; place < line.end;) {
        size_t size;
        uint32_t letter = letter_at(text, paragraph->text_length, place, &size);
        uint8_t colors;
        while (run_number < paragraph->run_count && run_end <= place) {
            run_end += runs[run_number].length;
            ++run_number;
        }
        colors = letter_colors(letter_look(document, run_number && run_end > place ?
                                           runs[run_number - 1].format : paragraph->mark_format));
        if (letter == LETTER_BREAK) {
            /* A page break is a single line, a section break a double one. */
            screen_fill(row, 0, columns, paragraph->section ? 0x2550 : 0x2500, COLORS(LIGHT_CYAN, BLUE));
        } else if (letter != LETTER_TAB && letter != LETTER_NEW_LINE &&
                   letter != LETTER_SOFT_HYPHEN) {
            uint32_t shown = letter < 32 || (letter >= 127 && letter < 160) ? 0x00b7 : letter;
            screen_letter(row, column, shown, colors);
        }
        column = column_after(letter, column);
        place += size;
    }
}

/* Append an unsigned number without pulling in formatted stdio. */
static size_t decimal(char *text, size_t value)
{
    char digits[3 * sizeof(size_t)];
    size_t count = 0, length = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) text[length++] = digits[--count];
    return length;
}

/* Redraw the visible rows and the two bars; keep no screen or line cache. */
static void draw_view(const Document *document, const char *name, Position top,
                      int rows, int columns)
{
    Position position = top;
    int row;
    char status[80 + 6 * sizeof(size_t)];
    const char *keys = "Esc Quit  Up/Down PgUp/PgDn Ctrl+Home/End  Paragraph ";
    size_t length = strlen(keys);
    if (rows <= 0 || columns <= 0) return;
    screen_fill(0, 0, columns, ' ', COLORS(BLACK, LIGHT_GRAY));
    if (name) screen_write(0, 1, name, strlen(name), COLORS(BLACK, LIGHT_GRAY));
    for (row = 1; row < rows - 1; ++row) {
        screen_fill(row, 0, columns, ' ', COLORS(LIGHT_GRAY, BLUE));
        if (position.paragraph < document->paragraph_count) {
            draw_line(document, position, row, columns);
            if (!forward(document, &position, wrap_width(columns)))
                position.paragraph = document->paragraph_count;
        }
    }
    memcpy(status, keys, length);
    length += decimal(status + length, top.paragraph + 1);
    memcpy(status + length, "  Byte ", 7); length += 7;
    length += decimal(status + length, top.start + 1);
    if (rows > 1) {
        screen_fill(rows - 1, 0, columns, ' ', COLORS(BLACK, LIGHT_GRAY));
        screen_write(rows - 1, 0, status, length, COLORS(BLACK, LIGHT_GRAY));
    }
    screen_cursor(-1, 0);
    screen_show();
}

/* Rewrap the top position to the line containing its former first byte. */
static void rewrap(const Document *document, Position *top, int columns)
{
    Position scan = { top->paragraph, 0 }, previous = scan;
    while (scan.start <= top->start) {
        previous = scan;
        if (!forward(document, &scan, columns) || scan.paragraph != top->paragraph) break;
    }
    *top = previous;
}

/* Scroll until the reader quits, retaining just the top displayed position. */
void viewer_run(const Document *document, const char *name)
{
    Position top = { 0, 0 };
    int rows, columns, old_columns = 0;
    if (!document || !document->paragraph_count) return;
    for (;;) {
        uint32_t key;
        int steps, direction = 0;
        screen_size(&rows, &columns);
        if (old_columns && columns != old_columns) rewrap(document, &top, wrap_width(columns));
        old_columns = columns;
        draw_view(document, name, top, rows, columns);
        key = screen_key();
        if (key == 27 || key == 17) break;
        steps = rows > 2 ? rows - 2 : 1;
        if (key == KEY_UP || key == KEY_DOWN) steps = 1;
        if (key == KEY_UP || key == KEY_PAGE_UP) direction = -1;
        if (key == KEY_DOWN || key == KEY_PAGE_DOWN) direction = 1;
        if (key == KEY_CONTROL_HOME) { top.paragraph = 0; top.start = 0; }
        if (key == KEY_CONTROL_END) {
            top.paragraph = document->paragraph_count - 1;
            top.start = 0;
            while (forward(document, &top, wrap_width(columns))) { }
            direction = -1;
            --steps;
        }
        while (steps-- > 0 && direction) {
            if (direction > 0) {
                if (!forward(document, &top, wrap_width(columns))) break;
            } else if (!backward(document, &top, wrap_width(columns))) break;
        }
    }
}
