/* Typing, in Draft view and with layout_view.c in Layout view. Only the visible lines are kept, as places in the text. */
#include "insert.h"
#include "window.h"
#include "format_box.h"
#include "key_help.h"
#include "manual_view.h"
#include "layout_view.h"
#include "paragraph_boxes.h"
#include "memory.h"
#include "menu.h"
#include "pdf_command.h"
#include "print_command.h"
#include "preview.h"
#include "properties.h"
#include "screen.h"
#include "store.h"
#include "window_parts.h"
#include "word_file.h"
#include "word_count.h"
#include "spelling_command.h"
#include "preferences.h"
#include "hidden_view.h"
#include "view_settings.h"
#ifdef _WIN32
#include "clipboard.h"
#endif
#include "color_model.h"
#include "start_screen.h"
#include "settings.h"
#include <string.h>

enum { SMALLEST_HEIGHT = 25, SMALLEST_WIDTH = 80 };
static const char layout_message[] = " Esc  Menus    Ctrl+L  Draft    Ctrl+S  Save    Ctrl+F  Search";
static const char usual_message[] = " Esc  Menus    F1  Keys    Ctrl+S  Save    Ctrl+F  Search";
static Window *asking_window; /* The one that asks for a missing disk. */

/* ---- Finding the lines ---- */

/* Notes an edit for the printed pages that were worked out ahead. It is followed later, together with those after it. */
static void note_for_paper(KeptSheets *kept, uint32_t from, uint32_t behind) {
    if (!kept->has_edits || from < kept->from) kept->from = from;
    if (!kept->has_edits || behind < kept->behind) kept->behind = behind;
    kept->has_edits = 1;
    kept->is_useless = 0;
}

/* Starts line breaking again, after the text or its formats have changed. If only letters inside one paragraph came
   or went, fewer lines have to be counted again. */
static void begin_lines(Window *window, int is_typing) {
    uint32_t from, behind;
    PagePoint asked;
    window->is_above_right = 0;
    lines_begin(&window->breaker, &window->editor->document);
    lines_remember(&window->breaker);
    window->breaker.long_pages = window->pages.long_pages;
    if (!edit_changes(window->editor, &from, &behind)) return;
    note_for_paper(&window->kept_pages, from, behind);
    asked = window->pages.asked;
    pages_edited(&window->pages, from, behind, is_typing);
    window->is_above_right = is_typing && !memcmp(&asked, &window->pages.asked, sizeof asked) && !window->pages.has_moved;
    if (window->layout) layout_edited(window, from, behind, is_typing);
}

/* Makes the window draw all its rows anew. */
static void forget_rows(Window *window) {
    int number;
    lines_remember(&window->breaker);
    for (number = 0; number <= window->row_count; ++number) window->rows[number].is_known = window->rows[number].is_typed_in = window->rows[number].is_text_right = 0;
}

/* Finds the lines again if page numbers got more or fewer digits. */
static void follow_page_numbers(Window *window) {
    if (!window->pages.has_moved) return;
    window->pages.has_moved = 0;
    window->breaker.is_same_paragraph = 0;
    forget_rows(window);
    window->top = line_containing(&window->breaker, window->top);
}

/* 1 if a row comes before another place in the text, counted in rows too. */
static int row_is_before(const Row *row, uint32_t start, int part) {
    return row->line.start < start || (row->line.start == start && row->part < part);
}

/* Fits the known rows from `number` on to a line that starts at `start`: drops those that come before its row `part`,
   and makes room if the next one comes behind that. So lines that only move aren't worked out again. */
static void line_up_rows(Window *window, int number, uint32_t start, int part) {
    Row *row = &window->rows[number];
    const int count = window->row_count - number;
    int dropped = 0;
    if (!row->is_known) return;
    while (dropped < count && row[dropped].is_known && row_is_before(&row[dropped], start, part)) ++dropped;
    if (dropped) {
        memmove(row, row + dropped, (size_t)(count - dropped) * sizeof *row);
        for (; dropped; --dropped) window->rows[window->row_count - dropped].is_known = 0;
    }
    if (!row->is_known || row->line.start <= start) return;
    memmove(row + 1, row, (size_t)(count - 1) * sizeof *row);
    row->is_known = 0;
}

/* 1 if a row above or below the text of a line looks the same with the new line: such a row shows no letters. */
static int is_same_space(const Row *row, const TextLine *line, int part) {
    const TextLine *old = &row->line;
    return row->is_typed_in && part && row->part == part && !line->picture_rows && !old->picture_rows && row_kind(old, part) == row_kind(line, part) &&
        old->format == line->format && old->page_width == line->page_width && old->break_kind == line->break_kind &&
        old->meets_above == line->meets_above && old->meets_below == line->meets_below;
}

/* 1 if a frame's line stands at the edge of a page, away from the frame that touches it in the text. */
static int is_at_page_edge(const TextLine *line, int part, const Row *row) {
    if ((!line->meets_above && !line->meets_below) || !part) return 0;
    return part < 0 ? row->page_line == 1 : row->page_line == (unsigned)line->page_height;
}

/* Gives a row its line and which of that line's rows it is. */
static void set_row(Row *row, const TextLine *line, int part, int is_page_rule, const PagePoint *point) {
    row->page_line = point->page ? (int)point->used < line->page_height ? point->used + 1u : (unsigned)line->page_height : 0;
    if (row->is_apart != is_at_page_edge(line, part, row)) {
        row->is_apart = !row->is_apart;
        row->painted_at = -1;
    }
    if ((row->is_known || row->is_text_right) && row->part == part && row->is_page_rule == is_page_rule && row->page == point->page && !row->is_empty &&
        !memcmp(&row->line, line, sizeof *line)) {
        row->is_text_right = 0;
        row->is_known = 1;
        return;
    }
    row->is_text_right = 0;
    if (row->is_page_rule || is_page_rule || row->is_empty || !is_same_space(row, line, part)) row->painted_at = -1;
    row->is_typed_in = 0;
    row->line = *line;
    row->part = part;
    row->is_page_rule = is_page_rule;
    row->page = point->page;
    row->is_known = 1;
}

/* Notes that a row is below the end of the text. */
static void empty_row(Row *row) {
    if (!row->is_empty) row->painted_at = -1;
    row->is_empty = 1;
    row->is_known = 0;
}

/* The first row from which on all are known, or empty. */
static int first_settled_row(const Window *window) {
    int number = window->row_count;
    while (number && (window->rows[number - 1].is_known || window->rows[number - 1].is_empty)) --number;
    return number;
}

/* 1 if a row that begins a line, and so all below it, are what they were: the same text on the same line of the same page. */
static int is_settled_row(const Row *row, uint32_t start, const PagePoint *point) {
    return row->is_known && !row->is_empty && !row->is_page_rule && row->line.start == start && row->part == -rows_above(&row->line) &&
        point->page && row->page == point->page && row->page_line == point->used + 1u && (int)point->used < row->line.page_height;
}

/* After a typed letter, the row from which on lines must be looked at: all above are what they were. Else 0. */
static int first_changed_row(Window *window) {
    const Row *rows = window->rows;
    int number;
    if (!window->is_typing || !window->pages_known || !window->is_above_right || rows[0].line.start != window->top || rows[0].part != window->top_part) return 0;
    for (number = 0; number < window->row_count && rows[number].is_known && !rows[number].is_empty; ++number) {}
    if (!number || number == window->row_count || rows[number].is_empty || !rows[number].starts_line || rows[number - 1].is_page_rule ||
        rows[number - 1].line.next != rows[number].line.start) return 0;
    /* Whether a paragraph that stays together fits on its page depends on all its lines. */
    return paragraph_shape(&window->breaker, rows[number].line.format)->keeps & KEEP_LINES ? 0 : number;
}

