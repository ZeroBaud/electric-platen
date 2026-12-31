/* Turns a document's text into the system's, UTF-16 with CR LF, and back. The system itself is in screen_windows.c. */
#include "clipboard.h"
#include "codepage.h"
#include "edit_parts.h"
#include "hidden_text.h"
#include "memory.h"
#include "screen.h"
#include "store.h"
#include "view_settings.h"
#include <string.h>

/* ---- To other programs ---- */

/* Goes through a stretch and returns how many units its text has. Writes them too, unless `units` is NULL; never more than `room`.
   Sets `*is_unread` after a disk error. */
static size_t text_units(const Document *document, uint32_t from, uint32_t to, uint16_t *units, size_t room, int *is_unread) {
    TextReader reader;
    uint32_t place, looked_until = from;
    size_t count = 0;
    int is_hidden = 0;
    reader_begin(&reader, document, from);
    for (place = from; place < to; ++place) {
        uint16_t written[2];
        unsigned number, size = 1;
        int byte;
        if (place >= looked_until && !view_settings.hidden_text) {
            uint32_t start;
            is_hidden = hidden_range(&reader, place, &start, &looked_until);
        }
        byte = text_byte(&reader, place);
        if (byte < 0) { *is_unread = 1; return count; }
        written[0] = (uint16_t)letter_from_byte((uint8_t)byte, document->code_page);
        if (byte == LETTER_NEW_LINE || byte == LETTER_BREAK || byte == LETTER_COLUMN_BREAK) {
            /* Other programs show these as boxes, so each just ends the line. */
            written[0] = LETTER_CR;
            written[1] = LETTER_LF;
            size = 2;
        } else if ((byte < 32 && byte != LETTER_TAB && byte != LETTER_CR && byte != LETTER_LF) || byte == 127) continue; /* Numbers of pages and notes, soft hyphens. */
        if (is_hidden && byte != LETTER_CR && byte != LETTER_LF && byte != LETTER_BREAK) continue;
        for (number = 0; number < size; ++number, ++count) if (units && count < room) units[count] = written[number];
    }
    return count;
}

int clipboard_give(const Document *document, uint32_t from, uint32_t to) {
    int is_unread = 0;
    const size_t count = text_units(document, from, to, NULL, 0, &is_unread);
    uint16_t *units = is_unread ? NULL : screen_clipboard_room(count);
    if (units) text_units(document, from, to, units, count, &is_unread);
    return screen_clipboard_give(units && !is_unread);
}

/* ---- From other programs ---- */

/* The next letter of UTF-16. Half a pair, which some programs leave behind, counts as a letter that nobody has. */
static uint32_t next_letter(const uint16_t *units, size_t count, size_t *place) {
    const uint32_t first = units[(*place)++];
    if (first < 0xD800 || first > 0xDFFF) return first;
    if (first < 0xDC00 && *place < count && units[*place] >= 0xDC00 && units[*place] <= 0xDFFF)
        return 0x10000ul + ((first - 0xD800) << 10) + (units[(*place)++] - 0xDC00u);
    return 0xFFFD;
}

/* What a typewriter would put for a letter that DOS never had, or NULL. The text is plain ASCII; it may be empty. */
static const char *plain_spelling(uint32_t letter) {
    if (letter >= 0x2000 && letter <= 0x200A) return " ";
    if (letter >= 0x200B && letter <= 0x200F) return "";  /* These take no room and only steer other programs. */
    if (letter >= 0x202A && letter <= 0x202E) return "";
    if (letter >= 0xFE00 && letter <= 0xFE0F) return "";
    switch (letter) {
    case 0x2018: case 0x2019: case 0x201B: case 0x2032: return "'";
    case 0x201A: return ",";
    case 0x201C: case 0x201D: case 0x201E: case 0x201F: case 0x2033: return "\"";
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2212: return "-";
    case 0x2014: case 0x2015: return "--";
    case 0x2022: case 0x25CF: case 0x25AA: return "*";
    case 0x2026: return "...";
    case 0x00A0: case 0x202F: case 0x205F: case 0x3000: return " ";
    case 0x00AD: case 0x2060: case 0xFEFF: return "";
    case 0x00A9: return "(c)";
    case 0x00AE: return "(R)";
    case 0x2122: return "(TM)";
    case 0x20AC: return "EUR";
    default: return NULL;
    }
}

