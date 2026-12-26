/* Breaks lines for paper, as described in paper_lines.h. */
#include "paper_lines.h"
#include "codepage.h"
#include "lines_parts.h"
#include "printer.h"
#include "properties.h"
#include <string.h>

#define NEVER 0xFFFFFFFFul
enum { FIRST_NOTE_FIELD = 4, LAST_FIELD = 5 };

int small_capital_size(int half_points) { return half_points * 4 / 5 > 0 ? half_points * 4 / 5 : 1; }

const PaperLook *paper_look(LineBreaker *breaker, uint32_t place) {
    PaperLook *look = &breaker->look;
    uint32_t until;
    size_t length;
    const uint8_t *bytes;
    if (place >= look->from && place < look->until) return look;
    if (!letter_format_at(&breaker->text, place, &until) && breaker->text.document->shown_sheet) {
        /* Such letters look as their paragraph's style says, and the next one can have another. */
        uint32_t paragraph_until;
        paragraph_format_at(&breaker->text, place, &paragraph_until);
        if (paragraph_until < until) until = paragraph_until;
    }
    bytes = letters_shown_at(breaker, place, &length);
    look->from = place;
    look->until = until > place ? until : place + 1;
    look->font = letter_property(bytes, length, FONT_NUMBER);
    look->half_points = letter_property(bytes, length, SIZE_HALF_POINTS);
    look->bold = letter_property(bytes, length, BOLD) != 0;
    look->italic = letter_property(bytes, length, ITALIC) != 0;
    look->capitals = letter_property(bytes, length, CAPITALS) != 0;
    look->small_capitals = letter_property(bytes, length, SMALL_CAPITALS) != 0;
    look->is_hidden = letter_property(bytes, length, HIDDEN) != 0;
    return look;
}

/* The end of a section stays, since it decides the page before it, and so does a note's number, or its note would belong to nothing. */
int paper_leaves_out(LineBreaker *breaker, uint32_t place, int letter) {
    if (breaker->shows_hidden || letter < 0) return 0;
    if (letter == LETTER_SOFT_HYPHEN) return 1;
    if (!paper_look(breaker, place)->is_hidden) return 0;
    if (letter == LETTER_BREAK) return !ends_section(breaker->text.document, place + 1);
    return !(letter >= FIRST_NOTE_FIELD && letter <= LAST_FIELD && field_value(breaker, place, letter));
}

int paper_letter_width(LineBreaker *breaker, uint32_t place, int letter) {
    const PaperLook *look = paper_look(breaker, place);
    int half_points = look->half_points;
    if ((look->capitals || look->small_capitals) && letter >= 'a' && letter <= 'z') {
        letter -= 'a' - 'A';
        if (look->small_capitals) half_points = small_capital_size(half_points);
    }
    return printer_letter_width(look->font, look->bold, look->italic, half_points,
                                letter_from_byte((uint8_t)letter, breaker->text.document->code_page));
}

int paper_width(LineBreaker *breaker, uint32_t place, int letter) {
    const char *value;
    int width = 0;
    if (breaker->unit != 1) return letter_columns(breaker, place, letter);
    if (letter > LAST_FIELD) return letter < ' ' ? 0 : paper_letter_width(breaker, place, letter); /* Marks leave no ink. */
    for (value = field_value(breaker, place, letter); value && *value; ++value) width += paper_letter_width(breaker, place, *value);
    return width;
}

/* ---- Hidden paragraphs ---- */

/* 1 if something other than a section's end is linked to a stretch of the text. */
static int has_link(const Document *document, uint32_t from, uint32_t until) {
    size_t number = first_link_from(document, from);
    for (; number < document->link_count && document->links[number].place < until; ++number)
        if (document->links[number].kind != SECTION_END) return 1;
    return 0;
}