/* Finds the lines of all rows from the top one, keeping those that are known, and their pages. */
static void lay_out(Window *window) {
    uint32_t start = window->top;
    int number, part = window->top_part, is_new_line = 1, is_behind_end = 0, is_entered = 0;
    PagePoint point, before;
    TextLine line;
    memset(&point, 0, sizeof point);
    number = first_changed_row(window);
    if (number) {
        start = window->rows[number].line.start;
        point = window->rows[number].before;
    }
    for (; number < window->row_count; ++number) {
        Row *row = &window->rows[number];
        const int starts_line = is_new_line;
        int is_rule = 0;
        before = point;
        if (is_behind_end) { empty_row(row); continue; }
        /* A letter seldom changes anything below its own line. */
        if (window->is_typing && number && is_new_line && window->pages_known && is_settled_row(row, start, &point) &&
            first_settled_row(window) <= number) return;
        line_up_rows(window, number, start, is_new_line ? -32767 : part);
        if (is_new_line) {
            memset(&line, 0, sizeof line);
            if (row->is_known) memcpy(&line, &row->line, sizeof line);
            else line = line_from(&window->breaker, start);
            if (number) part = -rows_above(&line);
            else if (part < -rows_above(&line)) part = -rows_above(&line);
            else if (part > rows_below(&line)) part = rows_below(&line);
        }
        if (!number) {
            window->top_part = part;
            window->pages_known = pages_find(&window->pages, &line, part, &point);
            if (!window->pages_known) memset(&point, 0, sizeof point);
        }
        if (window->pages_known && !is_entered) is_rule = pages_enter_row(&window->pages, &line, part, &point);
        if (!number) window->top_is_rule = is_rule = is_rule && window->top_is_rule;
        set_row(row, &line, part, is_rule, &point);
        row->is_empty = 0;
        row->before = before;
        row->starts_line = starts_line;
        is_entered = is_rule;
        is_new_line = !is_rule && part == rows_below(&line);
        is_behind_end = is_new_line && line.final;
        if (is_rule) continue;
        if (window->pages_known) pages_leave_row(&window->pages, &line, part, &point);
        if (is_new_line) start = line.next; else ++part;
    }
    window->below = point;
}

/* 1 if a place is on a line. */
static int is_on_line(const TextLine *line, uint32_t place) {
    return place >= line->start && (place < line->next || line->final);
}

/* Finds the visible row with the cursor's text, or -1. */
static int find_cursor_row(const Window *window) {
    int number;
    for (number = 0; number < window->row_count && !window->rows[number].is_empty; ++number)
        if (!window->rows[number].part && !window->rows[number].is_page_rule && is_on_line(&window->rows[number].line, window->cursor)) return number;
    return -1;
}

/* Goes to the next row of the text, and moves the page count over the present one. Returns 0 at the end. */
static int next_row(Window *window, TextLine *line, int *part, PagePoint *point) {
    if (window->pages_known) pages_leave_row(&window->pages, line, *part, point);
    if (*part < rows_below(line)) { ++*part; return 1; }
    if (line->final) return 0;
    *line = line_from(&window->breaker, line->next);
    *part = -rows_above(line);
    return 1;
}

/* Moves the page count on to a row. Returns the rows this takes on the screen: 2 if a page rule comes first. */
static int enter_row(Window *window, const TextLine *line, int part, PagePoint *point) {
    return window->pages_known && pages_enter_row(&window->pages, line, part, point) ? 2 : 1;
}

/* If the cursor is at most a screen below the last visible row, moves the text up until it shows. Returns 0 if not. */
static int scroll_to_cursor(Window *window) {
    const Row *last = &window->rows[window->row_count - 1];
    PagePoint point = window->below;
    TextLine line;
    int count = 0, part, is_new = 0;
    if (last->is_empty || window->cursor < last->line.start) return 0;
    line = last->line;
    part = last->part;
    if (is_on_line(&line, window->cursor) && part >= 0 && !last->is_page_rule) return 0;
    if (!last->is_page_rule) { /* Behind the last row the count is known already. */
        if (part < rows_below(&line)) ++part;
        else if (line.final) return 0;
        else {
            line = line_from(&window->breaker, line.next);
            part = -rows_above(&line);
        }
    }
    for (;;) {
        if (is_new && !next_row(window, &line, &part, &point)) return 0;
        is_new = 1;
        count += enter_row(window, &line, part, &point);
        if (count >= window->row_count) return 0;
        if (!part && is_on_line(&line, window->cursor)) break;
    }
    window->top = window->rows[count].line.start;
    window->top_part = window->rows[count].part;
    window->top_is_rule = window->rows[count].is_page_rule;
    lay_out(window);
    return 1;
}

/* Moves the top back by a number of visible rows, page rules included, or as many as there are. */
static void top_back(Window *window, int count) {
    const uint32_t old_top = window->top;
    const int old_part = window->top_part, old_is_rule = window->top_is_rule;
    PagePoint point, first;
    TextLine line, first_line;
    int part, rows = 0;
    rows_back(&window->breaker, &window->top, &window->top_part, count);
    first_line = line = line_from(&window->breaker, window->top);
    part = window->top_part;
    window->top_is_rule = 1;
    window->pages_known = pages_find(&window->pages, &line, part, &first);
    if (!window->pages_known) return;
    point = first;
    while (line.start < old_top || (line.start == old_top && part < old_part)) {
        rows += enter_row(window, &line, part, &point);
        if (!next_row(window, &line, &part, &point)) break;
    }
    if (enter_row(window, &line, part, &point) == 2 && !old_is_rule) ++rows;
    /* With the page rules it was too far. */
    for (line = first_line, part = window->top_part; rows > count; ) {
        const int taken = enter_row(window, &line, part, &first);
        if (taken == 2 && rows == count + 1) { window->top_is_rule = 0; break; }
        rows -= taken;
        if (!next_row(window, &line, &part, &first)) break;
    }
    window->top = line.start;
    window->top_part = part;
}

/* If the cursor is on the top line, shows the rows above that line's text too. */
static void show_rows_above(Window *window) {
    const int above = rows_above(&window->rows[0].line);
    int number, rows = above; /* There may be a page rule among them. */
    for (number = 0; number < window->cursor_row; ++number) rows += window->rows[number].is_page_rule;
    if (window->rows[window->cursor_row].line.start != window->top || window->top_part <= -above || rows + 1 >= window->row_count) return;
    window->top_part = -above;
    lay_out(window);
    window->cursor_row = find_cursor_row(window);
}

/* Lays out the rows with the cursor among them, moving the text no more than needed. */
static void show_cursor_line(Window *window) {
    if (window->cursor < window->top) {
        window->top = line_containing(&window->breaker, window->cursor);
        window->top_part = window->top_is_rule = 0;
    }
    lay_out(window);
    window->cursor_row = find_cursor_row(window);
    if (window->cursor_row < 0) {
        if (!scroll_to_cursor(window)) {
            window->top = line_containing(&window->breaker, window->cursor);
            window->top_part = window->top_is_rule = 0;
            top_back(window, window->row_count - 1);
            lay_out(window);
        }
        window->cursor_row = find_cursor_row(window);
    }
    if (window->cursor_row < 0) { /* Counted from the top, the lines of a very long paragraph can break elsewhere. */
        window->top = line_containing(&window->breaker, window->cursor);
        window->top_part = 0;
        lay_out(window);
        window->cursor_row = find_cursor_row(window);
    }
    if (window->cursor_row < 0) window->cursor_row = 0;
    show_rows_above(window);
}

/* Finds the cursor's row after the mouse moved the text. Out of sight its line is kept behind the visible ones, for the bars. */
static void find_scrolled_cursor(Window *window) {
    Row *own = &window->rows[window->row_count];
    PagePoint point;
    TextLine line;
    window->cursor_row = find_cursor_row(window);
    if (window->cursor_row >= 0) return;
    window->cursor_row = window->row_count;
    if (own->is_known && own->page && is_on_line(&own->line, window->cursor)) return;
    line = line_from(&window->breaker, line_containing(&window->breaker, window->cursor));
    if (pages_find(&window->pages, &line, 0, &point)) pages_enter_row(&window->pages, &line, 0, &point);
    else memset(&point, 0, sizeof point);
    set_row(own, &line, 0, 0, &point);
}

/* Goes back to the cursor. */
static void end_scrolling(Window *window) {
    if (!window->is_scrolled) return;
    window->is_scrolled = 0;
    if (window->layout) { layout_find_cursor(window); return; }
    show_cursor_line(window);
}

void begin_scrolling(Window *window) { window->is_scrolled = 1; }

/* Makes a row that is visible now the first one. */
static void begin_at_row(Window *window, int number) {
    const Row *row = &window->rows[number];
    window->top = row->line.start;
    window->top_part = row->part;
    window->top_is_rule = row->is_page_rule;
    lay_out(window);
}

/* How many rows are empty, below the end of the text. */
static int empty_rows(const Window *window) {
    int count = 0;
    while (count < window->row_count && window->rows[window->row_count - 1 - count].is_empty) ++count;
    return count;
}

