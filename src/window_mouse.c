/* What the mouse does in the main window: the bars around the page, and the text. The rest of the program does the work. */
#include "window_parts.h"
#include "view_settings.h"
#include "insert.h"
#include "layout_view.h"
#include "properties.h"
#include "screen.h"

/* ---- The bars ---- */

/* Does what a click on one of the ribbon's buttons asks. */
static void use_button(Window *window, int part) {
    static const uint8_t looks[] = {BOLD, ITALIC, UNDERLINE};
    static const char *const names[] = {"Left aligned", "Centered", "Right aligned", "Justified"};
    int values[MOST_PROPERTIES], number, result;
    uint32_t from, to;
    if (part < ON_ALIGNMENT) { toggle_letters(window, looks[part - ON_BOLD]); return; }
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[ALIGNMENT] = part - ON_ALIGNMENT;
    selection_range(window, &from, &to);
    result = edit_format_paragraphs(window->editor, window->cursor, from, to, values);
    if (result >= 0) window->message = names[part - ON_ALIGNMENT];
    explain(window, result);
    refresh_styles(window);
}

/* Follows the mouse on the two scroll bars. */
static void use_scroll_bars(Window *window) {
    const int track = window->width - 4, bottom = window->text_top + window->row_count;
    int wanted, length, thumb;
    switch (view_settings.vertical_scroll ? mouse_bar(&window->vertical_grab, window->text_top, window->width - 1, window->row_count, 1,
                      window->shown_thumb, window->shown_thumb_length, &wanted) : BAR_NOTHING) {
    case BAR_BACK: scroll_rows(window, -1); break;
    case BAR_ON: scroll_rows(window, 1); break;
    case BAR_PAGE_BACK: scroll_rows(window, -window->row_count); break;
    case BAR_PAGE_ON: scroll_rows(window, window->row_count); break;
    case BAR_DRAG: scroll_to_thumb(window, wanted); break;
    }
    if (!view_settings.horizontal_scroll || window->page_width + 1 <= window->text_width) return;
    thumb = find_thumb((uint32_t)window->page_width, (uint32_t)window->text_width, (uint32_t)window->first_column, track, &length);
    switch (mouse_bar(&window->horizontal_grab, bottom, 1, window->width - 2, 0, thumb, length, &wanted)) {
    case BAR_BACK: scroll_columns(window, window->first_column - 1); break;
    case BAR_ON: scroll_columns(window, window->first_column + 1); break;
    case BAR_PAGE_BACK: scroll_columns(window, window->first_column - window->text_width); break;
    case BAR_PAGE_ON: scroll_columns(window, window->first_column + window->text_width); break;
    case BAR_DRAG: scroll_columns(window, (int)((long)wanted * (window->page_width - window->text_width) / (track - length))); break;
    }
}

/* ---- The text ---- */

/* 1 if the mouse is in the window: on the text, or beside it, which counts as the nearest end of the line. */
static int is_on_text(const Window *window) {
    return mouse_inside(window->text_top, view_settings.window_borders != 0, window->row_count,
                        window->width - (view_settings.window_borders != 0) - (view_settings.window_borders || view_settings.vertical_scroll));
}

/* The place in the text under the mouse, or nearest to it. */
static uint32_t place_under_mouse(Window *window) {
    TextLine line;
    int row = mouse.row - window->text_top, column = mouse.column - window->text_left;
    if (window->layout) return layout_place_under_mouse(window);
    if (row >= window->row_count) row = window->row_count - 1;
    if (row < 0) row = 0;
    if (column >= window->text_width) column = window->text_width - 1;
    if (column < 0) column = 0;
    while (row && window->rows[row].is_empty) --row;
    line = window->rows[row].line;
    if (window->rows[row].part > 0 && !line.final) line = line_from(&window->breaker, line.next); /* The space below a line. */
    return place_at_column(window, &line, window->first_column + column);
}

/* Puts the cursor somewhere, and with `extends` selects the text up to there. */
static void put_cursor(Window *window, uint32_t place, int extends) {
    begin_scrolling(window); /* What was clicked stays where it is. */
    if (!extends || !window->is_selecting) window->anchor = extends ? window->cursor : place;
    window->cursor = place;
    window->is_selecting = window->anchor != place;
    window->wanted_column = -1;
    edit_cursor_moved(window->editor);
}

