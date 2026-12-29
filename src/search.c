/* Finding and replacing text. A long document must be searched fast on a 386, so most bytes are only looked up in a table. */
#include "search.h"
#include "codepage.h"
#include "edit_parts.h"
#include "store.h"
#include "view_settings.h"
#include "hidden_text.h"
#include <string.h>

enum { IS_START = 1, IN_WORD = 2, NO_BYTE = -1 };

/* ---- Letters ---- */

/* The small letter of a capital of either code page, or the letter itself. */
static uint32_t small_form(uint32_t letter) {
    if (letter >= 'A' && letter <= 'Z') return letter + 32;
    if (letter >= 0xC0 && letter <= 0xDE && letter != 0xD7) return letter + 32;
    if (letter == 0x3A3 || letter == 0x3A6 || letter == 0x398 || letter == 0x3A9) return letter + 32; /* Greek. */
    return letter;
}

/* 1 for what makes up words: letters, digits and _. */
static int is_word_letter(uint32_t letter) {
    if (letter < 128) return (letter >= '0' && letter <= '9') || letter == '_' || (small_form(letter) >= 'a' && small_form(letter) <= 'z');
    return (letter >= 0xC0 && letter <= 0xFF && letter != 0xD7 && letter != 0xF7) || letter == 0xB5 || letter == 0x131 ||
        (letter >= 0x391 && letter <= 0x3C9);
}

/* Makes the tables for a document. Returns 0 if there is nothing to find or its code page lacks a letter of it. */
static int prepare(Search *search, const Document *document) {
    int number;
    if (!search->wanted.length) return 0;
    for (number = 0; number < 256; ++number) {
        const uint32_t letter = letter_from_byte((uint8_t)number, document->code_page);
        const int small = search->match_case || number < 32 ? number : byte_from_letter(small_form(letter), document->code_page);
        search->folded[number] = (uint8_t)(small < 0 ? number : small);
        search->kinds[number] = number >= 32 && is_word_letter(letter) ? IN_WORD : 0;
    }
    for (number = 0; number < search->wanted.length; ++number) {
        const uint16_t letter = search->wanted.letters[number];
        const int byte = letter < 32 ? (int)letter : byte_from_letter(letter, document->code_page);
        if (byte < 0) return 0;
        search->pattern[number] = search->folded[byte];
    }
    for (number = 0; number < 256; ++number) if (search->folded[number] == search->pattern[0]) search->kinds[number] |= IS_START;
    return 1;
}

/* ---- Finding ---- */

/* 1 if a byte that was read belongs to a word. */
static int in_word(const Search *search, int byte) { return byte >= 0 && search->kinds[byte] & IN_WORD; }

/* 1 if a match starts at a place. `before` is the byte that counts as the one before it, or NO_BYTE to read it. */
static int is_match(const Search *search, TextReader *reader, uint32_t place, int before) {
    const uint32_t end = place + (uint32_t)search->wanted.length;
    int number;
    for (number = 0; number < search->wanted.length; ++number) {
        const int byte = text_byte(reader, place + (uint32_t)number);
        if (byte < 0 || search->folded[byte] != search->pattern[number]) return 0;
    }
    if (!view_settings.hidden_text && hidden_between(reader, place, end)) return 0;
    if (!search->whole_word) return 1;
    if (!view_settings.hidden_text) return !in_word(search, hidden_visible_byte(reader, place, 1)) &&
        !in_word(search, hidden_visible_byte(reader, end, 0));
    if (before == NO_BYTE && place) before = text_byte(reader, place - 1);
    return !in_word(search, before) && !in_word(search, text_byte(reader, end));
}

/* The first match that starts from `place` up to `until`, or NO_ROOM. `before` is for a match at `place` itself. */
static uint32_t first_match(const Search *search, const Document *document, uint32_t place, uint32_t until, int before) {
    const uint32_t first = place;
    TextReader reader, closer;
    reader_begin(&reader, document, place);
    reader_begin(&closer, document, place);
    while (place < until) {
        unsigned count, number;
        const uint8_t *bytes = text_run(&reader, place, &count);
        if (!bytes) break;
        if (until - place < count) count = (unsigned)(until - place);
        for (number = 0; number < count; ++number) {
            unsigned again;
            if (!(search->kinds[bytes[number]] & IS_START)) continue;
            if (is_match(search, &closer, place + number, place + number == first ? before : NO_BYTE)) return place + number;
            bytes = text_run(&reader, place, &again); /* Looking closer can have moved another page in its place. */
            if (!bytes) return NO_ROOM;
        }
        place += count;
    }
    return NO_ROOM;
}

/* The last match that starts from `from` up to `place`, or NO_ROOM. */
static uint32_t last_match(const Search *search, const Document *document, uint32_t from, uint32_t place) {
    TextReader reader, closer;
    reader_begin(&reader, document, place);
    reader_begin(&closer, document, place);
    while (place-- > from) {
        const int byte = text_byte(&reader, place);
        if (byte >= 0 && search->kinds[byte] & IS_START && is_match(search, &closer, place, NO_BYTE)) return place;
    }
    return NO_ROOM;
}