/* 1 if nothing of a paragraph is printed, not even an empty line; `*next` is the place behind it, or 0xFFFFFFFF. */
static int is_all_hidden(LineBreaker *breaker, uint32_t start, uint32_t *next) {
    const int shows_hidden = breaker->shows_hidden;
    uint32_t place = start;
    int letter, is_hidden = 1;
    breaker->shows_hidden = 0;
    for (;; ++place) {
        letter = text_byte(&breaker->text, place);
        if (letter < 0 || (letter == LETTER_CR && text_byte(&breaker->text, place + 1) == LETTER_LF)) break;
        is_hidden = paper_leaves_out(breaker, place, letter);
        if (!is_hidden || letter == LETTER_BREAK) break;
    }
    if (is_hidden && letter != LETTER_BREAK && place == start) is_hidden = 0; /* An empty line. */
    if (is_hidden && letter >= 0) is_hidden = paper_look(breaker, place)->is_hidden; /* The paragraph's mark. */
    if (is_hidden) {
        PictureLink link;
        *next = letter < 0 ? NEVER : place + (letter == LETTER_CR ? 2 : 1);
        if (has_link(breaker->text.document, start, letter < 0 ? place : *next) || picture_link(breaker, start, &link)) is_hidden = 0;
    }
    breaker->shows_hidden = shows_hidden;
    return is_hidden;
}

uint32_t paper_paragraph(LineBreaker *breaker, uint32_t start) {
    uint32_t next;
    while (start != NEVER && is_all_hidden(breaker, start, &next)) start = next;
    return start;
}

uint32_t paper_place_above(LineBreaker *breaker, uint32_t start) {
    uint32_t next;
    while (start) {
        const uint32_t above = paragraph_start(&breaker->text, start - 1);
        if (!is_all_hidden(breaker, above, &next)) return start - 1;
        start = above;
    }
    return NEVER;
}

void paper_begin_paragraph(LineBreaker *breaker, uint32_t place) {
    PictureLink link;
    breaker->look.until = 0;
    breaker->shows_hidden = picture_link(breaker, paragraph_start(&breaker->text, place), &link);
}

/* ---- Lines ---- */

/* Ends a line behind the spaces from a place on, since they may hang over the edge. */
static void end_behind_spaces(LineBreaker *breaker, TextLine *line, uint32_t place) {
    int letter;
    do letter = text_byte(&breaker->text, ++place); while (letter == ' ' || paper_leaves_out(breaker, place, letter));
    if (letter < 0) { end_line(line, place, place, 1); line->final = 1; }
    else if (letter == LETTER_CR && text_byte(&breaker->text, place + 1) == LETTER_LF) end_line(line, place, place + 2, 1);
    else end_line(line, place, place, 0);
}

void paper_find_end(LineBreaker *breaker, TextLine *line) {
    TextReader *text = &breaker->text;
    uint32_t place = line->start, word_start = line->start;
    int32_t column = line->left_edge;
    int has_letters = 0;
    for (;; ++place) {
        const int letter = text_byte(text, place);
        int width;
        if (letter < 0) { end_line(line, place, place, 1); line->final = 1; return; }
        if (letter == LETTER_CR && text_byte(text, place + 1) == LETTER_LF) { end_line(line, place, place + 2, 1); return; }
        if (paper_leaves_out(breaker, place, letter)) {
            if (letter == LETTER_BREAK) { end_line(line, place, place + 1, 1); return; } /* It still ends its paragraph. */
            continue;
        }
        if (letter == LETTER_NEW_LINE) { end_line(line, place, place + 1, 0); return; }
        if (letter == LETTER_COLUMN_BREAK) { line->has_column_break = 1; end_line(line, place + 1, place + 1, 0); return; }
        if (letter == LETTER_BREAK) { /* It has a line to itself. */
            if (has_letters) { end_line(line, place, place, 0); return; }
            line->break_kind = ends_section(text->document, place + 1) ? SECTION_BREAK : PAGE_BREAK;
            end_line(line, place + 1, place + 1, 1);
            return;
        }
        width = letter == LETTER_TAB ? tab_columns(breaker, line->format, place, (int)column, line->right_edge) : paper_width(breaker, place, letter);
        if (column + width > line->right_edge) {
            if (letter == ' ') { end_behind_spaces(breaker, line, place); return; }
            if (has_letters) {
                if (word_start > line->start) place = word_start;
                end_line(line, place, place, 0);
                return;
            }
        }
        has_letters = 1;
        column += width;
        if (letter == ' ') word_start = place + 1;
    }
}