/* The document's bytes while they are written to the scratch file. Without a place they are only counted. */
typedef struct { uint32_t place, total; unsigned count; int is_counting, failed; uint8_t bytes[128]; } ByteWriter;

/* Writes what is waiting. */
static void write_waiting(ByteWriter *writer) {
    if (writer->count && !store_write(writer->place, writer->bytes, writer->count)) writer->failed = 1;
    writer->place += writer->count;
    writer->count = 0;
}

/* Adds one byte. */
static void put_byte(ByteWriter *writer, unsigned byte) {
    ++writer->total;
    if (writer->is_counting) return;
    writer->bytes[writer->count++] = (uint8_t)byte;
    if (writer->count == sizeof writer->bytes) write_waiting(writer);
}

/* Puts the system's text into the form of a document. Every kind of line end becomes a paragraph's. */
static void put_text(ByteWriter *writer, const Document *document, const uint16_t *units, size_t count, int *lost) {
    size_t place = 0;
    while (place < count && !writer->failed) {
        const uint32_t letter = next_letter(units, count, &place);
        const char *spelling;
        int byte;
        if (letter == LETTER_CR || letter == LETTER_LF || letter == LETTER_BREAK || letter == 0x85 || letter == 0x2028 || letter == 0x2029 ||
            (letter == LETTER_NEW_LINE && document->text_form)) {
            if (letter == LETTER_CR && place < count && units[place] == LETTER_LF) ++place;
            put_byte(writer, LETTER_CR);
            put_byte(writer, LETTER_LF);
            continue;
        }
        if (letter < 32 ? letter != LETTER_TAB && letter != LETTER_NEW_LINE : letter >= 127 && letter < 160) continue;
        byte = letter == 0xAD ? -1 : byte_from_letter(letter, document->code_page);
        if (byte >= 0) { put_byte(writer, (unsigned)byte); continue; }
        spelling = plain_spelling(letter);
        if (!spelling) { spelling = "?"; *lost = 1; }
        for (; *spelling; ++spelling) put_byte(writer, (uint8_t)*spelling);
    }
    write_waiting(writer);
}

/* Puts the system's text in the place of a stretch, with the looks that typed letters would have there. */
static int paste_units(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const uint16_t *units, size_t count, int *lost) {
    const Document *document = &editor->document;
    ByteWriter writer;
    TextReader reader;
    Replacement edit;
    int format;
    if (crosses_note(document, from, to)) return EDIT_BLOCKED;
    if (count > 0x20000000ul) return EDIT_NO_ROOM; /* The places in a document must not run over. */
    memset(&writer, 0, sizeof writer);
    writer.is_counting = 1;
    put_text(&writer, document, units, count, lost);
    if (!writer.total) return EDIT_NOTHING;
    if (writer.total >= 0xFFFFFFFEul - document->length) return EDIT_NO_ROOM;
    format = typed_format(editor, from, to);
    if (format < 0) return EDIT_NO_ROOM;
    begin_replacement(document, &edit, from, to);
    edit.inserted = edit.before.length = writer.total;
    edit.before.place = writer.place = store_reserve(writer.total);
    if (writer.place == NO_ROOM) return EDIT_NO_ROOM;
    writer.is_counting = 0;
    put_text(&writer, document, units, count, lost);
    if (writer.failed) return EDIT_NO_ROOM;
    reader_begin(&reader, document, to);
    edit.before.source = SCRATCH;
    edit.before.letters = (uint16_t)format;
    edit.before.paragraphs = (uint16_t)format_of_paragraph(&reader, to);
    return replace_with_notes(editor, cursor, &edit, SINGLE_STEP, NULL);
}

/* 1 if the last thing copied anywhere was copied here. */
static int own_is_newest(void) { return edit_can_paste() && screen_clipboard_is_ours(); }

int clipboard_can_paste(void) {
    return own_is_newest() || screen_clipboard_has_text();
}

int clipboard_paste(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char **remark) {
    uint16_t *units;
    size_t count;
    int result, lost = 0;
    *remark = NULL;
    if (own_is_newest()) return edit_paste(editor, cursor, from, to);
    units = screen_clipboard_take(&count);
    if (!units) {
        *remark = "The text couldn't be fetched from the other program. Try again.";
        return EDIT_NOTHING;
    }
    result = paste_units(editor, cursor, from, to, units, count, &lost);
    memory_free(units);
    if (result == EDIT_DONE && lost) *remark = "Pasted. Letters that this document can't hold show as ?.";
    return result;
}
