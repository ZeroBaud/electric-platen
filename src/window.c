/* Draft editing with one small layout record for each visible row. */
#include "window.h"
#include "screen.h"
#include "lines.h"
#include "memory.h"
#include "word_file.h"
#include <string.h>

typedef struct {
    TextPlace start;
    TextLine line;
    const Paragraph *paragraph;
    uint32_t signature;
    int valid;
} Row;

typedef struct {
    TextPlace top, drawn_top;
    Row *rows;
    int height, width, wanted_column;
    char status[160];
    size_t status_length;
    int saved_mark;
} Window;

/* Keep the line breaker's promised minimum width. */
static int wrap_width(int columns) {
    return columns < 10 ? 10 : columns;
}

/* Compare document places in reading order. */
static int before(TextPlace first, TextPlace second) {
    return first.paragraph < second.paragraph ||
           (first.paragraph == second.paragraph && first.place < second.place);
}

/* Advance by one displayed line, keeping the last position at the end. */
static int forward(const Document *document, TextPlace *position, int width) {
    const Paragraph *paragraph = document->paragraphs[position->paragraph];
    TextLine line = line_from(document, paragraph, position->place, width);
    if (!line.last && line.next > position->place) position->place = line.next;
    else {
        if (position->paragraph + 1 == document->paragraph_count) return 0;
        ++position->paragraph;
        position->place = 0;
    }
    return 1;
}

/* Find a line's predecessor without storing the paragraph's other lines. */
static int backward(const Document *document, TextPlace *position, int width) {
    TextPlace scan = *position, previous;
    if (!scan.place) {
        if (!scan.paragraph) return 0;
        --scan.paragraph;
    }
    scan.place = 0;
    previous = scan;
    while (forward(document, &scan, width) && scan.paragraph == previous.paragraph &&
           before(scan, *position)) previous = scan;
    *position = previous;
    return 1;
}

/* Find the wrapped line containing a cursor, starting at a known earlier line. */
static TextPlace containing(const Document *document, TextPlace cursor, TextPlace seed, int width) {
    TextPlace scan = { cursor.paragraph, 0 };
    if (seed.paragraph == cursor.paragraph && !before(cursor, seed)) scan = seed;
    for (;;) {
        TextLine line = line_from(document, document->paragraphs[scan.paragraph], scan.place, width);
        if (line.last || cursor.place < line.next) return scan;
        scan.place = line.next;
    }
}

/* Find the last legal cursor place; a page break belongs to the next paragraph. */
static size_t last_place(const Paragraph *paragraph) {
    return paragraph->text_length - (size_t)paragraph_ends_in_break(paragraph);
}

/* Step back over one whole UTF-8 letter. */
static size_t previous_letter(const Paragraph *paragraph, size_t place) {
    const unsigned char *text = (const unsigned char *)paragraph_text(paragraph);
    if (place) --place;
    while (place && (text[place] & 0xc0) == 0x80) --place;
    return place;
}

/* Convert a cursor's byte offset to a screen column, including tabs and indents. */
static int cursor_column(const Paragraph *paragraph, TextLine line, size_t place) {
    int column = line.indent;
    size_t offset = line.start;
    while (offset < place) {
        size_t size;
        uint32_t letter = letter_at(paragraph_text(paragraph), paragraph->text_length, offset, &size);
        column = column_after(letter, column);
        offset += size;
    }
    return column;
}

/* Choose a legal letter boundary nearest the requested column on this line. */
static size_t place_at_column(const Paragraph *paragraph, TextLine line, int wanted) {
    size_t place = line.start, limit = line.end;
    int column = line.indent;
    if (limit > last_place(paragraph)) limit = last_place(paragraph);
    if (!line.last && limit == line.next && limit > line.start)
        limit = previous_letter(paragraph, limit);
    while (place < limit) {
        size_t size;
        uint32_t letter = letter_at(paragraph_text(paragraph), paragraph->text_length, place, &size);
        int next = column_after(letter, column);
        if (next > wanted) break;
        place += size;
        column = next;
    }
    return place;
}

