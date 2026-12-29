/* Utilities > Word Count. Kept in its own DOS overlay so typing pays only for the command call. */
#include "word_count.h"
#include "codepage.h"
#include "layout_view.h"
#include "properties.h"
#include "styles.h"
#include <string.h>

enum { KIND_SKIP, KIND_MARK, KIND_LINE, KIND_SPACE, KIND_TAB, KIND_OTHER, KIND_LETTER, KIND_FIELD };
enum { COUNT_WIDTH = 74, COUNT_HEIGHT = 13, PROGRESS_STEP = 4096 };
static int count_stopped; /* Keeps Esc after pages_count() clears its own stopped flag. */

/* A partial word and paragraph survive both store pages and formatting changes. */
typedef struct {
    uint32_t words, letters, spaces, paragraphs; /* Visible characters; spaces are kept apart for the two totals. */
    int in_word, in_paragraph; /* Already counted in the current stretch or paragraph. */
} Count;

/* This is temporary heap memory, independent of the length of the document. */
typedef struct {
    TextReader reader; /* One streaming reader, reused for each range. */
    uint8_t kinds[256]; /* Built once for the document's code page. */
    Count document, selection, notes, selected_notes; /* Notes never enter either main text column. */
    uint32_t done, total, next_progress; /* Bytes scanned across the document and optional selection. */
    uint32_t paragraph_until; /* A default letter format inherits its whole paragraph's style, even across pieces. */
    unsigned paragraph_format; /* That paragraph's mark decides the inherited letter properties. */
    uint32_t pages; /* As the status bar counts them: Draft and Layout view have different pages. */
    int pages_certain; /* 0 if the counting of pages was stopped. */
    int percent; /* Last displayed percentage, to avoid painting it twice. */
} Counting;

/* Makes a code-page-specific alphabet without mistaking box drawing or currency signs for letters. */
static void make_kinds(uint8_t *kinds, int code_page) {
    unsigned byte;
    for (byte = 0; byte < 256; ++byte) {
        const uint32_t letter = letter_from_byte((uint8_t)byte, code_page);
        int kind = byte < 32 || byte == 127 ? KIND_SKIP : KIND_OTHER;
        if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z') ||
            (letter >= '0' && letter <= '9') || (letter >= 0xC0 && letter <= 0xFF && letter != 0xD7 && letter != 0xF7) ||
            (letter >= 0x391 && letter <= 0x3C9) || letter == 0xAA || letter == 0xBA || letter == 0xB5 ||
            letter == 0x131 || letter == 0x192 || letter == 0x207F || letter == 0xB2 || letter == 0xB3 || letter == 0xB9)
            kind = KIND_LETTER;
        if (byte >= 1 && byte <= 3) kind = KIND_FIELD;
        if (byte == LETTER_CR || byte == LETTER_LF || byte == LETTER_BREAK) kind = KIND_MARK;
        if (byte == LETTER_NEW_LINE || byte == LETTER_COLUMN_BREAK) kind = KIND_LINE;
        if (byte == ' ' || letter == 0xA0) kind = KIND_SPACE;
        if (byte == LETTER_TAB) kind = KIND_TAB;
        kinds[byte] = (uint8_t)kind;
    }
}

/* Writes all 32 bits with thousands commas; the caller supplies at least 14 bytes. */
static void count_number(char *text, uint32_t number) {
    char reversed[14];
    unsigned used = 0, digits = 0;
    do {
        if (digits && digits % 3 == 0) reversed[used++] = ',';
        reversed[used++] = (char)('0' + number % 10);
        number /= 10;
        ++digits;
    } while (number);
    while (used) *text++ = reversed[--used];
    *text = 0;
}

/* Esc is polled inside page look-ahead too; public so Watcom gives pages.c an overlay entry. */
int word_count_stop(void) {
    if (screen_key_waiting() && screen_key() == 27) count_stopped = 1;
    return count_stopped;
}

/* Draws the small box with what is being counted and how far that is. */
static void draw_progress(const char *what, uint32_t number, const char *unit) {
    int rows, columns;
    char text[48];
    screen_size(&rows, &columns);
    panel_draw((rows - 5) / 2, (columns - COUNT_WIDTH) / 2, 5, COUNT_WIDTH, "Word Count");
    strcpy(text, what);
    count_number(text + strlen(text), number);
    strcat(text, unit);
    screen_write((rows - 5) / 2 + 2, (columns - COUNT_WIDTH) / 2 + 3, text, strlen(text), color_for(COLOR_BOX));
    hint_draw("Esc  Cancel");
    screen_cursor(-1, 0);
    screen_show();
}