int search_find(Search *search, const Document *document, uint32_t start, uint32_t *found, int *wrapped) {
    *wrapped = 0;
    if (!prepare(search, document)) return 0;
    *found = search->up ? last_match(search, document, 0, start) : first_match(search, document, start, document->length, NO_BYTE);
    if (*found != NO_ROOM) return 1;
    *found = search->up ? last_match(search, document, start, document->length) : first_match(search, document, 0, start, NO_BYTE);
    *wrapped = *found != NO_ROOM;
    return *wrapped;
}

void search_take(Search *search, const Document *document, uint32_t from, uint32_t to) {
    uint16_t letters[LONGEST_SEARCH];
    TextReader reader;
    uint32_t place;
    if (from >= to || to - from > LONGEST_SEARCH) return;
    reader_begin(&reader, document, from);
    for (place = from; place < to; ++place) {
        const int byte = text_byte(&reader, place);
        /* No marks, breaks, footnote numbers or fields. */
        if (byte < 32 && byte != LETTER_TAB && byte != LETTER_NEW_LINE && byte != LETTER_SOFT_HYPHEN) return;
        letters[place - from] = (uint16_t)letter_from_byte((uint8_t)byte, document->code_page);
    }
    memcpy(search->wanted.letters, letters, sizeof letters);
    search->wanted.length = (int)(to - from);
}

/* ---- Replacing ---- */

/* The replacement in the document's code page. Returns 0 if that lacks a letter. */
static int replacement_bytes(const Search *search, const Document *document, uint8_t *bytes) {
    int number;
    for (number = 0; number < search->replacement.length; ++number) {
        const int byte = byte_from_letter(search->replacement.letters[number], document->code_page);
        if (byte < 0) return 0;
        bytes[number] = (uint8_t)byte;
    }
    return 1;
}

/* Puts new text, which lies in the scratch file, in the place of a match. */
static int put_text(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, uint32_t stored, int length) {
    Replacement edit;
    int format;
    if (!length) return edit_erase(editor, cursor, from, to);
    edit_cursor_moved(editor); /* A look chosen for the next letter isn't for this. */
    format = typed_format(editor, from, to);
    if (format < 0) return EDIT_NO_ROOM;
    begin_replacement(&editor->document, &edit, from, to);
    edit.before.place = stored;
    edit.before.length = edit.inserted = (uint32_t)length;
    edit.before.letters = (uint16_t)format;
    edit.before.source = SCRATCH;
    return replace_with_notes(editor, cursor, &edit, SINGLE_STEP, NULL);
}

/* Stores the replacement. Returns EDIT_DONE or why that isn't possible. */
static int store_replacement(const Search *search, const Editor *editor, uint32_t *stored) {
    uint8_t bytes[LONGEST_SEARCH];
    *stored = 0;
    if (!replacement_bytes(search, &editor->document, bytes)) return EDIT_WRONG_LETTER;
    if (search->replacement.length) *stored = store_add(bytes, (size_t)search->replacement.length);
    return *stored == NO_ROOM ? EDIT_NO_ROOM : EDIT_DONE;
}

int search_replace(Search *search, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    TextReader reader;
    uint32_t stored;
    int result;
    if (!prepare(search, &editor->document) || to - from != (uint32_t)search->wanted.length) return EDIT_NOTHING;
    reader_begin(&reader, &editor->document, from);
    if (!is_match(search, &reader, from, NO_BYTE)) return EDIT_NOTHING;
    result = store_replacement(search, editor, &stored);
    return result == EDIT_DONE ? put_text(editor, cursor, from, to, stored, search->replacement.length) : result;
}

long search_replace_all(Search *search, Editor *editor, uint32_t *cursor) {
    const Document *document = &editor->document;
    uint32_t place = 0, stored, first_end = 0;
    long count = 0;
    int result, before = NO_BYTE;
    if (!prepare(search, document)) return 0;
    result = store_replacement(search, editor, &stored);
    if (result != EDIT_DONE) return result;
    while ((place = first_match(search, document, place, document->length, before)) != NO_ROOM) {
        const uint32_t end = place + (uint32_t)search->wanted.length;
        TextReader reader;
        reader_begin(&reader, document, end - 1);
        before = text_byte(&reader, end - 1); /* The next match is judged by the text as it was. */
        result = put_text(editor, cursor, place, end, stored, search->replacement.length);
        if (result != EDIT_DONE) {
            if (count) take_back_step(editor, cursor);
            return result;
        }
        if (count++) join_last_change(editor); else first_end = *cursor;
        place += (uint32_t)search->replacement.length;
    }
    if (count) *cursor = first_end;
    edit_cursor_moved(editor);
    return count;
}