/* The end of the text goes no higher than the last row. */
void scroll_rows(Window *window, int rows) {
    if (window->layout) { layout_scroll(window, rows); return; }
    begin_scrolling(window);
    if (rows < 0) { top_back(window, -rows); lay_out(window); }
    while (rows > 0 && !empty_rows(window)) {
        const Row *last = &window->rows[window->row_count - 1];
        const int step = rows < window->row_count ? rows : window->row_count - 1;
        if (last->line.final && last->part == rows_below(&last->line)) break;
        begin_at_row(window, step);
        rows -= step;
        if (empty_rows(window)) { top_back(window, empty_rows(window)); lay_out(window); }
    }
}

void scroll_columns(Window *window, int first) {
    const int last = window->page_width - window->text_width;
    int number;
    if (first > last) first = last;
    if (first < 0) first = 0;
    if (first == window->first_column) return;
    begin_scrolling(window);
    window->first_column = first;
    for (number = 0; number < window->row_count; ++number) window->rows[number].painted_at = -1;
    paint_empty_window(window);
}

/* The bar measures the text in bytes, so the text goes to the line at that share of it. */
void scroll_to_thumb(Window *window, int thumb) {
    const int travel = window->row_count - 2 - window->shown_thumb_length;
    const uint32_t length = window->editor->document.length;
    if (window->layout) { layout_scroll_to_thumb(window, thumb); return; }
    begin_scrolling(window);
    window->top = thumb >= travel ? length : thumb ? length / (uint32_t)travel * (uint32_t)thumb : 0;
    window->top = line_containing(&window->breaker, window->top);
    window->top_part = window->top ? 0 : -32767;
    window->top_is_rule = 0;
    if (thumb >= travel) top_back(window, window->row_count - 1);
    lay_out(window);
    if (empty_rows(window)) { top_back(window, empty_rows(window)); lay_out(window); }
}

/* The column of a place on a line. */
static int column_of(Window *window, const TextLine *line, uint32_t place) {
    uint32_t scan;
    LineWalk walk;
    if (line->picture_rows) return line->left_edge + line->moved + (place < line->end ? 0 : line->picture_width);
    walk_begin(&walk, line);
    for (scan = line->start; scan < place && scan < line->end; ++scan) walk_letter(&window->breaker, &walk, scan, text_byte(&window->breaker.text, scan));
    return WALK_COLUMN(&walk);
}

uint32_t place_at_column(Window *window, const TextLine *line, int wanted) {
    TextReader *text = &window->breaker.text;
    uint32_t place = line->start, limit = line->end;
    LineWalk walk;
    if (line->break_kind) return place;
    if (line->picture_rows) return line->last && wanted > line->left_edge + line->moved + line->picture_width / 2 ? line->end : place;
    if (!line->last && limit == line->next && limit > place) --limit; /* The place behind it is on the next line. */
    walk_begin(&walk, line);
    for (; place < limit; ++place) {
        const int before = WALK_COLUMN(&walk), behind = walk_letter(&window->breaker, &walk, place, text_byte(text, place));
        if (behind > wanted) return wanted > before && behind - wanted <= wanted - before ? place + 1 : place; /* A tab is wide. */
    }
    return place;
}

/* ---- Painting ---- */

/* Gets the selection in the order of the text, or the cursor twice. Returns 1 if anything is selected. */
int selection_range(const Window *window, uint32_t *from, uint32_t *to) {
    *from = *to = window->cursor;
    if (window->is_selecting) {
        if (window->anchor < window->cursor) *from = window->anchor; else *to = window->anchor;
    }
    return *from < *to;
}

/* The row needs painting if this has changed. */
void select_in_row(Row *row, uint32_t from, uint32_t to) {
    const TextLine *line = &row->line;
    uint32_t low = from > line->start ? from : line->start, high = to < line->end ? to : line->end;
    const int mark = !row->is_empty && !row->part && !row->is_page_rule && line->last && line->next > line->end && line->end >= from && line->end < to;
    if (row->is_empty || row->is_page_rule || (row->part && !line->picture_rows) || low >= high) low = high = 0;
    if (low != row->selected_from || high != row->selected_to || mark != row->selected_mark) row->painted_at = -1;
    row->selected_from = low;
    row->selected_to = high;
    row->selected_mark = mark;
}

/* Moves rows that are on the screen already to their new places. Those that stay, like the ones above a new line, aren't touched. */
static void move_painted_rows(Window *window) {
    const int width = window->width - (view_settings.window_borders || view_settings.vertical_scroll);
    Row *rows = window->rows;
    int first, behind, number;
    for (first = 0; first < window->row_count; first = behind) {
        const int old = rows[first].painted_at, distance = first - old;
        int top, bottom;
        behind = first + 1;
        if (old < 0 || !distance) continue;
        while (behind < window->row_count && rows[behind].painted_at == behind - distance) ++behind;
        top = distance > 0 ? old : first;
        bottom = distance > 0 ? behind : behind - distance;
        if (!screen_move_rows(window->text_top + top, 0, bottom - top, width, distance)) return;
        /* What was painted where they are now is gone. */
        for (number = 0; number < window->row_count; ++number)
            if (rows[number].painted_at >= first && rows[number].painted_at < behind) rows[number].painted_at = -1;
        for (number = first; number < behind; ++number) rows[number].painted_at = number;
    }
}

/* Paints the rows that have changed. */
static void paint_rows(Window *window) {
    uint32_t from, to;
    int number;
    selection_range(window, &from, &to);
    if (from < to || window->shows_selection)
        for (number = 0; number < window->row_count; ++number) select_in_row(&window->rows[number], from, to);
    window->shows_selection = from < to;
    move_painted_rows(window);
    for (number = 0; number < window->row_count; ++number) {
        Row *row = &window->rows[number];
        if (row->painted_at != number) paint_row(window, row, window->text_top + number);
        row->painted_at = number;
    }
}

/* Moves the page sideways if it is wider than the window and the cursor would be outside. A line that fits in the window brings
   the page back to its usual place, as after a single wide page. */
static void show_cursor_column(Window *window, int column) {
    int first = window->first_column, number;
    if (window->line_left + window->rows[window->cursor_row].line.page_width + window->overflow < window->text_width) first = 0;
    if (column < first) first = column;
    if (column >= first + window->text_width) first = column - window->text_width + 1;
    if (first == window->first_column) return;
    window->first_column = first;
    for (number = 0; number < window->row_count; ++number) window->rows[number].painted_at = -1;
    paint_empty_window(window);
}

/* Makes room for the longest line in view. */
static void follow_long_lines(Window *window) {
    int longest = window->overflow, number;
    if (window->layout) longest = layout_overflow(window);
    else for (number = 0; number < window->row_count; ++number) {
        const Row *row = &window->rows[number];
        const int overflow = row->is_empty || row->part || row->is_page_rule ? 0 : line_overflow(&window->breaker, &row->line);
        if (overflow > longest) longest = overflow;
    }
    if (longest <= window->overflow) return;
    window->overflow = longest;
    place_bars(window);
    for (number = 0; number < window->row_count; ++number) window->rows[number].painted_at = -1;
    paint_empty_window(window);
}

/* Centers the page of another size that the cursor went to. */
static void follow_section(Window *window) {
    const int old_left = window->text_left, old_width = window->text_width;
    int number;
#ifdef _WIN32
    fit_letters_to_paper(window);
#endif
    if (section_whole(&window->editor->document, window->cursor) == window->section_whole) return;
    place_bars(window);
    if (window->text_left == old_left && window->text_width == old_width) return;
    for (number = 0; number < window->row_count; ++number) window->rows[number].painted_at = -1;
    paint_empty_window(window);
}

/* Finds the rows to show in Draft view, and among them the cursor's. */
static void find_rows(Window *window) {
    int tries = 0;
    do { /* Finding the lines can count pages, and that can change the lines. */
        follow_page_numbers(window);
        if (window->is_scrolled) { lay_out(window); find_scrolled_cursor(window); }
        else show_cursor_line(window);
    } while (window->pages.has_moved && ++tries < 4);
}

static void follow_letters(Window *window);