/* Paints progress only when its percentage changes, and keeps cancellation responsive between updates. */
static int show_progress(Counting *counting, int pages) {
    const int percent = counting->total ? (int)(counting->done * 100 / counting->total) : 100;
    if (percent != counting->percent) {
        draw_progress(pages ? "Counting the pages: " : "Counting the words: ", (uint32_t)percent, "%");
        counting->percent = percent;
    }
    return word_count_stop();
}

/* Words are whitespace/break-delimited stretches containing a letter or digit: apostrophes and hyphens stay inside;
   formatting changes and optional hyphens do not split them, and optional hyphens are not characters. Hard spaces
   split words. Each page/date/time field is one word and one character. Hidden text and note markers are omitted;
   all other visible characters count, with spaces and tabs in the spaced total only. Only paragraphs with visible
   non-whitespace content count; line/column breaks split words, while paragraph/page breaks also end paragraphs.
   The ends of a selection bound its words and paragraphs. Note text is counted separately from the main text. */
static void count_bytes(Count *count, const uint8_t *bytes, unsigned length, const uint8_t *kinds) {
    /* A store run is at most 512 bytes: native-word subtotals avoid 32-bit work for every byte on an 8088. */
    unsigned words = 0, letters = 0, spaces = 0, paragraphs = 0;
    int in_word = count->in_word, in_paragraph = count->in_paragraph;
    for (; length; --length, ++bytes) {
        const int kind = kinds[*bytes];
        if (kind == KIND_SKIP) continue;
        if (kind <= KIND_TAB) {
            in_word = 0;
            if (kind == KIND_MARK) in_paragraph = 0;
            if (kind == KIND_SPACE || kind == KIND_TAB) ++spaces;
            continue;
        }
        ++letters;
        if (!in_paragraph) { ++paragraphs; in_paragraph = 1; }
        if (kind == KIND_FIELD) { ++words; in_word = 0; }
        else if (kind == KIND_LETTER && !in_word) { ++words; in_word = 1; }
    }
    count->words += words;
    count->letters += letters;
    count->spaces += spaces;
    count->paragraphs += paragraphs;
    count->in_word = in_word;
    count->in_paragraph = in_paragraph;
}

/* Reads whole format stretches, checking hidden once, and store-sized runs within them. -1 means a read failed. */
static int count_range(Counting *counting, const Document *document, uint32_t from, uint32_t to, Count *count) {
    TextReader *reader = &counting->reader;
    reader_begin(reader, document, from);
    counting->paragraph_until = 0;
    while (from < to) {
        uint32_t until;
        unsigned format = letter_format_at(reader, from, &until), paragraph = 0;
        size_t length;
        const uint8_t *properties;
        int hidden;
        if (document->shown_sheet && !format) {
            if (from >= counting->paragraph_until) {
                counting->paragraph_format = format_of_paragraph(reader, from);
                counting->paragraph_until = paragraph_next(reader, from);
            }
            paragraph = counting->paragraph_format;
            if (counting->paragraph_until < until) until = counting->paragraph_until;
        }
        properties = format_bytes(LETTER_FORMATS, shown_letters(document->shown_sheet, format, paragraph), &length);
        hidden = letter_property(properties, length, HIDDEN);
        if (until > to) until = to;
        if (until <= from) return -1;
        while (from < until) {
            unsigned taken;
            const uint8_t *bytes = NULL;
            if (counting->done >= counting->next_progress) {
                if (show_progress(counting, 0)) return 0;
                counting->next_progress = counting->done + PROGRESS_STEP;
            }
            if (hidden) taken = (unsigned)(until - from > PROGRESS_STEP ? PROGRESS_STEP : until - from);
            else {
                bytes = text_run(reader, from, &taken);
                if (!bytes) return -1;
                if ((uint32_t)taken > until - from) taken = (unsigned)(until - from);
                count_bytes(count, bytes, taken, counting->kinds);
            }
            from += taken;
            counting->done += taken;
        }
    }
    return 1;
}

/* Right alignment leaves room for the largest 32-bit count, and for an unfinished page count. */
static void draw_number(int row, int right, uint32_t number, int at_least) {
    char text[24];
    strcpy(text, at_least ? "at least " : "");
    count_number(text + strlen(text), number);
    screen_write(row, right - (int)strlen(text), text, strlen(text), color_for(COLOR_BOX));
}