/* Give each requested character style its own ink, as in the viewer. */
static uint8_t letter_colors(unsigned look) {
    int ink = LIGHT_GRAY;
    if (look & LOOK_BOLD) ink = WHITE;
    if (look & LOOK_ITALIC) ink = YELLOW;
    if (look & LOOK_UNDERLINE) ink = LIGHT_CYAN;
    if (look & LOOK_STRIKE) ink = LIGHT_RED;
    if (look & LOOK_HIDDEN) ink = DARK_GRAY;
    return COLORS(ink, BLUE);
}

/* Hash the visible text and styles, or paint it in runs of the same style. */
static uint32_t render_line(const Document *document, const Row *record, int row, int width, int paint) {
    const Paragraph *paragraph = record->paragraph;
    const char *text = paragraph_text(paragraph);
    const LetterRun *runs = paragraph_runs(paragraph);
    size_t place = record->line.start, run_number = 0, run_end = 0;
    int column = record->line.indent;
    uint32_t signature = (uint32_t)column + 2166136261UL;
    if (paint) screen_fill(row, 0, width, ' ', COLORS(LIGHT_GRAY, BLUE));
    while (place < record->line.end) {
        size_t size, start = place;
        int run_column = column;
        unsigned format;
        uint8_t colors;
        uint32_t letter = letter_at(text, paragraph->text_length, place, &size);
        while (run_number < paragraph->run_count && run_end <= place)
            run_end += runs[run_number++].length;
        format = run_number && run_end > place ? runs[run_number - 1].format : paragraph->mark_format;
        colors = letter_colors(letter_look(document, format));
        if (letter == LETTER_BREAK) {
            signature = (signature ^ (uint32_t)(0x100 + paragraph->section)) * 16777619UL;
            if (paint) screen_fill(row, 0, width, paragraph->section ? 0x2550 : 0x2500,
                                   COLORS(LIGHT_CYAN, BLUE));
            break;
        }
        if (letter >= 32 && !(letter >= 127 && letter < 160)) {
            /* Ordinary letters share a write call until a tab, control or style change. */
            do {
                signature = (signature ^ letter) * 16777619UL;
                signature = (signature ^ colors) * 16777619UL;
                place += size;
                ++column;
                if (place >= record->line.end || (run_number && place >= run_end)) break;
                letter = letter_at(text, paragraph->text_length, place, &size);
            } while (letter >= 32 && !(letter >= 127 && letter < 160));
            if (paint) screen_write(row, run_column, text + start, place - start, colors);
        } else {
            signature = (signature ^ letter) * 16777619UL;
            signature = (signature ^ colors) * 16777619UL;
            if (paint && letter != LETTER_TAB && letter != LETTER_NEW_LINE && letter != LETTER_SOFT_HYPHEN)
                screen_letter(row, column, 0x00b7, colors);
            column = column_after(letter, column);
            place += size;
        }
    }
    return signature;
}

/* Append a number without formatted stdio. */
static size_t decimal(char *text, size_t value) {
    char digits[3 * sizeof(size_t)];
    size_t count = 0, length = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) text[length++] = digits[--count];
    return length;
}

/* Replace only the changed span of the ASCII status line. */
static void status_line(Window *window, const char *text) {
    size_t length = strlen(text), first = 0, end, old = window->status_length;
    if (length > sizeof window->status - 1) length = sizeof window->status - 1;
    if (length > (size_t)window->width) length = (size_t)window->width;
    end = length > old ? length : old;
    while (first < length && first < old && text[first] == window->status[first]) ++first;
    while (end > first && end <= length && end <= old && text[end - 1] == window->status[end - 1]) --end;
    if (first < end) {
        if (first < length) screen_write(window->height - 1, (int)first, text + first,
                                         (end < length ? end : length) - first, COLORS(BLACK, LIGHT_GRAY));
        if (end > length) screen_fill(window->height - 1, (int)length, (int)(end - length),
                                      ' ', COLORS(BLACK, LIGHT_GRAY));
    }
    memcpy(window->status, text, length);
    window->status_length = length;
}

