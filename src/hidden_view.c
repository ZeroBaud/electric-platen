/* Loaded screen commands for the hidden-text choice. Paper's remembered sheets are independent. */
#include "hidden_view.h"
#include "hidden_text.h"
#include "layout_view.h"
#include "paper_lines.h"
#include "preferences.h"
#include "view_settings.h"
#include "properties.h"
#include <string.h>

static Window *working_window; /* The progress callback is installed only while this window exists. */

/* Notes and picture links remain usable under the same exceptions that keep their paper rows. */
static int invisible_at(Window *window, uint32_t place, uint32_t *from, uint32_t *until) {
    TextReader *reader = &window->breaker.text;
    PictureLink picture;
    int letter;
    if (place >= window->editor->document.length || !screen_look(&window->breaker, place)->is_hidden) return 0;
    if (!hidden_range(reader, place, from, until)) return 0;
    letter = text_byte(reader, place);
    if (letter >= 4 && letter <= 5 && field_value(&window->breaker, place, letter)) return 0;
    if (picture_link(&window->breaker, paragraph_start(reader, place), &picture)) return 0;
    return 1;
}

/* Choose the visible boundary after any hidden runs, also when undo or the mouse put the cursor there. */
static void normalize_cursor(Window *window) {
    uint32_t from, until;
    while (invisible_at(window, window->cursor, &from, &until)) {
        /* A format can cover a note number: do not jump over that visible exception. */
        uint32_t place = window->cursor;
        for (; place < until; ++place) {
            const int letter = text_byte(&window->breaker.text, place);
            if (letter >= 4 && letter <= 5 && field_value(&window->breaker, place, letter)) break;
            if (place && place % HIDDEN_PROGRESS_STEP == 0 && lines_hidden_progress && !lines_hidden_progress(place)) return;
        }
        if (place == window->cursor) break;
        window->cursor = place;
    }
}

/* Cache the pending format outside the typed-letter path; invisible typing must never flash on screen. */
void hidden_follow_cursor(Window *window) {
    int values[MOST_PROPERTIES];
    normalize_cursor(window);
    edit_letter_values(window->editor, window->cursor, window->cursor, values);
    window->typing_hidden = values[HIDDEN] != 0;
    if (window->typing_hidden && window->has_typed_letter) window->message = "Text is hidden now.";
}

/* Step across a visible letter, treating a hidden stretch as zero letters and CR/LF as one mark. */
static uint32_t visible_step(Window *window, uint32_t place, int backwards) {
    TextReader *reader = &window->breaker.text;
    uint32_t from, until;
    if (backwards) {
        while (place) {
            --place;
            if (!invisible_at(window, place, &from, &until)) {
                if (place && text_byte(reader, place) == LETTER_LF && text_byte(reader, place - 1) == LETTER_CR &&
                    !invisible_at(window, place - 1, &from, &until)) --place;
                return place;
            }
            /* Inspect controls only within hidden runs so a note is never skipped. */
            while (place > from) {
                --place;
                if (place && place % HIDDEN_PROGRESS_STEP == 0 && lines_hidden_progress && !lines_hidden_progress(place)) return place;
                if (text_byte(reader, place) <= 5 && !invisible_at(window, place, &from, &until)) return place;
            }
            place = from;
        }
        return 0;
    }
    if (place < window->editor->document.length) {
        if (text_byte(reader, place) == LETTER_CR && text_byte(reader, place + 1) == LETTER_LF) ++place;
        ++place;
    }
    window->cursor = place;
    normalize_cursor(window);
    return window->cursor;
}

/* Use the editor's word categories after removing invisible bytes from the walk. */
static int visible_part(Window *window, uint32_t place) {
    const int letter = text_byte(&window->breaker.text, place);
    if (letter < 0 || (letter >= LETTER_LF && letter <= LETTER_COLUMN_BREAK)) return 0;
    if (letter == ' ' || letter == LETTER_TAB) return 1;
    if (letter == '\'' && place) {
        const uint32_t before = visible_step(window, place, 1), after = visible_step(window, place, 0);
        if (before < place && after > place && is_word_byte(text_byte(&window->breaker.text, before)) &&
            is_word_byte(text_byte(&window->breaker.text, after))) return 2;
    }
    return is_word_byte(letter) ? 2 : 3;
}