/* What a letter belongs to: 0 for the end of a paragraph or page, 1 for words, or else only to its own kind. */
static int letter_kind(int byte) {
    if (byte < 0 || byte == LETTER_CR || byte == LETTER_LF || byte == LETTER_BREAK || byte == LETTER_COLUMN_BREAK) return 0;
    if (byte >= 128 || (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z') || byte == '_') return 1;
    return byte + 2;
}

/* Selects the word at a place, or a run of the same letter that is in no word. */
static void select_word(Window *window, uint32_t place) {
    TextReader *text = &window->breaker.text;
    const uint32_t length = window->editor->document.length;
    uint32_t last;
    int kind = place < length ? letter_kind(text_byte(text, place)) : 0;
    if (!kind && place) kind = letter_kind(text_byte(text, --place)); /* Behind the paragraph's last letter. */
    if (!kind) return;
    for (last = place + 1; last < length && letter_kind(text_byte(text, last)) == kind; ++last) {}
    while (place && letter_kind(text_byte(text, place - 1)) == kind) --place;
    put_cursor(window, place, 0);
    put_cursor(window, last, 1);
}

/* A footnote's number leads to its text, and the number there leads back. Elsewhere this selects a word. */
static void use_double_click(Window *window, uint32_t place) {
    uint32_t other = place;
    put_cursor(window, place, 0);
    if (note_number_at(window->editor, place) && note_other_end(window->editor, &other)) {
        put_cursor(window, other, 0);
        window->is_scrolled = 0;
    } else select_word(window, place);
}

/* Moves the text if the mouse is held at an edge of it. */
static void scroll_at_edges(Window *window) {
    const uint32_t top = window->top, first_row = window->first_row;
    const int part = window->top_part, is_rule = window->top_is_rule, first = window->first_column;
    if (mouse.row <= window->text_top) scroll_rows(window, -1);
    if (mouse.row >= window->text_top + window->row_count - 1) scroll_rows(window, 1);
    if (window->page_width + 1 > window->text_width) {
        if (mouse.column <= window->text_left) scroll_columns(window, first - 1);
        if (mouse.column >= window->text_left + window->text_width - 1) scroll_columns(window, first + 1);
    }
    window->is_edge_drag = top != window->top || first_row != window->first_row || part != window->top_part || is_rule != window->top_is_rule || first != window->first_column;
    window->edge_event = mouse;
}

/* Follows the mouse in the text: a click puts the cursor there, and dragging selects. */
static void use_text(Window *window) {
    if (mouse_pressed()) {
        window->mouse_selects = is_on_text(window);
        if (!window->mouse_selects) return;
        if (mouse.double_click) {
            window->mouse_selects = 0;
            use_double_click(window, place_under_mouse(window));
        } else put_cursor(window, place_under_mouse(window), mouse.shift);
    } else if (window->mouse_selects) {
        if (mouse.kind == MOUSE_MOVE) scroll_at_edges(window);
        put_cursor(window, place_under_mouse(window), 1);
        if (mouse.kind == MOUSE_RELEASE) window->mouse_selects = 0;
    }
}

int window_mouse(Window *window) {
    int part, command = COMMAND_NONE;
    if (mouse.kind != MOUSE_MOVE) window->is_edge_drag = 0;
    if (mouse_wheel()) {
        if (is_on_text(window)) scroll_rows(window, mouse_wheel());
        return COMMAND_NONE;
    }
    if (mouse.button != 1) return COMMAND_NONE;
    if (ruler_mouse(window, &command)) return command;
    part = bar_part_under_mouse(window);
    if (mouse_pressed()) { /* Like a menu, a list opens on the press, so that dragging into it can choose. */
        if (part == ON_FONT || part == ON_SIZE) return part == ON_FONT ? COMMAND_FONT : COMMAND_FONT_SIZE;
        if (view_settings.menu && menu_under_mouse() >= 0) return COMMANDS;
        if (part == ON_STYLE) {
            styles_command(window, COMMAND_NONE);
            refresh_styles(window);
            return COMMAND_NONE;
        }
    }
    part = mouse_clicked(part);
    if (part == ON_CLOSE) return COMMAND_NEW;
    if (part >= ON_BOLD) { use_button(window, part); return COMMAND_NONE; }
    use_scroll_bars(window);
    use_text(window);
    return COMMAND_NONE;
}