/* Puts everything on the screen, and the cursor in its place. */
static void draw_window(Window *window) {
    int column, place, row;
    if (window->is_undrawn) follow_letters(window);
    if (!view_settings.hidden_text) hidden_follow_cursor(window);
    follow_section(window);
    if (window->layout) layout_find_cursor(window); else find_rows(window);
    if (lines_hidden_cancelled) { hidden_finish_cancel(window); return; }
    window->is_typing = 0;
    if (printer_breaks_active()) follow_long_lines(window);
    column = column_of(window, &window->rows[window->cursor_row].line, window->cursor);
    place = window->line_left + column;
    if (!window->is_scrolled) show_cursor_column(window, place);
    if (!window->has_typed_letter || window->shown_letters < 0) paint_ribbon(window);
    paint_title(window);
    paint_ruler(window);
    if (window->layout) layout_paint(window); else paint_rows(window);
    paint_scroll_bars(window);
    paint_status(window, column);
    paint_message(window, window->message ? window->message : window->layout ? layout_message : usual_message);
    window->has_typed_letter = 0;
    place -= window->first_column;
    row = window->layout ? layout_cursor_row(window) : window->cursor_row < window->row_count ? window->text_top + window->cursor_row : -1;
    screen_cursor(place >= 0 && place < window->text_width ? row : -1, window->text_left + place);
    screen_show();
}

/* Places everything anew, after the screen's size, the visible bars or the page's width have changed.
   Returns 0 if there is no memory; then nothing changes. */
static int arrange_window(Window *window) {
    Window placed = *window;
    Row *rows;
    int number;
    place_bars(&placed);
    rows = memory_resize(window->rows, ((size_t)placed.row_count + 1) * sizeof *rows);
    if (!rows) return 0;
    placed.rows = rows;
    *window = placed;
    memset(rows, 0, ((size_t)window->row_count + 1) * sizeof *rows);
    for (number = 0; number < window->row_count; ++number) rows[number].painted_at = -1;
    window->cursor_row = 0;
    begin_lines(window, 0);
    if (!window->layout) window->top = line_containing(&window->breaker, window->top);
    paint_empty_window(window);
    return 1;
}

/* Takes over the screen's size. Returns 0 if it is too small or there is no memory; then nothing changes. */
static int resize_window(Window *window) {
    int height, width;
    const int old_height = window->height, old_width = window->width;
    screen_size(&height, &width);
    if (height < SMALLEST_HEIGHT || width < SMALLEST_WIDTH) return 0;
    window->height = height;
    window->width = width;
    if (arrange_window(window)) return 1;
    window->height = old_height;
    window->width = old_width;
    return 0;
}

void redraw_all(void *context) {
    if (resize_window(context)) draw_window(context);
}

Backdrop window_backdrop(Window *window) {
    Backdrop backdrop;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    return backdrop;
}

void refresh_styles(Window *window) {
    begin_lines(window, 0);
    window->shown_style = window->shown_alignment = -1;
    window->shown_letters = -1;
    if (!resize_window(window)) forget_rows(window);
}

void show_from_start(Window *window) {
    window->top = window->cursor = window->anchor = 0;
    window->top_part = -32767; /* From its first row, whatever that is. */
    window->top_is_rule = 0;
    pages_begin(&window->pages, &window->editor->document);
    window->kept_pages.is_valid = window->kept_pages.is_useless = 0;
    window->is_selecting = window->first_column = window->is_scrolled = window->overflow = 0;
    window->wanted_column = -1;
    if (window->layout) layout_restart(window);
    if (!resize_window(window)) forget_rows(window);
}

/* Switches between Draft and Layout view. */
static void switch_view(Window *window) {
    if (window->layout) layout_end(window);
    else if (!layout_begin(window)) { window->message = "There isn't enough memory for Layout view."; return; }
    window->wanted_column = -1;
    view_settings.layout = window->layout != NULL;
    if (!view_save()) window->message = settings_failure();
    if (!resize_window(window)) forget_rows(window);
}

/* Asks for a disk that can't be used. Returns 1 to try again. */
static int ask_for_disk(const char *path) {
    Window *window = asking_window;
    char text[80];
    const size_t length = strlen(path);
    uint32_t key;
    if (!window || !window->rows) return 0;
    strcpy(text, "Can't use the disk with ");
    strcat(text, length > 24 ? path + length - 24 : path);
    strcat(text, ". Enter tries again, Esc stops.");
    paint_message(window, text);
    screen_show();
    do key = screen_key(); while (key != 13 && key != 27);
    paint_message(window, "");
    return key == 13;
}

/* ---- Moving the cursor ---- */

/* Moves up or down by one line, staying in the same column. */
static void move_by_line(Window *window, int is_up) {
    const TextLine *present = &window->rows[window->cursor_row].line;
    TextLine line = *present;
    if (window->layout) { layout_move_by_line(window, is_up); return; }
    if (is_up) line = line_from(&window->breaker, lines_back(&window->breaker, present->start, 1));
    else if (!line.final) line = line_from(&window->breaker, line.next);
    window->cursor = place_at_column(window, &line, window->wanted_column);
}

/* Moves the text by a screen, of which two rows stay visible, as in Word. The cursor stays where it is on the screen as
   far as there is text. */
static void move_by_screen(Window *window, int is_up) {
    enum { ROWS_KEPT = 2 };
    const Row *kept = &window->rows[window->row_count - ROWS_KEPT];
    const Row *last = &window->rows[window->row_count - 1];
    int row = window->cursor_row;
    if (window->layout) { layout_move_by_screen(window, is_up); return; }
    if (is_up) {
        if (!window->top && window->top_part == -rows_above(&window->rows[0].line)) row = 0;
        top_back(window, window->row_count - ROWS_KEPT);
    } else if (last->is_empty || (last->line.final && last->part == rows_below(&last->line))) row = window->row_count - 1;
    else {
        window->top = kept->line.start;
        window->top_part = kept->part;
        window->top_is_rule = kept->is_page_rule;
    }
    lay_out(window);
    while (window->rows[row].is_empty) --row;
    /* Prefer a row with text, or the text would have to move again. */
    if (window->rows[row].part > 0) { while (row && window->rows[row].part) --row; }
    else while ((window->rows[row].part || window->rows[row].is_page_rule) && row + 1 < window->row_count && !window->rows[row + 1].is_empty) ++row;
    window->cursor = place_at_column(window, &window->rows[row].line, window->wanted_column);
}

/* The line of a picture around a place. Returns 0 if that is no picture. */
static int is_in_picture(const Window *window, uint32_t place) {
    const TextLine *line = &window->rows[window->cursor_row].line;
    return line->picture_rows && place >= line->start && place <= line->end;
}

/* Finds the picture that Backspace or Delete would touch, because it goes as a whole. Returns 0 if there is none. */
static int picture_beside(Window *window, int is_backspace, uint32_t *from, uint32_t *to) {
    TextLine line = window->rows[window->cursor_row].line;
    if (is_backspace) { /* The cursor after a picture stands at the start of its caption. */
        if (!window->cursor || window->cursor != line.start) return 0;
        line = line_from(&window->breaker, line_containing(&window->breaker, window->cursor - 1));
    }
    if (!line.picture_rows || window->cursor != (is_backspace ? line.end : line.start)) return 0;
    *from = line.start;
    *to = line.end;
    return 1;
}

/* One letter, mark or break to the left. A picture counts as one letter. */
static void move_left(Window *window) {
    TextReader *text = &window->breaker.text;
    const TextLine *line = &window->rows[window->cursor_row].line;
    if (!window->cursor) return;
    if (window->cursor > line->start && is_in_picture(window, window->cursor)) { window->cursor = line->start; return; }
    window->cursor -= starts_paragraph(text, window->cursor) && text_byte(text, window->cursor - 1) == LETTER_LF ? 2 : 1;
    if (window->cursor < line->start) { /* A picture's line may come before. */
        const TextLine before = line_from(&window->breaker, line_containing(&window->breaker, window->cursor));
        if (before.picture_rows && window->cursor < before.end) window->cursor = before.start;
    }
}

/* Moves the cursor one letter to the right; a picture counts as one. */
static void move_right(Window *window) {
    TextReader *text = &window->breaker.text;
    const TextLine *line = &window->rows[window->cursor_row].line;
    if (window->cursor >= window->editor->document.length) return;
    if (window->cursor < line->end && is_in_picture(window, window->cursor)) { window->cursor = line->end; return; }
    window->cursor += text_byte(text, window->cursor) == LETTER_CR && text_byte(text, window->cursor + 1) == LETTER_LF ? 2 : 1;
}