/* Rebuild layout while skipping stable paragraphs and unchanged rendered rows. */
static void draw_rows(Window *window, const Document *document) {
    TextPlace position = window->top;
    int row, repaint = before(window->top, window->drawn_top) || before(window->drawn_top, window->top);
    for (row = 0; row < window->height - 2; ++row) {
        Row *old = &window->rows[row], fresh;
        memset(&fresh, 0, sizeof fresh);
        fresh.valid = 1;
        fresh.start = position;
        if (position.paragraph < document->paragraph_count) {
            fresh.paragraph = document->paragraphs[position.paragraph];
            if (!repaint && old->valid && old->paragraph == fresh.paragraph && old->start.place == position.place) {
                fresh.line = old->line;
                fresh.signature = old->signature;
            } else {
                fresh.line = line_from(document, fresh.paragraph, position.place, wrap_width(window->width));
                int paint = repaint || !old->valid;
                fresh.signature = render_line(document, &fresh, row + 1, window->width, paint);
                if (!paint && (old->signature != fresh.signature || !old->paragraph))
                    render_line(document, &fresh, row + 1, window->width, 1);
            }
            if (!fresh.line.last) position.place = fresh.line.next;
            else { ++position.paragraph; position.place = 0; }
        } else if (!old->valid || old->paragraph)
            screen_fill(row + 1, 0, window->width, ' ', COLORS(LIGHT_GRAY, BLUE));
        *old = fresh;
    }
    window->drawn_top = window->top;
}

/* Keep the cursor visible, moving the top by only the necessary lines. */
static int reveal(Window *window, const Document *document, TextPlace line) {
    TextPlace scan;
    int row, count = window->height - 2;
    if (before(line, window->top)) window->top = line;
    scan = window->top;
    for (row = 0; row < count; ++row) {
        if (!before(scan, line)) return row + 1;
        Row *record = &window->rows[row];
        if (record->valid && record->start.paragraph == scan.paragraph &&
            record->start.place == scan.place && record->paragraph == document->paragraphs[scan.paragraph]) {
            if (!record->line.last) scan.place = record->line.next;
            else { ++scan.paragraph; scan.place = 0; }
            if (scan.paragraph == document->paragraph_count) break;
        } else if (!forward(document, &scan, wrap_width(window->width))) break;
    }
    /* Nearby downward scrolling walks forward, avoiding repeated paragraph rescans. */
    forward(document, &window->top, wrap_width(window->width));
    for (row = 0; row < count && before(scan, line); ++row) {
        if (!forward(document, &scan, wrap_width(window->width))) break;
        forward(document, &window->top, wrap_width(window->width));
    }
    if (!before(scan, line)) return count;
    window->top = line;
    for (row = 1; row < count; ++row)
        if (!backward(document, &window->top, wrap_width(window->width))) break;
    return row;
}

/* Move the cursor by keys, remembering the column through vertical moves. */
static int move_cursor(Window *window, const Document *document, TextPlace *cursor,
                       TextPlace line, uint32_t key) {
    const Paragraph *paragraph = document->paragraphs[cursor->paragraph];
    TextLine layout = line_from(document, paragraph, line.place, wrap_width(window->width));
    int vertical = key == KEY_UP || key == KEY_DOWN || key == KEY_PAGE_UP || key == KEY_PAGE_DOWN;
    size_t size;
    if (vertical) {
        int steps = key == KEY_UP || key == KEY_DOWN ? 1 : window->height - 2;
        if (window->wanted_column < 0) window->wanted_column = cursor_column(paragraph, layout, cursor->place);
        while (steps-- > 0) {
            if (key == KEY_UP || key == KEY_PAGE_UP) {
                if (!backward(document, &line, wrap_width(window->width))) break;
            } else if (!forward(document, &line, wrap_width(window->width))) break;
        }
        paragraph = document->paragraphs[line.paragraph];
        layout = line_from(document, paragraph, line.place, wrap_width(window->width));
        cursor->paragraph = line.paragraph;
        cursor->place = place_at_column(paragraph, layout, window->wanted_column);
        return 1;
    }
    if (key == KEY_LEFT) {
        if (cursor->place) cursor->place = previous_letter(paragraph, cursor->place);
        else if (cursor->paragraph) cursor->place = last_place(document->paragraphs[--cursor->paragraph]);
    } else if (key == KEY_RIGHT) {
        if (cursor->place < last_place(paragraph)) {
            letter_at(paragraph_text(paragraph), paragraph->text_length, cursor->place, &size);
            cursor->place += size;
        } else if (cursor->paragraph + 1 < document->paragraph_count) { ++cursor->paragraph; cursor->place = 0; }
    } else if (key == KEY_HOME) cursor->place = line.place;
    else if (key == KEY_END) cursor->place = place_at_column(paragraph, layout, 0x7fffffff);
    else if (key == KEY_CONTROL_HOME) { cursor->paragraph = 0; cursor->place = 0; }
    else if (key == KEY_CONTROL_END) {
        cursor->paragraph = document->paragraph_count - 1;
        cursor->place = last_place(document->paragraphs[cursor->paragraph]);
    } else return 0;
    window->wanted_column = -1;
    return 1;
}

