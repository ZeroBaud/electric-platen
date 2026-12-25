/* Draft editing with one small layout record for each visible row. */
#include "window.h"
#include "screen.h"
#include "lines.h"
#include "memory.h"
#include "word_file.h"
#include "menu.h"
#include "box.h"
#include <string.h>

typedef struct {
    TextPlace start;
    TextLine line;
    const Paragraph *paragraph;
    uint32_t signature;
    size_t selected_start, selected_end;
    int selected_mark;
    int valid;
} Row;

typedef struct {
    TextPlace top, drawn_top;
    Row *rows;
    int height, width, wanted_column;
    char status[160];
    size_t status_length;
    int saved_mark;
    TextPlace anchor, selection_cursor;
    int selecting;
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

/* Read a nonempty selection in reading order, or the cursor twice. */
static int selection_range(const Window *window, TextPlace cursor, TextPlace *from, TextPlace *to) {
    *from = window->selecting ? window->anchor : cursor;
    *to = cursor;
    if (before(*to, *from)) { TextPlace swap = *from; *from = *to; *to = swap; }
    return before(*from, *to);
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

/* Give each letter style its own ink, the same as Word 5.5 does. */
static uint8_t letter_colors(unsigned look) {
    int ink = LIGHT_GRAY;
    if (look & LOOK_BOLD) ink = WHITE;
    if (look & LOOK_ITALIC) ink = LIGHT_CYAN;
    if (look & LOOK_UNDERLINE) ink = YELLOW;
    if (look & LOOK_STRIKE) ink = LIGHT_RED;
    if (look & LOOK_CAPITALS_OR_RAISED) ink = PINK;
    if (look & LOOK_HIDDEN) ink = CYAN;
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
        int selected = place >= record->selected_start && place < record->selected_end;
        uint8_t colors;
        uint32_t letter = letter_at(text, paragraph->text_length, place, &size);
        while (run_number < paragraph->run_count && run_end <= place)
            run_end += runs[run_number++].length;
        format = run_number && run_end > place ? runs[run_number - 1].format : paragraph->mark_format;
        colors = letter_colors(letter_look(document, format));
        if (selected) colors = COLORS(colors >> 4, colors & 15);
        if (letter == LETTER_BREAK) {
            signature = (signature ^ colors) * 16777619UL;
            signature = (signature ^ (uint32_t)(0x100 + paragraph->section)) * 16777619UL;
            if (paint) screen_fill(row, 0, width, paragraph->section ? 0x2550 : 0x2500,
                                   selected ? COLORS(BLUE, LIGHT_CYAN) : COLORS(LIGHT_CYAN, BLUE));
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
            } while (letter >= 32 && !(letter >= 127 && letter < 160) &&
                     selected == (place >= record->selected_start && place < record->selected_end));
            if (paint) screen_write(row, run_column, text + start, place - start, colors);
        } else {
            signature = (signature ^ letter) * 16777619UL;
            signature = (signature ^ colors) * 16777619UL;
            if (paint && letter != LETTER_TAB && letter != LETTER_NEW_LINE && letter != LETTER_SOFT_HYPHEN)
                screen_letter(row, column, 0x00b7, colors);
            if (paint && selected && letter == LETTER_TAB)
                screen_fill(row, column, column_after(letter, column) - column, ' ', colors);
            column = column_after(letter, column);
            place += size;
        }
    }
    signature = (signature ^ (uint32_t)record->selected_mark) * 16777619UL;
    if (paint && record->selected_mark) screen_letter(row, column, ' ', COLORS(BLUE, LIGHT_GRAY));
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

/* Clip the selection to this row, so unrelated rows keep their cached drawing. */
static void row_selection(const Window *window, Row *record) {
    TextPlace from = window->anchor, to = window->selection_cursor;
    size_t paragraph = record->start.paragraph;
    record->selected_start = record->selected_end = 0;
    record->selected_mark = 0;
    if (!window->selecting || (!before(from, to) && !before(to, from))) return;
    if (before(to, from)) { TextPlace swap = from; from = to; to = swap; }
    if (paragraph < from.paragraph || paragraph > to.paragraph) return;
    record->selected_start = from.paragraph == paragraph ? from.place : 0;
    record->selected_end = to.paragraph == paragraph ? to.place : record->paragraph->text_length;
    if (record->selected_start < record->line.start) record->selected_start = record->line.start;
    if (record->selected_end > record->line.end) record->selected_end = record->line.end;
    if (record->selected_start >= record->selected_end) record->selected_start = record->selected_end = 0;
    record->selected_mark = (record->line.last && paragraph < to.paragraph &&
                             !paragraph_ends_in_break(record->paragraph)) ||
                            (record->line.end < record->line.next &&
                             record->line.end >= (from.paragraph == paragraph ? from.place : 0) &&
                             record->line.end < (to.paragraph == paragraph ? to.place : record->line.next));
}

/* Rebuild layout while skipping stable paragraphs and unchanged rendered rows. */
static void draw_rows(Window *window, const Document *document) {
    TextPlace position = window->top;
    int row, repaint = before(window->top, window->drawn_top) || before(window->drawn_top, window->top);
    for (row = 0; row < window->height - 3; ++row) {
        Row *old = &window->rows[row], fresh;
        memset(&fresh, 0, sizeof fresh);
        fresh.valid = 1;
        fresh.start = position;
        if (position.paragraph < document->paragraph_count) {
            fresh.paragraph = document->paragraphs[position.paragraph];
            int same_line = !repaint && old->valid && old->paragraph == fresh.paragraph &&
                            old->start.place == position.place;
            fresh.line = same_line ? old->line :
                         line_from(document, fresh.paragraph, position.place, wrap_width(window->width));
            row_selection(window, &fresh);
            if (same_line && old->selected_start == fresh.selected_start &&
                old->selected_end == fresh.selected_end && old->selected_mark == fresh.selected_mark)
                fresh.signature = old->signature;
            else {
                int paint = repaint || !old->valid;
                fresh.signature = render_line(document, &fresh, row + 2, window->width, paint);
                if (!paint && (old->signature != fresh.signature || !old->paragraph))
                    render_line(document, &fresh, row + 2, window->width, 1);
            }
            if (!fresh.line.last) position.place = fresh.line.next;
            else { ++position.paragraph; position.place = 0; }
        } else if (!old->valid || old->paragraph)
            screen_fill(row + 2, 0, window->width, ' ', COLORS(LIGHT_GRAY, BLUE));
        *old = fresh;
    }
    window->drawn_top = window->top;
}

/* Keep the cursor visible, moving the top by only the necessary lines. */
static int reveal(Window *window, const Document *document, TextPlace line) {
    TextPlace scan;
    int row, count = window->height - 3;
    if (before(line, window->top)) window->top = line;
    scan = window->top;
    for (row = 0; row < count; ++row) {
        if (!before(scan, line)) return row + 2;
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
    if (!before(scan, line)) return count + 1;
    window->top = line;
    for (row = 1; row < count; ++row)
        if (!backward(document, &window->top, wrap_width(window->width))) break;
    return row + 1;
}

/* Move the cursor by keys, remembering the column through vertical moves. */
static int move_cursor(Window *window, const Document *document, TextPlace *cursor,
                       TextPlace line, uint32_t key) {
    const Paragraph *paragraph = document->paragraphs[cursor->paragraph];
    TextLine layout = line_from(document, paragraph, line.place, wrap_width(window->width));
    int vertical = key == KEY_UP || key == KEY_DOWN || key == KEY_PAGE_UP || key == KEY_PAGE_DOWN;
    size_t size;
    if (vertical) {
        int steps = key == KEY_UP || key == KEY_DOWN ? 1 : window->height - 3;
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

/* Explain editing failures without losing a selection that can be tried again. */
static void edit_message(int result, const char **message) {
    if (result == EDIT_NO_MEMORY) *message = "Not enough memory.";
    if (result == EDIT_WRONG_LETTER) *message = "This code page has no such letter.";
    if (result == EDIT_BLOCKED) *message = "That would mix a footnote with other text.";
}

/* Perform one typing, deletion or history key, replacing selected text when needed. */
static int type_key(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to,
                    int selected, uint32_t key) {
    if (key == 13) return edit_enter_over(editor, cursor, from, to);
    if (key == 8 || key == 127 || key == KEY_DELETE) {
        if (selected) return edit_erase(editor, cursor, from, to);
        return key == KEY_DELETE ? edit_delete(editor, cursor) : edit_backspace(editor, cursor);
    }
    if (key == 26) return edit_undo(editor, cursor);
    if (key == 25) return edit_redo(editor, cursor);
    if (key == 9 || (key >= 32 && key < 0x110000 && !(key >= 127 && key < 160)))
        return edit_letter_over(editor, cursor, from, to, key);
    return EDIT_NOTHING;
}

/* Check clipboard prerequisites and leave copying independent of the screen layout. */
static int clipping_key(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to,
                        int selected, uint32_t key, const char **message) {
    if ((key == 24 || key == 3) && !selected) {
        *message = "Select some text first: hold Shift and move the cursor.";
        return EDIT_NOTHING;
    }
    if (key == 22 && !edit_can_paste(editor)) {
        *message = "Nothing has been cut or copied yet.";
        return EDIT_NOTHING;
    }
    if (key == 3) return edit_copy(editor, from, to);
    if (key == 24) return edit_cut(editor, cursor, from, to);
    return edit_paste(editor, cursor, from, to);
}

/* Reuse the untouched suffix once its shifted line starts match the new wrapping. */
static void retain_suffix(Window *window, const Document *document, TextPlace old_cursor,
                           TextPlace seed, size_t old_length) {
    const Paragraph *paragraph = document->paragraphs[old_cursor.paragraph];
    size_t number;
    for (number = 0; number < (size_t)(window->height - 3); ++number) {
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

/* Forget paragraph pointers after an edit that can replace distant paragraphs. */
static void rewrap_window(Window *window, const Document *document, TextPlace cursor, TextPlace *line) {
    memset(window->rows, 0, (size_t)(window->height - 3) * sizeof *window->rows);
    *line = (TextPlace){ cursor.paragraph, 0 };
    if (window->top.paragraph >= document->paragraph_count || before(cursor, window->top))
        window->top = cursor;
    if (window->top.place > last_place(document->paragraphs[window->top.paragraph]))
        window->top.place = last_place(document->paragraphs[window->top.paragraph]);
    window->top = containing(document, window->top, (TextPlace){ window->top.paragraph, 0 },
                             wrap_width(window->width));
}

/* Keep the fast single-paragraph redraw only for ordinary edits without a selection. */
static void editing_key(Window *window, Editor *editor, TextPlace *cursor, TextPlace *line,
                        uint32_t key, const char **message) {
    TextPlace from, to, old_cursor = *cursor, seed = *line;
    size_t old_count = editor->document.paragraph_count;
    size_t old_length = editor->document.paragraphs[cursor->paragraph]->text_length;
    int selected = selection_range(window, *cursor, &from, &to);
    int clipping = key == 3 || key == 24 || key == 22;
    int history = key == 25 || key == 26;
    int result;
    backward(&editor->document, &seed, wrap_width(window->width));
    backward(&editor->document, &seed, wrap_width(window->width));
    result = clipping ? clipping_key(editor, cursor, from, to, selected, key, message) :
                        type_key(editor, cursor, from, to, selected, key);
    edit_message(result, message);
    if (history || (result >= EDIT_NOTHING && !clipping && !*message)) window->selecting = 0;
    if (result != EDIT_DONE) return;
    if (key == 3) { *message = "Copied."; return; }
    window->selecting = 0;
    window->wanted_column = -1;
    if (key == 24) *message = "Cut.";
    if (key == 22) *message = "Pasted.";
    if (selected || clipping || history || old_count != editor->document.paragraph_count ||
        old_cursor.paragraph != cursor->paragraph) {
        rewrap_window(window, &editor->document, *cursor, line);
        return;
    }
    retain_suffix(window, &editor->document, old_cursor, seed, old_length);
    *line = seed;
    if (before(*cursor, window->top)) window->top = *cursor;
    if (!before(window->top, seed))
        window->top = containing(&editor->document, window->top, seed, wrap_width(window->width));
}

/* Allocate only the visible records, invalidating them on a resize. */
static int resize_window(Window *window, int height, int width) {
    Row *records;
    if (height < 25 || width < 80) return 0;
    records = memory_resize(window->rows, (size_t)(height - 3) * sizeof *records);
    if (!records) return 0;
    window->rows = records;
    memset(records, 0, (size_t)(height - 3) * sizeof *records);
    window->height = height;
    window->width = width;
    window->saved_mark = -1;
    window->status_length = 0;
    menu_bar_draw();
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
        const char *name = path, *scan;
        size_t name_length;
        int column;
        for (scan = path; *scan; ++scan) if (*scan == '/' || *scan == '\\') name = scan + 1;
        name_length = strlen(name);
        if (name_length > (size_t)window->width - 4) name_length = (size_t)window->width - 4;
        column = (window->width - (int)name_length - unsaved) / 2;
        screen_fill(1, 0, window->width, 0x2550, COLORS(BLACK, CYAN));
        screen_write(1, column, name, name_length, COLORS(BLACK, CYAN));
        screen_letter(1, column - 1, ' ', COLORS(BLACK, CYAN));
        screen_letter(1, column + (int)name_length + unsaved, ' ', COLORS(BLACK, CYAN));
        if (unsaved) screen_letter(1, column + (int)name_length, '*', COLORS(BLACK, CYAN));
        window->saved_mark = unsaved;
    }
    draw_rows(window, &editor->document);
    memcpy(status, keys, length);
    length += decimal(status + length, cursor.paragraph + 1);
    memcpy(status + length, " Line ", 6); length += 6;
    length += decimal(status + length, (size_t)(row - 1));
    memcpy(status + length, " Col ", 5); length += 5;
    length += decimal(status + length, (size_t)column + 1);
    status[length] = 0;
    status_line(window, message ? message : status);
    screen_cursor(row, column < window->width ? column : window->width - 1);
    screen_show();
}

typedef struct { Window *window; Editor *editor; const char *path; TextPlace cursor; } Overlay;

/* Restore the document after a menu or box has covered its cached rows. */
static void redraw_overlay(void *context) {
    Overlay *overlay = context;
    Window *window = overlay->window;
    int height, width, row;
    TextPlace line;
    screen_size(&height, &width);
    if (!resize_window(window, height, width)) return;
    window->top = containing(&overlay->editor->document, window->top,
                             (TextPlace){ window->top.paragraph, 0 }, wrap_width(width));
    line = containing(&overlay->editor->document, overlay->cursor, window->top, wrap_width(width));
    row = reveal(window, &overlay->editor->document, line);
    draw_window(window, overlay->editor, overlay->path, overlay->cursor, line, row, NULL);
}

/* The form helpers are grouped after the editing loop. */
static int format_box(Editor *editor, TextPlace cursor, TextPlace from, TextPlace to, int paragraphs);

/* Explain formatting failures consistently for shortcuts and both forms. */
static void format_message(int result, const char **message) {
    if (result == EDIT_STYLED) *message = "A style sheet sets these looks; they can't be changed yet.";
    edit_message(result, message);
}

/* Switch a property on when at least one selected letter does not have it. */
static int toggle_letters(Editor *editor, TextPlace cursor, TextPlace from, TextPlace to, int property) {
    int values[LETTER_PROPERTIES], common[LETTER_PROPERTIES], number;
    edit_letter_values(editor, from, to, common);
    for (number = 0; number < LETTER_PROPERTIES; ++number) values[number] = MIXED;
    values[property] = common[property] != 1;
    return edit_format_letters(editor, cursor, from, to, values);
}

/* Open the menus with availability taken from the current selection and clipping. */
static int window_menu(Window *window, Editor *editor, const char *path, TextPlace cursor,
                        uint32_t key, const char **message) {
    int usable[COMMANDS] = { 0, 1, 1, 0, 0, 1, 1 };
    TextPlace from, to;
    int selected = selection_range(window, cursor, &from, &to), command;
    Overlay overlay = { window, editor, path, cursor };
    usable[COMMAND_UNDO] = editor->done != 0;
    usable[COMMAND_REDO] = editor->done < editor->change_count;
    usable[COMMAND_CUT] = usable[COMMAND_COPY] = selected;
    usable[COMMAND_PASTE] = edit_can_paste(editor);
    usable[COMMAND_SELECT_ALL] = 1;
    command = menu_run(key, usable, redraw_overlay, &overlay);
    redraw_overlay(&overlay);
    if (command == COMMAND_CHARACTER || command == COMMAND_PARAGRAPH) {
        format_message(format_box(editor, cursor, from, to, command == COMMAND_PARAGRAPH), message);
        redraw_overlay(&overlay);
        return KEY_NONE;
    }
    switch (command) {
    case COMMAND_SAVE: return 19;
    case COMMAND_EXIT: return 17;
    case COMMAND_UNDO: return 26;
    case COMMAND_REDO: return 25;
    case COMMAND_CUT: return 24;
    case COMMAND_COPY: return 3;
    case COMMAND_PASTE: return 22;
    case COMMAND_SELECT_ALL: return 1;
    default: return KEY_NONE;
    }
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
                    const char *failure = "The screen must have at least 80 columns and 25 rows.";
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
        window.selection_cursor = cursor;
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
        if (menu_for_key(key) >= 0) {
            key = (uint32_t)window_menu(&window, editor, path, cursor, key, &message);
            line = (TextPlace){ cursor.paragraph, 0 };
        }
        if (key == 1) {
            edit_select_all(editor, cursor, &window.anchor, &cursor);
            window.selecting = before(window.anchor, cursor);
            window.wanted_column = -1;
            edit_cursor_moved(editor);
            line = (TextPlace){ cursor.paragraph, 0 };
            continue;
        }
        if (key == 2 || key == 21) {
            TextPlace from = window.selecting ? window.anchor : cursor, to = cursor;
            if (before(to, from)) { TextPlace swap = from; from = to; to = swap; }
            format_message(toggle_letters(editor, cursor, from, to, key == 2 ? BOLD : UNDERLINE), &message);
            continue;
        }
        if (key == 17) {
            if (!edit_unsaved(editor)) break;
            asking = 1;
            message = "Save changes? Y/N, Esc stays";
        } else if (key == 19) save_document(editor, path, &message);
        else if ((key >= KEY_UP && key <= KEY_CONTROL_END) ||
                 (key >= KEY_SHIFT + KEY_UP && key <= KEY_SHIFT + KEY_CONTROL_END)) {
            int shifted = key >= KEY_SHIFT;
            if (shifted && !window.selecting) window.anchor = cursor;
            window.selecting = shifted;
            move_cursor(&window, &editor->document, &cursor, line, shifted ? key - KEY_SHIFT : key);
            edit_cursor_moved(editor);
        }
        else if (key != 27 && key != KEY_NONE && key != KEY_RESIZED)
            editing_key(&window, editor, &cursor, &line, key, &message);
    }
    memory_free(window.rows);
}

/* The character form uses printer-independent font numbers for now. */
static const char *const position_choices[] = { "Normal", "Superscript +3 pt", "Subscript -3 pt", NULL };
static const char *const alignment_choices[] = { "Left", "Center", "Right", "Justified", NULL };
static const char *const indent_choices[] = { "0\"", "0.25\"", "0.5\"", "1\"", NULL };
static const char *const first_choices[] = { "0\"", "0.25\"", "0.5\"", "-0.25\"", "-0.5\"", NULL };
static const char *const spacing_choices[] = { "Single", "1.5 lines", "Double", "Auto", NULL };
static const char *const space_choices[] = { "0 pt", "6 pt", "12 pt", "24 pt", NULL };
static const int character_properties[] = {
    FONT_NUMBER, SIZE_HALF_POINTS, BOLD, ITALIC, UNDERLINE, DOUBLE_UNDERLINE,
    STRIKE, SMALL_CAPITALS, CAPITALS, HIDDEN, RAISED_HALF_POINTS
};

/* Read an unsigned font number, accepting the displayed Font prefix too. */
static int font_value(const char *text, int *value) {
    int digits = 0, result = 0;
    if (!strncmp(text, "Font ", 5)) text += 5;
    while (*text >= '0' && *text <= '9') {
        if (result > 6553) return 0;
        result = result * 10 + *text++ - '0';
        ++digits;
    }
    if (!digits || *text) return 0;
    *value = result;
    return letter_property_allowed(FONT_NUMBER, result);
}

/* Translate a character field without using floating point. */
static int character_value(int field, const char *text, int *value) {
    int property = character_properties[field], twips, choice;
    if (property == FONT_NUMBER) return font_value(text, value);
    if (property == RAISED_HALF_POINTS) {
        for (choice = 0; position_choices[choice]; ++choice)
            if (!strcmp(text, position_choices[choice])) {
                *value = choice == 0 ? 0 : choice == 1 ? 6 : -6;
                return 1;
            }
    }
    if (property == SIZE_HALF_POINTS || property == RAISED_HALF_POINTS) {
        if (!measurement_read(text, "pt", &twips) || twips % 10) return 0;
        *value = twips / 10;
    } else *value = !strcmp(text, "On");
    return (property != SIZE_HALF_POINTS || *value >= 2) && letter_property_allowed(property, *value);
}

/* Validate typed character values before allowing OK. */
static int character_allowed(int field, const char *text) {
    int value;
    return character_value(field, text, &value);
}

/* Translate a paragraph field using the measurement interface's usual units. */
static int paragraph_value(int field, const char *text, int *value) {
    int choice;
    if (field == ALIGNMENT) {
        for (choice = 0; alignment_choices[choice]; ++choice)
            if (!strcmp(text, alignment_choices[choice])) { *value = choice; return 1; }
        return 0;
    }
    if (field == KEEP_TOGETHER || field == KEEP_WITH_NEXT) *value = !strcmp(text, "On");
    else if (field == LINE_SPACING && !strcmp(text, "Auto")) *value = SPACING_AUTO;
    else if (field == LINE_SPACING && !strcmp(text, "Single")) *value = ONE_LINE;
    else if (field == LINE_SPACING && !strcmp(text, "Double")) *value = 2 * ONE_LINE;
    else if (!measurement_read(text, field >= INDENT_LEFT && field <= INDENT_FIRST ? "in" :
                                field == LINE_SPACING ? "li" : "pt", value)) return 0;
    return paragraph_property_allowed(field, *value);
}

/* Validate typed paragraph measurements and named spacings. */
static int paragraph_allowed(int field, const char *text) {
    int value;
    return paragraph_value(field, text, &value);
}

/* Set up one caller-owned field with an empty mixed value. */
static void setup_field(BoxField *field, const char *label, const char *heading, int kind,
                        const char *const *choices, int (*allowed)(int, const char *)) {
    memset(field, 0, sizeof *field);
    field->label = label;
    field->heading = heading;
    field->kind = kind;
    field->choices = choices;
    field->allowed = allowed;
}

/* Fill the character form from common values while leaving mixed fields empty. */
static void character_fields(BoxField *fields, const int *common) {
    static const char *const labels[] = {
        "&Font number", "&Size in points", "&Bold", "&Italic", "&Underline", "&Double underline",
        "S&trikethrough", "S&mall capitals", "&All capitals", "&Hidden", "&Position"
    };
    int field;
    for (field = 0; field < LETTER_PROPERTIES; ++field) {
        int property = character_properties[field], value = common[property];
        int numeric = property == FONT_NUMBER || property == SIZE_HALF_POINTS || property == RAISED_HALF_POINTS;
        setup_field(&fields[field], labels[field], NULL, numeric ? FIELD_TEXT : FIELD_CHECK,
                    property == RAISED_HALF_POINTS ? position_choices : NULL, numeric ? character_allowed : NULL);
        if (value == MIXED) continue;
        if (property == FONT_NUMBER) {
            size_t length;
            strcpy(fields[field].value, "Font ");
            length = decimal(fields[field].value + 5, (size_t)value);
            fields[field].value[5 + length] = 0;
        } else if (property == SIZE_HALF_POINTS) points_write(fields[field].value, value * 10);
        else if (property == RAISED_HALF_POINTS) {
            if (value == 0 || value == 6 || value == -6)
                strcpy(fields[field].value, position_choices[value == 0 ? 0 : value == 6 ? 1 : 2]);
            else points_write(fields[field].value, value * 10);
        } else strcpy(fields[field].value, value ? "On" : "Off");
    }
}

/* Fill the paragraph form with the same measurements and keeps as the earlier editor. */
static void paragraph_fields(BoxField *fields, const int *common) {
    static const char *const labels[] = {
        "&Alignment", "&Left", "&Right", "&First line", "Between line&s", "&Before the paragraph",
        "Af&ter the paragraph", "&Keep its lines on one page", "Keep with the &next paragraph"
    };
    int field;
    for (field = 0; field < PARAGRAPH_PROPERTIES; ++field) {
        int value = common[field];
        const char *heading = field == INDENT_LEFT ? "Indents" : field == LINE_SPACING ? "Spacing" :
                              field == KEEP_TOGETHER ? "Page breaks" : NULL;
        const char *const *choices = field == ALIGNMENT ? alignment_choices : field == INDENT_FIRST ? first_choices :
                                    field <= INDENT_RIGHT ? indent_choices : field == LINE_SPACING ? spacing_choices :
                                    field <= SPACE_AFTER ? space_choices : NULL;
        setup_field(&fields[field], labels[field], heading,
                    field == ALIGNMENT ? FIELD_CHOICE : field >= KEEP_TOGETHER ? FIELD_CHECK : FIELD_TEXT,
                    choices, field > ALIGNMENT && field < KEEP_TOGETHER ? paragraph_allowed : NULL);
        if (value == MIXED) continue;
        if (field == ALIGNMENT) strcpy(fields[field].value, alignment_choices[value]);
        else if (field >= KEEP_TOGETHER) strcpy(fields[field].value, value ? "On" : "Off");
        else if (field <= INDENT_FIRST) inches_write(fields[field].value, value);
        else if (field == LINE_SPACING && value == SPACING_AUTO) strcpy(fields[field].value, "Auto");
        else if (field == LINE_SPACING && value == ONE_LINE) strcpy(fields[field].value, "Single");
        else if (field == LINE_SPACING && value == ONE_LINE * 3 / 2) strcpy(fields[field].value, "1.5 lines");
        else if (field == LINE_SPACING && value == ONE_LINE * 2) strcpy(fields[field].value, "Double");
        else points_write(fields[field].value, value);
    }
}

/* Submit just the changed fields together as one formatting operation. */
static int format_box(Editor *editor, TextPlace cursor, TextPlace from, TextPlace to, int paragraphs) {
    BoxField fields[MOST_PROPERTIES];
    int values[MOST_PROPERTIES], common[MOST_PROPERTIES], field;
    int count = paragraphs ? (int)PARAGRAPH_PROPERTIES : (int)LETTER_PROPERTIES;
    if (paragraphs) {
        edit_paragraph_values(editor, from.paragraph, to.paragraph, common);
        paragraph_fields(fields, common);
    } else {
        edit_letter_values(editor, from, to, common);
        character_fields(fields, common);
    }
    if (!box_fields(paragraphs ? "Format Paragraph" : "Format Character", fields, count,
                    paragraphs ? "You can type any size, such as 2 cm or 18 pt. Arrows show the usual ones." :
                                 "A field left empty stays as it is in the text.")) return EDIT_NOTHING;
    for (field = 0; field < MOST_PROPERTIES; ++field) values[field] = MIXED;
    for (field = 0; field < count; ++field) {
        int value;
        if (!fields[field].changed || !*fields[field].value) continue;
        if (paragraphs && paragraph_value(field, fields[field].value, &value)) values[field] = value;
        else if (!paragraphs && character_value(field, fields[field].value, &value))
            values[character_properties[field]] = value;
    }
    for (field = 0; field < count && values[field] == MIXED; ++field) {}
    if (field == count) return EDIT_NOTHING;
    if (paragraphs) return edit_format_paragraphs(editor, cursor, from.paragraph, to.paragraph, values);
    if (values[CAPITALS] == 1) values[SMALL_CAPITALS] = 0;
    else if (values[SMALL_CAPITALS] == 1) values[CAPITALS] = 0;
    return edit_format_letters(editor, cursor, from, to, values);
}