/* Draws the two aligned columns using the shared monochrome-aware panel and button helpers. */
static void draw_counts(const Counting *counting, int selected) {
    static const char *const labels[] = {"Pages", "Words", "Letters without spaces", "Letters with spaces", "Paragraphs"};
    const char *buttons[1] = {"&OK"};
    int rows, columns, row, top, left;
    screen_size(&rows, &columns);
    top = (rows - COUNT_HEIGHT) / 2;
    left = (columns - COUNT_WIDTH) / 2;
    panel_draw(top, left, COUNT_HEIGHT, COUNT_WIDTH, "Word Count");
    screen_write(top + 1, left + 62, "Document", 8, color_for(COLOR_BOX));
    if (selected) screen_write(top + 1, left + 37, "Selection", 9, color_for(COLOR_BOX));
    for (row = 0; row < 5; ++row) {
        uint32_t whole, part;
        if (!row) { whole = counting->pages; part = 0; }
        else if (row == 1) { whole = counting->document.words; part = counting->selection.words; }
        else if (row == 4) { whole = counting->document.paragraphs; part = counting->selection.paragraphs; }
        else {
            whole = counting->document.letters + (row == 3 ? counting->document.spaces : 0);
            part = counting->selection.letters + (row == 3 ? counting->selection.spaces : 0);
        }
        screen_write(top + 2 + row, left + 3, labels[row], strlen(labels[row]), color_for(COLOR_BOX));
        draw_number(top + 2 + row, left + 70, whole, !row && !counting->pages_certain);
        if (selected && row) draw_number(top + 2 + row, left + 46, part, 0);
    }
    screen_write(top + 8, left + 3, "Footnote and annotation words", 29, color_for(COLOR_BOX));
    draw_number(top + 8, left + 70, counting->notes.words, 0);
    if (selected) draw_number(top + 8, left + 46, counting->selected_notes.words, 0);
    buttons_draw(top + 10, left + 2, COUNT_WIDTH - 4, buttons, 1, 0);
    screen_cursor(-1, 0);
    screen_show();
}

/* Uses the usual button keys and mouse handling; a resize redraws the panel. */
static void show_counts(const Counting *counting, int selected) {
    for (;;) {
        int control, action;
        uint32_t key;
        draw_counts(counting, selected);
        key = control_key(&control);
        action = dialog_action(key, 0, 1);
        if (action == ACTION_ACCEPT || action == ACTION_CANCEL ||
            (key == KEY_MOUSE && control == CONTROL_BUTTON) ||
            (action == ACTION_SHORTCUT && small_letter(key >= KEY_ALT ? key - KEY_ALT : key) == 'o')) return;
    }
}

/* Finishes the count of pages that the status bar shows, until done or Esc. */
static void count_pages(Window *window, Counting *counting) {
    Pages *const pages = &window->pages;
    int (*const previous_stop)(void) = pages->must_stop;
    if (window->layout) {
        Sheets *const sheets = layout_sheets(window);
        unsigned shown = 0;
        /* Each call finds the end of one more page. */
        while (!(counting->pages_certain = sheets_settle(sheets, word_count_stop)) && !count_stopped && !sheets_failed(sheets)) {
            if (sheets_certain(sheets) < shown + 5) continue;
            shown = sheets_certain(sheets);
            draw_progress("Counting the pages: ", shown, "");
        }
        counting->pages = counting->pages_certain ? sheets_known(sheets) : sheets_certain(sheets);
        if (counting->pages_certain) layout_count(window); /* Makes the next edit quick again. */
        return;
    }
    pages->must_stop = word_count_stop;
    counting->percent = -1;
    while (!pages->is_settled) {
        counting->done = pages->reached.place;
        counting->total = window->editor->document.length;
        if (show_progress(counting, 1)) break;
        pages_count(pages, 16);
        if (count_stopped) break;
    }
    pages->must_stop = previous_stop;
    counting->pages_certain = pages->is_settled;
    counting->pages = pages->is_settled ? pages->total : pages->reached.page;
}

/* Counts without touching the document, then completes the existing status-bar pagination until done or Esc. */
void word_count_command(Window *window) {
    const Document *document = &window->editor->document;
    Counting *counting = memory_resize(NULL, sizeof *counting);
    uint32_t from, to;
    int selected, result;
    if (!counting) { explain(window, EDIT_NO_ROOM); return; }
    count_stopped = 0;
    memset(counting, 0, sizeof *counting);
    counting->percent = -1;
    selected = selection_range(window, &from, &to);
    counting->total = document->length + (selected ? to - from : 0);
    make_kinds(counting->kinds, document->code_page);
    result = show_progress(counting, 0) ? 0 : count_range(counting, document, 0, document->main_end, &counting->document);
    if (result > 0) result = count_range(counting, document, document->main_end, document->length, &counting->notes);
    if (result > 0 && selected && from < document->main_end)
        result = count_range(counting, document, from, to < document->main_end ? to : document->main_end, &counting->selection);
    if (result > 0 && selected && to > document->main_end)
        result = count_range(counting, document, from > document->main_end ? from : document->main_end, to, &counting->selected_notes);
    if (result > 0) {
        if (!show_progress(counting, 0)) {
            count_pages(window, counting);
            show_counts(counting, selected);
        }
    }
    memory_free(counting);
    redraw_all(window);
    if (result < 0) explain(window, EDIT_NO_ROOM);
}