/* Save only when the document can be represented without losing information. */
static int save_document(Editor *editor, const char *path, const char **message) {
    if (editor->document.cannot_save) { *message = editor->document.cannot_save; return 0; }
    if (!word_write(&editor->document, path, message)) return 0;
    edit_saved(editor);
    *message = "Saved.";
    return 1;
}

/* Perform one editing key and translate failures into short messages. */
static int type_key(Editor *editor, TextPlace *cursor, uint32_t key, const char **message) {
    int result = EDIT_NOTHING;
    if (key == 13) result = edit_enter(editor, cursor);
    else if (key == 8 || key == 127) result = edit_backspace(editor, cursor);
    else if (key == KEY_DELETE) result = edit_delete(editor, cursor);
    else if (key == 26) result = edit_undo(editor, cursor);
    else if (key == 25) result = edit_redo(editor, cursor);
    else if (key == 9 || (key >= 32 && key < 0x110000 && !(key >= 127 && key < 160)))
        result = edit_letter(editor, cursor, key);
    if (result == EDIT_NO_MEMORY) *message = "Not enough memory.";
    if (result == EDIT_WRONG_LETTER) *message = "This code page has no such letter.";
    if (result == EDIT_BLOCKED) *message = "A footnote can't be joined to the text before it.";
    return result;
}

/* Reuse the untouched suffix once its shifted line starts match the new wrapping. */
static void retain_suffix(Window *window, const Document *document, TextPlace old_cursor,
                           TextPlace seed, size_t old_length) {
    const Paragraph *paragraph = document->paragraphs[old_cursor.paragraph];
    size_t number;
    for (number = 0; number < (size_t)(window->height - 2); ++number) {
        Row *record = &window->rows[number];
        if (!record->valid || record->start.paragraph != old_cursor.paragraph) continue;
        if (seed.paragraph == old_cursor.paragraph &&
            record->line.next <= seed.place && record->start.place < seed.place)
            record->paragraph = paragraph;
        if (record->start.place <= old_cursor.place) continue;
        /* Unsigned subtraction deliberately also handles a shorter paragraph. */
        record->start.place += paragraph->text_length - old_length;
        record->line.start += paragraph->text_length - old_length;
        record->line.end += paragraph->text_length - old_length;
        record->line.next += paragraph->text_length - old_length;
        record->paragraph = paragraph;
    }
}

/* Allocate only the visible records, invalidating them on a resize. */
static int resize_window(Window *window, int height, int width) {
    Row *records;
    if (height < 3 || width < 1) return 0;
    records = memory_resize(window->rows, (size_t)(height - 2) * sizeof *records);
    if (!records) return 0;
    window->rows = records;
    memset(records, 0, (size_t)(height - 2) * sizeof *records);
    window->height = height;
    window->width = width;
    window->saved_mark = -1;
    window->status_length = 0;
    screen_fill(0, 0, width, ' ', COLORS(BLACK, LIGHT_GRAY));
    screen_fill(height - 1, 0, width, ' ', COLORS(BLACK, LIGHT_GRAY));
    return 1;
}

/* Draw the title, place and real cursor after updating visible rows. */
static void draw_window(Window *window, Editor *editor, const char *path, TextPlace cursor,
                         TextPlace line, int row, const char *message) {
    char status[160];
    const char *keys = "^S Save ^Q Quit ^Z Undo ^Y Redo  Paragraph ";
    size_t length = strlen(keys);
    int unsaved = edit_unsaved(editor);
    TextLine layout = line_from(&editor->document, editor->document.paragraphs[cursor.paragraph],
                                 line.place, wrap_width(window->width));
    int column = cursor_column(editor->document.paragraphs[cursor.paragraph], layout, cursor.place);
    if (unsaved != window->saved_mark) {
        size_t name_length = strlen(path);
        screen_write(0, 1, path, name_length, COLORS(BLACK, LIGHT_GRAY));
        if (name_length + 1 < (size_t)window->width)
            screen_letter(0, (int)name_length + 1, unsaved ? '*' : ' ', COLORS(BLACK, LIGHT_GRAY));
        else if (unsaved) screen_letter(0, window->width - 1, '*', COLORS(BLACK, LIGHT_GRAY));
        window->saved_mark = unsaved;
    }
    draw_rows(window, &editor->document);
    memcpy(status, keys, length);
    length += decimal(status + length, cursor.paragraph + 1);
    memcpy(status + length, " Line ", 6); length += 6;
    length += decimal(status + length, (size_t)row);
    memcpy(status + length, " Col ", 5); length += 5;
    length += decimal(status + length, (size_t)column + 1);
    status[length] = 0;
    status_line(window, message ? message : status);
    screen_cursor(row, column < window->width ? column : window->width - 1);
    screen_show();
}

