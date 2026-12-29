/* Loaded helpers for searches and safe deletion while hidden text is out of sight. */
#include "hidden_text.h"
#include "properties.h"
#include "styles.h"

/* Decode once for a format stretch, including inherited character styles. */
int hidden_range(TextReader *reader, uint32_t place, uint32_t *from, uint32_t *until) {
    size_t length;
    const uint8_t *bytes;
    unsigned format, paragraph = 0;
    if (place >= reader->document->length) { *from = *until = reader->document->length; return 0; }
    format = letter_format_at(reader, place, until);
    *from = reader->letters_from;
    if (!format && reader->document->shown_sheet) {
        uint32_t end;
        paragraph = format_of_paragraph(reader, place);
        paragraph_format_at(reader, place, &end);
        if (end < *until) *until = end;
        {
            const uint32_t start = paragraph_start(reader, place);
            if (*from < start) *from = start;
        }
    }
    bytes = format_bytes(LETTER_FORMATS, shown_letters(reader->document->shown_sheet, format, paragraph), &length);
    return letter_property(bytes, length, HIDDEN) != 0;
}

/* A match must consist entirely of visible text; replacing across hidden text would destroy it unseen. */
int hidden_between(TextReader *reader, uint32_t from, uint32_t until) {
    while (from < until) {
        uint32_t start, next;
        if (hidden_range(reader, from, &start, &next)) return 1;
        from = next > from ? next : from + 1;
    }
    return 0;
}

/* Word boundaries see the nearest shown byte, while paragraph ends remain boundaries of their own. */
int hidden_visible_byte(TextReader *reader, uint32_t place, int backwards) {
    uint32_t from, until;
    while (backwards ? place > 0 : place < reader->document->length) {
        int letter;
        if (backwards) --place;
        letter = text_byte(reader, place);
        if (letter == LETTER_CR || letter == LETTER_LF || letter == LETTER_BREAK ||
            !hidden_range(reader, place, &from, &until)) return letter;
        if (backwards) {
            while (place > from) {
                letter = text_byte(reader, --place);
                if (letter == LETTER_CR || letter == LETTER_LF || letter == LETTER_BREAK) return letter;
            }
        } else {
            while (++place < until) {
                letter = text_byte(reader, place);
                if (letter == LETTER_CR || letter == LETTER_LF || letter == LETTER_BREAK) return letter;
            }
        }
    }
    return -1;
}

/* A note's visible number splits a hidden run, so Delete can still remove a number the user can see. */
static int hidden_edit_range(TextReader *reader, uint32_t place, uint32_t *from, uint32_t *until) {
    size_t number;
    const Document *document = reader->document;
    if (!hidden_range(reader, place, from, until)) return 0;
    for (number = first_link_from(document, *from); number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        int letter;
        if (link->place >= *until) break;
        if (link->kind != NOTE_NUMBER && link->kind != NOTE_TEXT) continue;
        letter = text_byte(reader, link->place);
        if (letter < 4 || letter > 5) continue;
        if (link->place == place) return 0;
        if (link->place < place) *from = link->place + 1;
        else { *until = link->place; break; }
    }
    return 1;
}

/* Find just the visible letter beyond hidden runs. Mixed-format CR/LF pairs must not take a hidden byte along. */
int hidden_erase_range(const Document *document, uint32_t cursor, int backwards, uint32_t *from, uint32_t *until) {
    TextReader reader;
    uint32_t start, end, place = cursor;
    reader_begin(&reader, document, place);
    if (backwards) {
        while (place) {
            --place;
            if (!hidden_edit_range(&reader, place, &start, &end)) break;
            place = start;
        }
        if (!cursor || (place == 0 && hidden_edit_range(&reader, 0, &start, &end))) return 0;
    } else {
        while (place < document->length && hidden_edit_range(&reader, place, &start, &end)) place = end;
        if (place >= document->length) return 0;
    }
    *from = place;
    *until = place + 1;
    if (text_byte(&reader, place) == LETTER_CR && text_byte(&reader, place + 1) == LETTER_LF &&
        !hidden_between(&reader, place + 1, place + 2)) ++*until;
    if (backwards && place && text_byte(&reader, place) == LETTER_LF && text_byte(&reader, place - 1) == LETTER_CR &&
        !hidden_between(&reader, place - 1, place)) --*from;
    return 1;
}