int is_word_byte(int byte) {
    return byte >= 128 || (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || byte == '_';
}

/* What a letter is when the cursor moves by words. */
enum { PART_END, PART_SPACE, PART_WORD, PART_SIGN };

/* The part that the letter at a place belongs to: a paragraph's or page's end, a space, a word, or a run of other signs. */
static int part_at(TextReader *text, uint32_t place) {
    const int letter = text_byte(text, place);
    if (letter < 0 || (letter >= LETTER_LF && letter <= LETTER_COLUMN_BREAK)) return PART_END; /* All kinds of breaks. */
    if (letter == ' ' || letter == '\t') return PART_SPACE;
    /* The apostrophe in "don't" is part of the word. */
    if (letter == '\'' && place && is_word_byte(text_byte(text, place - 1)) && is_word_byte(text_byte(text, place + 1))) return PART_WORD;
    return is_word_byte(letter) ? PART_WORD : PART_SIGN;
}

/* Moves to the start of the next word. The end of a paragraph is a stop of its own, and a picture counts as one letter. */
static void move_word_right(Window *window) {
    TextReader *text = &window->breaker.text;
    const uint32_t length = window->editor->document.length;
    const int part = window->cursor < length ? part_at(text, window->cursor) : PART_END;
    if (part == PART_END || (window->cursor < window->rows[window->cursor_row].line.end && is_in_picture(window, window->cursor))) {
        move_right(window);
        return;
    }
    while (window->cursor < length && part_at(text, window->cursor) == part) ++window->cursor;
    while (window->cursor < length && part_at(text, window->cursor) == PART_SPACE) ++window->cursor;
}

/* Moves to the start of this word, or of the one before. */
static void move_word_left(Window *window) {
    TextReader *text = &window->breaker.text;
    const uint32_t old = window->cursor;
    TextLine line;
    int part;
    if (!old) return;
    if (part_at(text, old - 1) == PART_END || is_in_picture(window, old)) { move_left(window); return; }
    while (window->cursor && part_at(text, window->cursor - 1) == PART_SPACE) --window->cursor;
    part = window->cursor ? part_at(text, window->cursor - 1) : PART_END;
    if (part != PART_END) while (window->cursor && part_at(text, window->cursor - 1) == part) --window->cursor;
    /* A picture may stand before its caption in the same paragraph. The cursor stops between them, and then before the picture. */
    line = line_from(&window->breaker, line_containing(&window->breaker, window->cursor));
    if (line.picture_rows && window->cursor < line.end) window->cursor = old > line.end ? line.end : line.start;
}

/* Moves the cursor by one of the cursor keys. */
static void move_cursor(Window *window, uint32_t key) {
    if (!view_settings.hidden_text && hidden_move_cursor(window, key)) return;
    const TextLine *line = &window->rows[window->cursor_row].line;
    if (key == KEY_UP || key == KEY_DOWN || key == KEY_PAGE_UP || key == KEY_PAGE_DOWN) {
        if (window->wanted_column < 0) window->wanted_column = column_of(window, line, window->cursor);
        if (key == KEY_UP || key == KEY_DOWN) move_by_line(window, key == KEY_UP);
        else move_by_screen(window, key == KEY_PAGE_UP);
        return;
    }
    if (key == KEY_LEFT) move_left(window);
    if (key == KEY_RIGHT) move_right(window);
    if (key == KEY_CONTROL_LEFT) move_word_left(window);
    if (key == KEY_CONTROL_RIGHT) move_word_right(window);
    if (key == KEY_HOME) window->cursor = line->start;
    if (key == KEY_END) window->cursor = place_at_column(window, line, 32767);
    if (key == KEY_CONTROL_HOME) window->cursor = 0;
    if (key == KEY_CONTROL_END) window->cursor = window->editor->document.length;
    window->wanted_column = -1;
}

/* 1 for the keys that only move the cursor, also with Shift. */
static int is_cursor_key(uint32_t key) {
    if (key >= KEY_SHIFT) key -= KEY_SHIFT;
    return key >= KEY_UP && key <= KEY_CONTROL_RIGHT;
}

/* ---- Editing ---- */

/* Forgets the rows of the line before a row's own. What stands behind a right or centered tab can go on in the next lines and
   moves with them, so with tabs all the paragraph's lines before it are forgotten. */
static void forget_lines_before(Window *window, int number, int has_tabs) {
    Row *rows = window->rows;
    do {
        const uint32_t start = rows[number].line.start;
        uint32_t before;
        while (number && rows[number - 1].line.start == start) --number;
        if (!number || (has_tabs && rows[number - 1].line.last)) return;
        before = rows[number - 1].line.start;
        while (number && rows[number - 1].line.start == before) {
            rows[--number].is_known = 0;
            rows[number].is_text_right = !has_tabs;
        }
    } while (has_tabs);
}

/* 1 if the paragraph around a place has tab stops of its own. */
int paragraph_has_tabs(Window *window, uint32_t place) {
    LineBreaker *breaker = &window->breaker;
    return paragraph_shape(breaker, format_of_paragraph(&breaker->text, place))->tab_count > 0;
}

/* 1 if a frame is visible. Whether it goes on in the next paragraph depends on both. */
static int shows_frame(const Window *window) {
    int number;
    for (number = 0; number < window->row_count && !window->rows[number].is_empty; ++number)
        if (paragraph_shape((LineBreaker *)&window->breaker, window->rows[number].line.format)->border_sides) return 1;
    return 0;
}

/* Where the second visible line starts, or 0. */
static uint32_t second_line(const Window *window) {
    int number;
    for (number = 1; number < window->row_count && !window->rows[number].is_empty; ++number)
        if (window->rows[number].line.start != window->top) return window->rows[number].line.start;
    return 0;
}

/* Keeps the rows that an edit at `place` leaves alone, so that typing works out and draws little. `added` is
   how many bytes the text grew by. If a mark came or went, all of the paragraphs around it may look different. */
static void shift_rows(Window *window, uint32_t place, int added, int is_mark, int has_tabs) {
    int number, touched = 0, start = 0;
    for (number = 0; number < window->row_count && !window->rows[number].is_empty; ++number) {
        Row *row = &window->rows[number];
        TextLine *line = &row->line;
        /* If the mark just above the window goes, the first visible line belongs to the paragraph before. */
        const int is_touched = (line->start <= place && line->next >= place) || (is_mark && added < 0 && line->start == place + 2);
        if (line->start > place) {
            line->start += (uint32_t)(int32_t)added;
            line->end += (uint32_t)(int32_t)added;
            line->next += (uint32_t)(int32_t)added;
            if (line->stretch_to) {
                line->stretch_from += (uint32_t)(int32_t)added;
                line->stretch_to += (uint32_t)(int32_t)added;
            }
        }
        /* A mark that goes gives the lines before it the next paragraph's format. A new one leaves them alone. */
        if (is_touched && is_mark && added < 0) for (; start < number; ++start) window->rows[start].is_known = 0;
        if (is_touched) {
            row->is_known = 0;
            row->is_typed_in = !is_mark;
            /* A word may also go back to the line before. */
            if (!touched && (!window->has_typed_letter || place <= line->start || has_tabs)) forget_lines_before(window, number, has_tabs);
            touched = 1;
        } else if (touched && is_mark) row->is_known = 0;
        if (!line->last) continue;
        if (!is_touched) touched = 0;
        if (!touched) start = number + 1;
    }
}

/* Makes the rows fit the text after an edit. If that was one letter or mark, or several letters typed in a row, `place` says where. */
static void follow_edit(Window *window, uint32_t old_length, int is_simple, uint32_t place, int is_letters) {
    const uint32_t length = window->editor->document.length, old_top = window->top;
    const int added = (int)(int32_t)(length - old_length);
    const int is_mark = !is_letters && (added == 2 || added == -2), is_typing = is_letters || (is_simple && (added == 1 || added == -1));
    const uint32_t second = second_line(window);
    if (window->layout) {
        begin_lines(window, is_typing);
        if (!is_simple && !arrange_window(window)) window->message = "There isn't enough memory for that.";
        return;
    }
    if (!is_simple && widest_section(&window->editor->document) != window->page_width && !arrange_window(window)) window->message = "There isn't enough memory for that.";
    begin_lines(window, is_typing);
    if (is_mark && shows_frame(window)) is_simple = 0;
    if (!is_simple || (!is_mark && !is_typing)) forget_rows(window);
    else {
        const int has_tabs = paragraph_has_tabs(window, place);
        shift_rows(window, place, added, is_mark, has_tabs);
        window->is_typing = !is_mark;
        if ((!is_mark || added > 0) && !has_tabs && second && place > second) return; /* The first line can't start elsewhere now. */
        if (window->top > place) window->top += (uint32_t)(int32_t)added;
    }
    if (window->top > window->cursor) window->top = window->cursor;
    window->top = line_containing(&window->breaker, window->top);
    if (window->top != old_top && !is_mark) forget_rows(window);
}

/* Makes the rows fit the text after some letters were typed in a row. */
static void follow_letters(Window *window) {
    window->is_undrawn = window->unseen_letters = 0;
    follow_edit(window, window->typed_length, 1, window->typed_from, 1);
}

void follow_insertion(Window *window, uint32_t old_length) {
    window->is_selecting = 0;
    window->wanted_column = -1;
    follow_edit(window, old_length, 0, 0, 0);
}

/* Explains why something couldn't be done. */
void explain(Window *window, int result) {
    if (result == EDIT_NO_ROOM) window->message = "There isn't enough memory or disk space for that.";
    if (result == EDIT_WRONG_LETTER) window->message = "This code page has no such letter.";
    if (result == EDIT_BLOCKED) window->message = "That would mix a footnote with other text.";
    if (result == EDIT_STYLED) window->message = "These looks come from a style that isn't in the style sheet; they can't be changed.";
    if (result == EDIT_FIELDS) window->message = "Apply character styles to ordinary letters, not fields.";
}

/* Shows a typed letter at once, before all that follows from it is worked out. The line is drawn properly afterwards.
   Returns 0 if that can't be done here. */
static int show_letter_at_once(Window *window, uint32_t letter) {
    Row *row = &window->rows[window->cursor_row];
    const TextLine *line = &row->line;
    int behind = window->line_left + line->right_edge - window->first_column;
    if (window->layout ? !layout_shows_cursor_line(window) : window->cursor_row >= window->row_count) return 0;
    if (row->part || row->is_page_rule || row->is_empty || line->moved || line->picture_rows || line->break_kind) return 0; /* The letters before it would move too. */
    if (behind > window->text_width) behind = window->text_width;
    row->painted_at = -1;
    return screen_insert(window->text_left + behind, letter);
}

/* Types a letter, or does what Enter, Backspace, Delete, Undo or Redo ask. */
static void type_key(Window *window, uint32_t key) {
    Editor *editor = window->editor;
    const uint32_t old_length = editor->document.length, before = window->cursor;
    const int is_backspace = key == 8 || key == 127, is_history = key == 26 || key == 25;
    uint32_t from, to, place = before;
    int is_selected = selection_range(window, &from, &to);
    int result, is_simple = 0, is_letter = 0;
    if (!is_selected && (is_backspace || key == KEY_DELETE)) is_selected = picture_beside(window, is_backspace, &from, &to);
    if (key == 13) {
        is_simple = !is_selected;
        result = edit_enter_over(editor, &window->cursor, from, to);
    } else if (key == 26) {
        window->has_formatted = 1; /* Undo isn't typing either. */
        result = edit_undo(editor, &window->cursor);
    } else if (key == 25) result = edit_redo(editor, &window->cursor);
    else if (is_backspace || key == KEY_DELETE) {
        if (is_backspace && place) --place;
        is_simple = !is_selected && text_byte(&window->breaker.text, place) != LETTER_BREAK &&
            (text_byte(&window->breaker.text, place) >= ' ' || text_byte(&window->breaker.text, place) == LETTER_CR || text_byte(&window->breaker.text, place) == LETTER_LF);
        result = is_selected ? edit_erase(editor, &window->cursor, from, to) :
            is_backspace ? edit_backspace(editor, &window->cursor) : edit_delete(editor, &window->cursor);
        if (!view_settings.hidden_text && !is_selected && result == EDIT_DONE &&
            window->cursor != (is_backspace ? before - (old_length - editor->document.length) : before)) is_simple = 0;
    } else if (key == 9 || (key >= 32 && key < 0x110000 && !(key >= 127 && key < 160))) {
        is_simple = !is_selected;
        is_letter = is_simple && key != 9;
        if (is_letter && (window->unseen_letters || ((!view_settings.hidden_text && window->typing_hidden) || !show_letter_at_once(window, key)))) ++window->unseen_letters;
        result = edit_letter_over(editor, &window->cursor, from, to, key);
    } else return;
    explain(window, result);
    if (result >= 0 || is_history) window->is_selecting = 0;
    if (result != EDIT_DONE && !is_history) {
        if (is_letter && window->layout) layout_forget_screen(window); /* The letter must go again. */
        if (!window->is_undrawn) window->unseen_letters = 0;
        return;
    }
    window->wanted_column = -1;
    /* A word that gets longer never goes back to the line before, but a space or hyphen can part it. */
    window->has_typed_letter = (!window->is_undrawn || window->has_typed_letter) && is_simple && key > ' ' && key < 127 && key != '-';
    if (!is_letter) { follow_edit(window, old_length, is_simple, is_backspace ? window->cursor : place, 0); return; }
    if (window->is_undrawn) return; /* draw_window() does the rest, for all letters since the last drawing together. */
    window->typed_from = place;
    window->typed_length = old_length;
    window->is_undrawn = 1;
}

#ifdef _WIN32
static const char nothing_to_paste[] = "There is no text to paste."; /* Perhaps a picture was copied elsewhere. */
#else
static const char nothing_to_paste[] = "Nothing has been cut or copied yet.";
#endif

/* Cuts, copies or pastes. */
static void clipping_key(Window *window, uint32_t key) {
    enum { COPY_KEY = 3, PASTE_KEY = 22 };
    const uint32_t old_length = window->editor->document.length;
    uint32_t from, to;
    const int is_selected = selection_range(window, &from, &to);
    int result;
#ifdef _WIN32
    const char *remark = NULL;
    int is_shared = 1;
    if (key == PASTE_KEY ? !clipboard_can_paste() : !is_selected) {
#else
    if (key == PASTE_KEY ? !edit_can_paste() : !is_selected) {
#endif
        window->message = key == PASTE_KEY ? nothing_to_paste : "Select some text first: hold Shift and move the cursor.";
        return;
    }
#ifdef _WIN32
    if (key == PASTE_KEY) result = clipboard_paste(window->editor, &window->cursor, from, to, &remark);
    else {
        result = edit_copy(window->editor, from, to);
        if (result == EDIT_DONE) is_shared = clipboard_give(&window->editor->document, from, to);
        if (result == EDIT_DONE && key != COPY_KEY) result = edit_erase(window->editor, &window->cursor, from, to);
    }
#else
    if (key == COPY_KEY) result = edit_copy(window->editor, from, to);
    else if (key == PASTE_KEY) result = edit_paste(window->editor, &window->cursor, from, to);
    else result = edit_cut(window->editor, &window->cursor, from, to);
#endif
    explain(window, result);
#ifdef _WIN32
    if (remark) window->message = remark;
#endif
    if (result != EDIT_DONE) return;
    window->message = key == COPY_KEY ? "Copied." : key == PASTE_KEY ? "Pasted." : "Cut.";
#ifdef _WIN32
    if (remark) window->message = remark;
    if (!is_shared) window->message = "Only Electric Platen can paste this: the clipboard of Windows didn't take it.";
#endif
    if (key == COPY_KEY) return;
    window->is_selecting = 0;
    window->wanted_column = -1;
    follow_edit(window, old_length, 0, 0, 0);
}

/* Switches a property on if any of the selected letters hasn't got it, and else off. */
void toggle_letters(Window *window, int property) {
    int values[MOST_PROPERTIES], number;
    uint32_t from, to;
    selection_range(window, &from, &to);
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    window->has_formatted = 1;
    values[property] = !edit_letters_have(window->editor, from, to, property);
    explain(window, edit_format_letters(window->editor, window->cursor, from, to, values));
    begin_lines(window, 0);
    forget_rows(window);
}

/* Selects the whole text. */
static void select_all(Window *window) {
    edit_select_all(window->editor, window->cursor, &window->anchor, &window->cursor);
    window->is_selecting = window->anchor < window->cursor;
    window->wanted_column = -1;
    edit_cursor_moved(window->editor);
}

/* ---- Commands ---- */

/* Opens a box of the Format menu for a stretch of text. The later ones say themselves what went wrong. */
static void use_format_box(Window *window, int command, uint32_t from, uint32_t to) {
    Editor *editor = window->editor;
    const uint32_t cursor = window->cursor;
    Backdrop backdrop;
    int result;
    window->has_formatted = 1;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    switch (command) {
    case COMMAND_TABS: tabs_box(&backdrop, editor, cursor, from, to); return;
    case COMMAND_BORDERS: borders_box(&backdrop, editor, cursor, from, to); return;
    case COMMAND_SECTION: section_box(&backdrop, editor, cursor, from, to); return;
    case COMMAND_MARGINS: margins_box(&backdrop, editor, cursor, from, to); return;
    case COMMAND_HEADER_FOOTER: header_footer_box(&backdrop, editor, cursor, from, to); return;
    case COMMAND_POSITION: position_box(&backdrop, editor, cursor, from, to); return;
    }
    result = format_box(&backdrop, editor, cursor, from, to, command == COMMAND_PARAGRAPH);
    explain(window, result);
    if (result > 0 && command == COMMAND_CHARACTER)
        window->message = "Character format applied; only changed fields affect the selection";
    if (result > 0 && command == COMMAND_CHARACTER && !view_settings.hidden_text) hidden_format_notice(window, from, to);
}

/* Drops a list from the ribbon: FONT_NUMBER or SIZE_HALF_POINTS. */
static void use_font_list(Window *window, int property) {
    Backdrop backdrop;
    char name[FONT_LABEL_ROOM];
    int values[MOST_PROPERTIES];
    uint32_t from, to;
    window->has_formatted = 1;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    selection_range(window, &from, &to);
    edit_letter_values(window->editor, from, from < to ? from + 1 : from, values);
    font_label(name, values[FONT_NUMBER]);
    explain(window, font_list_run(&backdrop, window->editor, window->cursor, from, to, property,
                                  window->has_ribbon ? window->ribbon_row : 1, ribbon_font_width(window, name)));
    if (!resize_window(window)) forget_rows(window);
}

/* Applies the remembered printer breaks and restarts the visible window. */
static void apply_printed_breaks(Window *window) {
    static char message[128];
    const char *problem = printer_breaks(view_settings.printed_breaks);
    uint32_t cursor = window->cursor, anchor = window->anchor;
    show_from_start(window);
    window->cursor = cursor;
    window->anchor = anchor;
    if (problem) window->message = problem;
    else if (view_settings.printed_breaks && !printer_is_measured()) {
        strcpy(message, "No change with ");
        strcat(message, printer_name());
        strcat(message, ": all its letters are one screen column wide");
        window->message = message;
    }
}

/* File > Printer Setup. */
static void use_printer_box(Window *window) {
    Backdrop backdrop;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    if (printer_box(&backdrop, &window->message)) apply_printed_breaks(window);
    redraw_all(window);
}

/* Carries out a command. Returns the key that does it, if there is one, instead. */
static uint32_t use_command(Window *window, int command) {
    static const uint8_t keys[COMMANDS] = {0, 19, 17, 26, 25, 0, 0, 24, 3, 22, 1, 0, 0, 0, 14, 15, 0};
    uint32_t from, to;
    if (command != COMMAND_NONE) window->is_scrolled = 0;
    selection_range(window, &from, &to);
    if (command == COMMAND_PRINTED_BREAKS) {
        view_settings.printed_breaks = !view_settings.printed_breaks;
        apply_printed_breaks(window);
        if (!view_save()) window->message = settings_failure();
    }
    if (command == COMMAND_RULER) window->has_ruler = !window->has_ruler;
    if (command == COMMAND_RIBBON) window->has_ribbon = !window->has_ribbon;
    if (command == COMMAND_STATUS_BAR) window->has_status_bar = !window->has_status_bar;
    if (command == COMMAND_RULER || command == COMMAND_RIBBON || command == COMMAND_STATUS_BAR) {
        view_settings.ruler = (uint8_t)window->has_ruler;
        view_settings.ribbon = (uint8_t)window->has_ribbon;
        view_settings.status_bar = (uint8_t)window->has_status_bar;
        if (!view_save()) window->message = settings_failure();
    }
    if (command == COMMAND_LAYOUT) switch_view(window);
    redraw_all(window);
    if (command == COMMAND_KEYS) {
        const Backdrop backdrop = window_backdrop(window);
        key_help_show(&backdrop);
        redraw_all(window);
    }
    if (command == COMMAND_MANUAL) {
        const int is_shown = manual_show();
        if (!resize_window(window)) forget_rows(window);
        redraw_all(window);
        if (!is_shown) window->message = "The manual can't be read: the file ep.hlp must be beside the program.";
    }
    if (command == COMMAND_ABOUT) { about_show(); redraw_all(window); }
    if (command == COMMAND_PREFERENCES) hidden_preferences(window);
    if (command == COMMAND_SAVE_AS) save_command(window, 1);
    if (command == COMMAND_FONT || command == COMMAND_FONT_SIZE) use_font_list(window, command == COMMAND_FONT ? FONT_NUMBER : SIZE_HALF_POINTS);
    if (command >= COMMAND_SEARCH && command <= COMMAND_REPLACE) {
        search_command(window, command);
        if (command != COMMAND_FIND_NEXT && !resize_window(window)) forget_rows(window); /* The box is still on the screen. */
    }
    if (command == COMMAND_GO_TO) { go_to_command(window); redraw_all(window); }
    if (command == COMMAND_PRINTER_SETUP) use_printer_box(window);
    if (command == COMMAND_PDF) pdf_command(window);
    if (command == COMMAND_PRINT) print_command(window);
    if (command == COMMAND_WORD_COUNT) word_count_command(window);
    if (command == COMMAND_SPELLING) spelling_command(window);
    if (command == COMMAND_PREVIEW) {
        preview_command(window);
        if (!resize_window(window)) forget_rows(window);
    }
    if (command >= COMMAND_BREAK && command <= COMMAND_CONTENTS) insert_command(window, command);
    if (command == COMMAND_RULER_TABS) set_ruler_tabs(window, from, to);
    if (command >= COMMAND_DEFINE_STYLES && command <= COMMAND_ATTACH_STYLES) {
        if (command == COMMAND_ATTACH_STYLES) attach_styles_command(window);
        else styles_command(window, command);
        refresh_styles(window);
    }
    if (command == COMMAND_CHARACTER || command == COMMAND_PARAGRAPH || (command >= COMMAND_TABS && command <= COMMAND_POSITION)) {
        if (command != COMMAND_RULER_TABS) use_format_box(window, command, from, to);
        if (!resize_window(window)) forget_rows(window);
    }
    return keys[command];
}

/* Opens the menus. Returns the key that does the same as the chosen command, or KEY_NONE. */
static uint32_t use_menu(Window *window, uint32_t key) {
    int usable[COMMANDS], command;
    const int note = note_around(window->editor, window->cursor);
    uint32_t from, to;
    for (command = 0; command < COMMANDS; ++command) usable[command] = command != COMMAND_NONE;
    usable[COMMAND_CUT] = usable[COMMAND_COPY] = selection_range(window, &from, &to);
    usable[COMMAND_UNDO] = window->editor->done != NO_CHANGE;
    usable[COMMAND_REDO] = window->editor->redo != NO_CHANGE;
#ifdef _WIN32
    usable[COMMAND_PASTE] = clipboard_can_paste();
#else
    usable[COMMAND_PASTE] = edit_can_paste();
#endif
    usable[COMMAND_FIND_NEXT] = search_is_ready(window);
    usable[COMMAND_SPELLING] = spelling_available();
    usable[COMMAND_SELECT_ALL] = window->editor->document.length > 0;
    usable[COMMAND_PRINTED_BREAKS] += view_settings.printed_breaks;
    usable[COMMAND_LAYOUT] += window->layout != NULL;
    usable[COMMAND_RULER] += window->has_ruler;
    usable[COMMAND_RIBBON] += window->has_ribbon;
    usable[COMMAND_STATUS_BAR] += window->has_status_bar;
    /* In a note's text one of the two leaves it, and the other can't be used. */
    if (note) {
        usable[COMMAND_FOOTNOTE] = note == IN_FOOTNOTE ? OTHER_LABEL : 0;
        usable[COMMAND_ANNOTATION] = note == IN_ANNOTATION ? OTHER_LABEL : 0;
    }
    command = menu_run(key, usable, redraw_all, window);
    return use_command(window, command);
}

enum { QUIT_KEY = 17 };

/* Does what a key asks. Returns 0 if that is to leave. */
static int use_key(Window *window, uint32_t key) {
    enum { SELECT_ALL_KEY = 1, BOLD_KEY = 2, NEW_KEY = 14, OPEN_KEY = 15, SAVE_KEY = 19, UNDERLINE_KEY = 21,
           DOUBLE_UNDERLINE_KEY = 4, SEARCH_KEY = 6, STRIKE_KEY = 11, LAYOUT_KEY = 12, ITALIC_KEY = 20 };
    if (key == KEY_MOUSE) {
        const int command = window_mouse(window);
        key = command == COMMANDS ? use_menu(window, KEY_MOUSE) : command == COMMAND_NONE ? KEY_NONE : use_command(window, command);
        if (key == KEY_NONE) return 1;
    }
    if (key == KEY_RESIZED) return 1;
    if (menu_for_key(key) >= 0) key = use_menu(window, key);
    window->is_edge_drag = window->mouse_selects = 0;
    end_scrolling(window);
    if (key == QUIT_KEY) return 0;
    if (key == SAVE_KEY) save_command(window, 0);
    else if (key == NEW_KEY) new_command(window);
    else if (key == OPEN_KEY) open_command(window);
    else if (key == SELECT_ALL_KEY) select_all(window);
    else if (key == KEY_F2 || key == KEY_F4) use_font_list(window, key == KEY_F2 ? FONT_NUMBER : SIZE_HALF_POINTS);
    else if (key == BOLD_KEY || key == UNDERLINE_KEY) toggle_letters(window, key == BOLD_KEY ? BOLD : UNDERLINE);
    else if (key == ITALIC_KEY) toggle_letters(window, ITALIC);
    else if (key == DOUBLE_UNDERLINE_KEY) toggle_letters(window, DOUBLE_UNDERLINE);
    else if (key == STRIKE_KEY) toggle_letters(window, STRIKE);
    else if (key == LAYOUT_KEY) use_command(window, COMMAND_LAYOUT);
    else if (key == SEARCH_KEY) use_command(window, COMMAND_SEARCH);
    else if (key == 7 || key == KEY_F5) use_command(window, COMMAND_GO_TO);
    else if (key == KEY_F7) use_command(window, COMMAND_SPELLING);
    else if (key == KEY_F3) use_command(window, COMMAND_FIND_NEXT);
    else if (key == KEY_F1) use_command(window, COMMAND_KEYS);
    else if (key == KEY_CONTROL_BACKSPACE) use_command(window, COMMAND_REPLACE);
    else if (key == 3 || key == 24 || key == 22) clipping_key(window, key);
    else if (is_cursor_key(key)) {
        const int is_shifted = key >= KEY_SHIFT;
        if (is_shifted && !window->is_selecting) window->anchor = window->cursor;
        window->is_selecting = is_shifted;
        move_cursor(window, is_shifted ? key - KEY_SHIFT : key);
        edit_cursor_moved(window->editor);
    } else type_key(window, key);
    return 1;
}

enum { QUIET_TENTHS = 10, FORMAT_TENTHS = 2 }; /* While keys follow each other within this time, no pages are counted: on a slow PC each key would have to wait. */

/* Goes on counting pages until a key is pressed, and shows the numbers once they are known. */
static void count_while_idle(Window *window) {
    enum { LINES_AT_ONCE = 1 }; /* On a slow PC it takes a hundredth of a second, and a key must not wait longer. */
    const unsigned total = window->pages.total;
    if (window->layout) {
        while (!layout_is_counted(window) && !screen_key_waiting()) if (layout_count(window)) { draw_window(window); return; }
        return;
    }
    if (window->pages.is_settled || (window->has_keys && screen_key_within(window->has_formatted ? FORMAT_TENTHS : QUIET_TENTHS))) return;
    while (!window->pages.is_settled && !screen_key_waiting()) {
        window->pages.must_stop = screen_key_waiting;
        pages_count(&window->pages, LINES_AT_ONCE);
        window->pages.must_stop = NULL; /* What is on the screen must be counted to the end. */
        if ((!window->pages_known || window->pages.has_moved) && window->pages.reached.place > window->top) draw_window(window);
    }
    if (window->pages.is_settled && (total != window->pages.total || !window->pages_known || window->pages.has_moved)) draw_window(window);
}

/* Works out the printed pages once the window's own are counted, until a key is pressed: then Print Preview opens at once. */
static void work_ahead_while_idle(Window *window) {
    if (screen_key_waiting() || (window->has_keys && screen_key_within(QUIET_TENTHS))) return;
    sheets_work_ahead(&window->editor->document, &window->kept_pages, screen_key_waiting);
}

/* 1 if the drawing of typed letters can wait, as more seem to come. Working out the lines and pages after each one would leave a
   slow PC words behind. Letters that couldn't be shown at once wait only for keys that are there already, and not for many. */
static int may_draw_later(const Window *window) {
    enum { PAUSE_TENTHS = 4, MOST_UNSEEN = 14 }; /* The BIOS keeps 15 keys. */
    if (!window->is_undrawn || window->message) return 0;
    if (window->unseen_letters) return window->unseen_letters < MOST_UNSEEN && screen_key_waiting();
    return screen_key_waiting() || (window->draws_slowly && screen_key_within(PAUSE_TENTHS));
}

/* Draws the window, and notes whether that took long. */
static void draw_and_time(Window *window) {
    const unsigned before = screen_ticks();
    draw_window(window);
    window->draws_slowly = (uint16_t)(screen_ticks() - before) >= 2;
}

/* Says that the screen is too small, until a key is pressed. */
static void refuse_screen(void) {
    static const char text[] = "The screen must have at least 80 columns and 25 rows.";
    screen_write(0, 0, text, sizeof text - 1, color_for(COLOR_MENU));
    screen_show();
    screen_key();
}

void window_run(Editor *editor, const char *path, const char *message) {
    Window *window = memory_resize(NULL, sizeof *window);
    if (!window) return;
    memset(window, 0, sizeof *window);
    window->editor = editor;
    pages_begin(&window->pages, &editor->document);
    strcpy(window->path, path);
    window->message = message;
    window->wanted_column = -1;
    window->has_ribbon = view_settings.ribbon;
    window->has_ruler = view_settings.ruler;
    window->has_status_bar = view_settings.status_bar;
    asking_window = window;
    store_ask = ask_for_disk;
    hidden_progress_begin(window);
    if (view_settings.layout && !layout_begin(window)) window->message = "There isn't enough memory for Layout view.";
    if (!resize_window(window)) refuse_screen();
    else for (show_limits(window);;) {
        int height, width;
        uint32_t key;
        if (lines_hidden_cancelled) hidden_finish_cancel(window);
        if (window->needs_layout) { window->needs_layout = 0; resize_window(window); }
        if (!may_draw_later(window)) draw_and_time(window);
        if (store_failed() && !window->message) {
            window->message = "Part of the document couldn't be read from the disk.";
            draw_window(window);
        }
        if (!window->is_edge_drag && !window->is_undrawn) {
            count_while_idle(window);
            work_ahead_while_idle(window);
        }
        if (window->is_edge_drag && !screen_key_within(1)) { /* The text goes on moving under a mouse that is held still. */
            key = KEY_MOUSE;
            mouse = window->edge_event;
        } else key = screen_key();
#ifdef _WIN32
        if (screen_close_wanted()) key = QUIT_KEY;
#endif
        window->has_keys = 1;
        if (window->is_undrawn && (key < 32 || key >= 0x110000 || key == 127)) draw_window(window); /* Other keys need the lines. */
        window->message = NULL;
        window->has_formatted = 0;
        screen_size(&height, &width);
        if ((height != window->height || width != window->width) && !resize_window(window)) window->message = "The screen is too small.";
        if (!use_key(window, key) && may_close(window)) break;
    }
    store_ask = NULL;
    asking_window = NULL;
    lines_hidden_progress = NULL;
    pages_free(&window->pages);
    layout_end(window);
    memory_free(window->search);
    memory_free(window->rows);
    lines_remember(NULL);
    memory_free(window);
}