/* Edit until Ctrl+Q, keeping messages until the next key and confirming unsaved work. */
void window_run(Editor *editor, const char *path) {
    Window window;
    TextPlace cursor = { 0, 0 }, line = cursor;
    const char *message = NULL;
    int asking = 0;
    memset(&window, 0, sizeof window);
    window.wanted_column = -1;
    if (!editor || !editor->document.paragraph_count) return;
    for (;;) {
        int height, width, row;
        uint32_t key;
        screen_size(&height, &width);
        if (height != window.height || width != window.width) {
            if (!resize_window(&window, height, width)) {
                if (!window.rows) {
                    const char *failure = "Can't make room for the editing window.";
                    screen_write(0, 0, failure, strlen(failure), COLORS(BLACK, LIGHT_GRAY));
                    screen_show();
                    screen_key();
                    break;
                }
                /* Keep the open work when a terminal resize cannot get memory. */
                height = window.height;
                width = window.width;
                message = "Can't resize the editing window.";
            } else {
                line.place = 0;
                window.top = containing(&editor->document, window.top, (TextPlace){ 0, 0 }, wrap_width(width));
            }
        }
        line = containing(&editor->document, cursor, line, wrap_width(width));
        row = reveal(&window, &editor->document, line);
        draw_window(&window, editor, path, cursor, line, row, message);
        key = screen_key();
        message = NULL;
        if (asking) {
            asking = 0;
            if (key == 'n' || key == 'N') break;
            if (key == 'y' || key == 'Y') {
                if (save_document(editor, path, &message)) break;
            } else if (key != 27) {
                asking = 1;
                message = "Save changes? Y/N, Esc stays";
            }
            continue;
        }
        if (key == 17) {
            if (!edit_unsaved(editor)) break;
            asking = 1;
            message = "Save changes? Y/N, Esc stays";
        } else if (key == 19) save_document(editor, path, &message);
        else if (move_cursor(&window, &editor->document, &cursor, line, key)) edit_cursor_moved(editor);
        else if (key != 27 && key != KEY_NONE && key != KEY_RESIZED) {
            /* The line before may gain a word when this one changes, and Backspace at the start of
               a line changes the line before. So start two lines up. */
            backward(&editor->document, &line, wrap_width(width));
            backward(&editor->document, &line, wrap_width(width));
            TextPlace old_cursor = cursor;
            size_t old_count = editor->document.paragraph_count;
            size_t old_length = editor->document.paragraphs[cursor.paragraph]->text_length;
            int result = type_key(editor, &cursor, key, &message);
            if (result == EDIT_DONE && key != 25 && key != 26 &&
                old_count == editor->document.paragraph_count && old_cursor.paragraph == cursor.paragraph)
                retain_suffix(&window, &editor->document, old_cursor, line, old_length);
            window.wanted_column = -1;
            /* A joined paragraph can have other indents, so that all its lines are different. */
            int rewrapped = key == 25 || key == 26 || old_count != editor->document.paragraph_count;
            if (rewrapped) line = (TextPlace){ cursor.paragraph, 0 };
            if (window.top.paragraph >= editor->document.paragraph_count || before(cursor, window.top))
                window.top = containing(&editor->document, cursor, line, wrap_width(width));
            else if (rewrapped)
                window.top = containing(&editor->document, window.top, (TextPlace){ window.top.paragraph, 0 }, wrap_width(width));
            if (!before(window.top, line))
                window.top = containing(&editor->document, window.top, line, wrap_width(width));
        }
    }
    memory_free(window.rows);
}