/* Horizontal movement uses visible letters; vertical movement already uses the shortened lines. */
int hidden_move_cursor(Window *window, uint32_t key) {
    uint32_t place = window->cursor, next;
    int part;
    const int backwards = key == KEY_LEFT || key == KEY_CONTROL_LEFT;
    if (key != KEY_LEFT && key != KEY_RIGHT && key != KEY_CONTROL_LEFT && key != KEY_CONTROL_RIGHT) return 0;
    /* Pictures retain the existing one-step navigation and caption stops. */
    if (window->rows[window->cursor_row].line.picture_rows) return 0;
    if (key == KEY_LEFT || key == KEY_RIGHT) place = visible_step(window, place, backwards);
    else if (backwards) {
        next = visible_step(window, place, 1);
        while (next < place && visible_part(window, next) == 1) { place = next; next = visible_step(window, place, 1); }
        part = visible_part(window, next);
        if (next < place) place = next;
        if (part) for (;;) {
            next = visible_step(window, place, 1);
            if (next >= place || visible_part(window, next) != part) break;
            place = next;
        }
    } else {
        part = visible_part(window, place);
        do {
            next = visible_step(window, place, 0);
            if (next <= place) break;
            place = next;
        } while (part && visible_part(window, place) == part);
        while (part && visible_part(window, place) == 1) {
            next = visible_step(window, place, 0);
            if (next <= place) break;
            place = next;
        }
    }
    window->cursor = place;
    normalize_cursor(window);
    window->wanted_column = -1;
    return 1;
}

/* Reflow both screen views after accepting the choice, preserving the independent Print Preview cache. */
void hidden_preferences(Window *window) {
    const int was_hidden = view_settings.hidden_text;
    const Backdrop backdrop = window_backdrop(window);
    window->message = preferences_box(&backdrop);
    if (was_hidden != view_settings.hidden_text) {
        pages_begin(&window->pages, &window->editor->document);
        lines_begin(&window->breaker, &window->editor->document);
        if (!view_settings.hidden_text) hidden_follow_cursor(window);
        window->top = window->cursor;
        window->top_part = 0;
        window->wanted_column = -1;
        window->is_scrolled = 0;
        if (window->layout) layout_restart(window);
    }
    redraw_all(window);
}

/* Explain why applying Hidden made a selected stretch disappear. */
void hidden_format_notice(Window *window, uint32_t from, uint32_t until) {
    TextReader reader;
    reader_begin(&reader, &window->editor->document, from);
    if (hidden_between(&reader, from, until)) window->message = "Text is hidden now.";
}

/* Public because the resident line breaker keeps this overlay callback's address. */
int hidden_show_progress(uint32_t place) {
    Window *window = working_window;
    unsigned percent;
    if (lines_hidden_cancelled) return 0;
    percent = window->editor->document.length ? (unsigned)(place * 100ul / window->editor->document.length) : 100;
    strcpy(window->notice, "Hidden text: ");
    add_digits(window->notice, percent);
    strcat(window->notice, "%   Esc stops");
    if (window->height) paint_message(window, window->notice);
    else {
        int rows, columns;
        screen_size(&rows, &columns);
        screen_write(rows - 1, 0, window->notice, strlen(window->notice), color_for(COLOR_MESSAGE));
    }
    screen_show();
    if (screen_key_waiting() && screen_key() == 27) { lines_hidden_cancelled = 1; return 0; }
    return 1;
}

/* Install progress only for the interactive window, so noninteractive line readers never consume keys. */
void hidden_progress_begin(Window *window) {
    working_window = window;
    lines_hidden_cancelled = 0;
    lines_hidden_progress = hidden_show_progress;
}

/* A cancelled omission returns to showing all letters and discards the unfinished screen layout, keeping paper's cache. */
void hidden_finish_cancel(Window *window) {
    lines_hidden_cancelled = 0;
    view_settings.hidden_text = 1;
    pages_begin(&window->pages, &window->editor->document);
    lines_begin(&window->breaker, &window->editor->document);
    window->top = window->cursor;
    window->top_part = 0;
    window->is_scrolled = 0;
    window->wanted_column = -1;
    if (window->layout) layout_restart(window);
    window->message = view_save() ? "Stopped. Hidden Text is on." : preferences_save_failed;
    redraw_all(window);
}
