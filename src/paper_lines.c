/* Breaks lines for paper, as described in paper_lines.h. */
#include "paper_lines.h"
#include "codepage.h"
#include "lines_parts.h"
#include "printer.h"
#include "properties.h"
#include "styles.h"
#include "scan.h"
#include <string.h>

#define NEVER 0xFFFFFFFFul
#ifndef SCREEN_COPY
#define SCREEN_COPY 0 /* 1 in the copy for the screen: see screen_lines.c. */
#endif
enum { FIRST_NOTE_FIELD = 4, LAST_FIELD = 5 };
enum { LONGEST_RUN = 100 }; /* Hardly a line has more letters, so looking further would be wasted. */

int small_capital_size(int half_points) { return half_points * 4 / 5 > 0 ? half_points * 4 / 5 : 1; }

/* Reuses paragraph stretches and decoded formats; lines_begin forgets all after edits. */
const PaperLook *paper_look(LineBreaker *breaker, uint32_t place) {
    PaperLook *look = &breaker->look;
    uint32_t until;
    size_t length;
    const uint8_t *bytes;
    if (place >= look->from && place < look->until) return look;
    unsigned format, shown, number;
    uint32_t paragraph_until;
    unsigned paragraph = 0;
    if (look->until) {
        for (number = 0; number < 7; ++number) {
            PaperLook *recent = &breaker->recent_looks[number];
            if (place >= recent->from && place < recent->until) {
                PaperLook previous = *look;
                *look = *recent;
                *recent = previous;
                return look;
            }
        }
        breaker->recent_looks[breaker->next_look] = *look;
        breaker->next_look = (breaker->next_look + 1) % 7;
    }
    format = letter_format_at(&breaker->text, place, &until);
    if (!format && breaker->text.document->shown_sheet) {
        const TextReader *text = &breaker->text;
        paragraph = format_of_paragraph(&breaker->text, place);
        /* Mostly that has just found how far the format holds. */
        if (place >= text->format_from && place < text->format_until) paragraph_until = text->format_until;
        else paragraph_format_at(&breaker->text, place, &paragraph_until);
        if (paragraph_until < until) until = paragraph_until;
    }
    shown = shown_letters(breaker->text.document->shown_sheet, format, paragraph);
    for (number = 0; number < 7; ++number) {
        const PaperLook *recent = &breaker->recent_looks[number];
        if (recent->has_properties && recent->shown == shown) {
            *look = *recent;
            look->from = place;
            look->until = until > place ? until : place + 1;
            return look;
        }
    }
    bytes = format_bytes(LETTER_FORMATS, shown, &length);
    look->shown = shown;
    look->has_properties = 1;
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

#if SCREEN_COPY
/* Screen symbols keep their ordinary meaning unless their format hides them. */
int screen_leaves_out(LineBreaker *breaker, uint32_t place, int letter) {
    return letter >= 0 && paper_look(breaker, place)->is_hidden && paper_leaves_out(breaker, place, letter);
}

/* Limit ordinary bytes to one format, jumping hidden stretches without decoding each letter.
   Paragraph ends remain structural, and note numbers and picture links follow paper's exceptions. */
const uint8_t *screen_text_run(LineBreaker *breaker, uint32_t *place, unsigned *count) {
    uint32_t progress = *place;
    for (;;) {
        const PaperLook *look = paper_look(breaker, *place);
        const uint32_t until = look->until;
        const int hidden = look->is_hidden && !breaker->shows_hidden;
        const uint8_t *bytes = text_run(&breaker->text, *place, count);
        unsigned plain;
        if (!bytes) return NULL;
        if (until - *place < *count) *count = (unsigned)(until - *place);
        if (!hidden) return bytes;
        plain = scan_printable(bytes, *count);
        if (plain) {
            *place += plain;
            if (*place - progress >= HIDDEN_PROGRESS_STEP) {
                progress = *place;
                if (lines_hidden_progress && !lines_hidden_progress(*place)) { *count = 0; return NULL; }
            }
            continue;
        }
        if (*bytes == LETTER_CR || *bytes == LETTER_LF || *bytes == LETTER_BREAK ||
            !paper_leaves_out(breaker, *place, *bytes)) return bytes;
        ++*place;
    }
}

/* Use paper's empty-paragraph rule while leaving one caret row for an entirely hidden document. */
uint32_t screen_line_start(LineBreaker *breaker, uint32_t start) {
    if (starts_paragraph(&breaker->text, start)) {
        const uint32_t next = paper_paragraph(breaker, start);
        if (next != NEVER) return next;
        if (start) {
            const uint32_t above = paper_place_above(breaker, start);
            if (above != NEVER) return paragraph_start(&breaker->text, above);
        }
        return 0; /* Paper also keeps the first paragraph's empty row when everything is hidden. */
    }
    return start;
}
#else
#define screen_leaves_out paper_leaves_out
#endif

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
#if SCREEN_COPY
        {
            unsigned count;
            const uint8_t *bytes = screen_text_run(breaker, &place, &count);
            letter = bytes ? *bytes : -1;
        }
#else
        letter = text_byte(&breaker->text, place);
#endif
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

/* Forgets text ranges before another paragraph, retaining immutable decoded format properties. */
void paper_begin_paragraph(LineBreaker *breaker, uint32_t place) {
    PictureLink link;
    unsigned number;
    if (breaker->look.has_properties) breaker->recent_looks[breaker->next_look] = breaker->look;
    breaker->look.until = 0;
    for (number = 0; number < 7; ++number) breaker->recent_looks[number].until = 0;
    breaker->next_look = 0;
    breaker->shows_hidden = picture_link(breaker, paragraph_start(&breaker->text, place), &link);
}

/* ---- Lines ---- */

#if !SCREEN_COPY
/* Ends a line behind the spaces from a place on, since they may hang over the edge. */
static void end_behind_spaces(LineBreaker *breaker, TextLine *line, uint32_t place) {
    int letter;
    do letter = text_byte(&breaker->text, ++place); while (letter == ' ' || paper_leaves_out(breaker, place, letter));
    if (letter < 0) { end_line(line, place, place, 1); line->final = 1; }
    else if (letter == LETTER_CR && text_byte(&breaker->text, place + 1) == LETTER_LF) end_line(line, place, place + 2, 1);
    else end_line(line, place, place, 0);
}

#endif

/* Returns visible ASCII with rounded table widths, or ordinary fixed-width bytes; zero uses the slow path. */
unsigned paper_run(LineBreaker *breaker, uint32_t place, const uint8_t **bytes, int *width, const uint16_t **table) {
    const PaperLook *look = paper_look(breaker, place);
    unsigned count;
    if (look->is_hidden && !breaker->shows_hidden) return 0;
    *width = breaker->unit == 1 ? printer_fixed_width(look->font, look->half_points) : 1;
    *table = NULL;
    if (breaker->unit == 1 && (!*width || look->small_capitals)) {
        *width = 0;
        *table = printer_ready_widths(look->font, look->half_points, look->bold, look->italic, look->capitals, look->small_capitals);
        if (!*table) return 0;
    }
    *bytes = text_run(&breaker->text, place, &count);
    if (!*bytes) return 0;
    if (look->until - place < count) count = (unsigned)(look->until - place);
    if (count > LONGEST_RUN) count = LONGEST_RUN;
    return *table ? scan_ascii(*bytes, count) : scan_printable(*bytes, count);
}

#if !SCREEN_COPY
/* Finds the next paper line, counting ordinary words directly from buffered text. */
void paper_find_end(LineBreaker *breaker, TextLine *line) {
    TextReader *text = &breaker->text;
    uint32_t place = line->start, word_start = line->start;
    int32_t column = line->left_edge;
    int has_letters = 0;
    for (;; ++place) {
        const uint8_t *bytes;
        const uint16_t *table;
        int width, letter;
        unsigned count = paper_run(breaker, place, &bytes, &width, &table);
        if (count) {
            unsigned offset;
            /* Ordinary letters share a width. Divide once for the room, then
               find the last word boundary without adding each letter's width. */
            if (column < line->right_edge && width > 0) {
                unsigned fit = (unsigned)((line->right_edge - column) / width);
                unsigned space;
                if (fit > count) fit = count;
                space = scan_last_space(bytes, fit);
                if (space) word_start = place + space;
                if (fit) {
                    column += (int32_t)fit * width;
                    place += fit;
                    has_letters = 1;
                    bytes += fit;
                    count -= fit;
                }
            }
            if (table) {
                uint32_t measured = scan_widths(bytes, table, count,
                    column < line->right_edge ? (unsigned)(line->right_edge - column) : 0);
                unsigned fit = (unsigned)(measured & 65535u);
                unsigned space = scan_last_space(bytes, fit);
                if (space) word_start = place + space;
                column += measured >> 16;
                if (fit) has_letters = 1;
                place += fit;
                bytes += fit;
                count -= fit;
            }
            for (offset = 0; offset < count; ++offset, ++place) {
                letter = bytes[offset];
                if (table) width = table[letter - 32];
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
            --place;
            continue;
        }
        letter = text_byte(text, place);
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

#endif

/* Aligns a paper line without crossing overlays for its letters. */
void paper_align_line(LineBreaker *breaker, TextLine *line, int alignment) {
    uint32_t place, first_word = 0, text_end = line->start;
    int spaces = 0, spaces_before_word = 0, text_column = line->left_edge, extra;
    LineWalk walk;
    if (alignment == ALIGN_LEFT || line->break_kind) return;
    if (alignment == ALIGN_JUSTIFIED && (line->last || text_byte(&breaker->text, line->end) == LETTER_NEW_LINE)) return;
    walk_begin(&walk, line);
    for (place = line->start; place < line->end; ) {
        unsigned count, letters;
        const uint8_t *bytes;
#if SCREEN_COPY
        screen_text_run(breaker, &place, &count);
        if (place >= line->end) break;
#endif
        bytes = text_run(&breaker->text, place, &count);
        const uint32_t from = place;
        if (!bytes) break;
        if (count > line->end - place) count = (unsigned)(line->end - place);
        if (screen_leaves_out(breaker, place, *bytes)) { ++place; continue; }
        {
            int width;
            const uint16_t *table;
            letters = paper_run(breaker, place, &bytes, &width, &table);
            if (letters > count) letters = count;
            if (letters) {
                unsigned offset, ink = letters, leading = 0; /* `ink` is up to the last letter that isn't a space. */
                uint32_t measured;
                while (ink && bytes[ink - 1] == ' ') --ink;
                while (leading < ink && bytes[leading] == ' ') ++leading;
                measured = table ? scan_widths(bytes, table, letters, 32767) : 0;
                if (!table || (unsigned)(measured & 65535u) == letters) {
                    unsigned gaps = scan_count_spaces(bytes, ink);
                    int total = table ? (int)(measured >> 16) : (int)letters * width;
                    int trailing = table ? (letters - ink) * table[0] : (letters - ink) * width;
                    if (ink) {
                        if (text_end == line->start) { first_word = place + leading; spaces -= leading; }
                        spaces_before_word = spaces + gaps;
                        text_end = place + ink;
                        text_column = WALK_COLUMN(&walk) + total - trailing;
                    }
                    if (text_end > line->start) spaces += gaps + letters - ink;
                    walk.plain += total;
                    place += letters;
                    continue;
                }
                for (offset = 0; offset < letters; ++offset, ++place) {
                    walk.plain += table ? table[bytes[offset] - 32] : width;
                    if (bytes[offset] == ' ') { if (text_end > line->start) ++spaces; continue; }
                    if (text_end == line->start) first_word = place;
                    spaces_before_word = spaces;
                    text_end = place + 1;
                    text_column = WALK_COLUMN(&walk);
                }
                continue;
            }
        }
        {
            const int letter = *bytes;
            walk.plain += letter == LETTER_TAB ? tab_columns(breaker, line->format, place, walk.plain, line->right_edge) : paper_width(breaker, place, letter);
            ++place;
            if (letter == ' ') { if (text_end > line->start) ++spaces; continue; }
        }
        if (text_end == line->start) first_word = from;
        spaces_before_word = spaces;
        text_end = place;
        text_column = WALK_COLUMN(&walk);
    }
    extra = line->right_edge - text_column;
    if (extra <= 0) return;
    if (alignment != ALIGN_JUSTIFIED) { line->moved = alignment == ALIGN_CENTER ? extra / 2 : extra; return; }
    if (!spaces_before_word) return;
    line->stretch_from = first_word;
    line->stretch_to = text_end;
    line->stretch_each = extra / spaces_before_word;
    line->stretch_more = extra % spaces_before_word;
}

#if !SCREEN_COPY
/* Measures a paper line beyond its page without crossing overlays for its letters. */
int paper_line_overflow(LineBreaker *breaker, const TextLine *line) {
    LineWalk walk;
    uint32_t place;
    if (!line->is_printed || line->break_kind) return 0;
    walk_begin(&walk, line);
    for (place = line->start; place < line->end; ) {
        const uint8_t *bytes;
        const uint16_t *table;
        int width;
        unsigned count = paper_run(breaker, place, &bytes, &width, &table);
        if (count) {
            if (count > line->end - place) count = (unsigned)(line->end - place);
            unsigned offset;
            if (table) {
                for (offset = 0; offset < count; ++offset) walk.plain += table[bytes[offset] - 32];
            } else walk.plain += (int)count * width;
            for (offset = 0; offset < count; ++offset, ++place)
                if (bytes[offset] == ' ' && place >= line->stretch_from && place < line->stretch_to)
                    walk.added += line->stretch_each + (walk.stretched++ < line->stretch_more);
        } else {
            const int letter = text_byte(&breaker->text, place);
            if (!paper_leaves_out(breaker, place, letter)) {
                walk.plain += letter == LETTER_TAB ? tab_columns(breaker, line->format, place, walk.plain, line->right_edge) : paper_width(breaker, place, letter);
                if (letter == ' ' && place >= line->stretch_from && place < line->stretch_to)
                    walk.added += line->stretch_each + (walk.stretched++ < line->stretch_more);
            }
            ++place;
        }
    }
    return WALK_COLUMN(&walk) > line->page_width ? WALK_COLUMN(&walk) - line->page_width : 0;
}

#endif

/* Measures the text after a paper tab, retaining the first decimal point's position. */
void paper_measure_behind(LineBreaker *breaker, uint32_t place, int most, int32_t *all, int32_t *before_point) {
    int is_found = 0;
    *all = *before_point = 0;
    while (*all <= most) {
        const uint8_t *bytes;
        const uint16_t *table;
        int width;
        unsigned count;
#if SCREEN_COPY
        bytes = screen_text_run(breaker, &place, &count);
        if (!bytes) break;
        count = scan_printable(bytes, count);
        width = 1;
        table = NULL;
#else
        count = paper_run(breaker, place, &bytes, &width, &table);
#endif
        if (count) {
            unsigned offset;
            for (offset = 0; offset < count && *all <= most; ++offset, ++place) {
                if (bytes[offset] == '.' && !is_found) { *before_point = *all; is_found = 1; }
                *all += table ? table[bytes[offset] - 32] : width;
            }
        } else {
            const int letter = text_byte(&breaker->text, place);
            if (letter < 0 || letter == LETTER_TAB || letter == LETTER_NEW_LINE || letter == LETTER_BREAK || letter == LETTER_CR) break;
            if (!screen_leaves_out(breaker, place, letter)) {
                if (letter == '.' && !is_found) { *before_point = *all; is_found = 1; }
                *all += paper_width(breaker, place, letter);
            }
            ++place;
        }
    }
    if (!is_found) *before_point = *all;
}
