/* Opens plain text. DOS text is used where it lies on the disk, as a Word file is. Text with other line ends, or in
 * UTF-8, is translated into the scratch file first, because a document has one byte per letter and CR LF at each line's end. */
#include "text_file.h"
#include "codepage.h"
#include "store.h"
#include "word_file.h"

#include <string.h>

enum { USUAL_TAB = 720, TEXT_TAB = 576 /* Four letters. */, OPTIONS_TAB = 4 };
enum { NOT_A_LETTER = 0xFFFFFFFFul };

/* What the first look at a file finds out. */
typedef struct {
    int file;
    uint32_t start, size;              /* The text begins behind a mark that some programs put before UTF-8. */
    uint32_t lines, letters, carriage_returns, pairs; /* Pairs of CR and LF. */
    int has_high, is_utf8, fits_437, fits_850, first_end_is_pair, ends_with_line;
} TextFacts;

/* A letter of UTF-8 that is put together from its bytes. */
typedef struct {
    uint32_t letter;  /* As far as it is known. */
    uint32_t least;   /* A smaller one would have needed fewer bytes, so it is wrong. */
    int missing;      /* How many bytes are still to come. */
} LetterParts;

/* Takes the next byte. Returns the letter once it is complete, or NOT_A_LETTER. Sets `*is_wrong` if this is no UTF-8. */
static uint32_t add_part(LetterParts *parts, unsigned byte, int *is_wrong) {
    if (parts->missing) {
        if ((byte & 0xC0) != 0x80) { *is_wrong = 1; return NOT_A_LETTER; }
        parts->letter = parts->letter << 6 | (byte & 0x3F);
        if (--parts->missing) return NOT_A_LETTER;
        if (parts->letter < parts->least || parts->letter > 0x10FFFFul || (parts->letter >= 0xD800 && parts->letter < 0xE000)) *is_wrong = 1;
        return parts->letter;
    }
    if (byte < 0x80) return byte;
    if (byte < 0xC2 || byte > 0xF4) { *is_wrong = 1; return NOT_A_LETTER; }
    parts->missing = byte < 0xE0 ? 1 : byte < 0xF0 ? 2 : 3;
    parts->letter = byte & (0x3Fu >> parts->missing);
    parts->least = parts->missing == 1 ? 0x80 : parts->missing == 2 ? 0x800 : 0x10000ul;
    return NOT_A_LETTER;
}

/* Goes through the whole file once. Returns 0 if it can't be read. */
static int look_at_text(TextFacts *facts) {
    LetterParts parts = {0, 0, 0};
    uint32_t place = facts->start;
    unsigned before = 0;
    int is_wrong = 0;
    facts->fits_437 = facts->fits_850 = 1;
    while (place < facts->size) {
        size_t count, number;
        const uint8_t *bytes = store_view(facts->file, place, &count);
        if (!bytes) return 0;
        for (number = 0; number < count; ++number) {
            const unsigned byte = bytes[number];
            if (byte == LETTER_CR) ++facts->carriage_returns;
            else if (byte == LETTER_LF) {
                if (before == LETTER_CR) ++facts->pairs;
                if (!facts->lines++) facts->first_end_is_pair = before == LETTER_CR;
            } else if (byte < 0x80) ++facts->letters;
            if ((byte >= 0x80 || parts.missing) && !is_wrong) {
                const uint32_t letter = add_part(&parts, byte, &is_wrong);
                facts->has_high = 1;
                if (!is_wrong && letter != NOT_A_LETTER) {
                    ++facts->letters;
                    if (byte_from_letter(letter, 437) < 0) facts->fits_437 = 0;
                    if (byte_from_letter(letter, 850) < 0) facts->fits_850 = 0;
                }
            }
            before = byte;
        }
        place += (uint32_t)count;
    }
    facts->ends_with_line = before == LETTER_LF;
    facts->is_utf8 = !is_wrong && !parts.missing;
    if (!facts->is_utf8) facts->letters = facts->size - facts->start - facts->carriage_returns - facts->lines; /* One byte each. */
    return 1;
}

/* The translated text while it is written to the scratch file. */
typedef struct { uint32_t place; unsigned count; uint8_t bytes[128]; int failed; } TextWriter;

/* Writes what is waiting. */
static void write_waiting(TextWriter *writer) {
    if (writer->count && !store_write(writer->place, writer->bytes, writer->count)) writer->failed = 1;
    writer->place += writer->count;
    writer->count = 0;
}

/* Adds one byte. */
static void put_byte(TextWriter *writer, unsigned byte) {
    if (writer->count == sizeof writer->bytes) write_waiting(writer);
    writer->bytes[writer->count++] = (uint8_t)byte;
}

/* Copies the text to the scratch file in the document's form. The last line's end is left out: no paragraph follows it. */
static int translate_text(const TextFacts *facts, int code_page, Piece *piece) {
    LetterParts parts = {0, 0, 0};
    TextWriter writer;
    uint32_t place = facts->start, lines_left = facts->lines - (facts->ends_with_line ? 1 : 0);
    int is_wrong = 0;
    memset(&writer, 0, sizeof writer);
    piece->length = facts->letters + 2 * lines_left;
    if (!piece->length) return 1;
    writer.place = piece->place = store_reserve(piece->length);
    if (writer.place == NO_ROOM) return 0;
    while (place < facts->size && !writer.failed) {
        uint8_t bytes[128];
        const size_t count = facts->size - place < sizeof bytes ? (size_t)(facts->size - place) : sizeof bytes;
        size_t number;
        if (!store_read(facts->file, place, bytes, count)) return 0;
        for (number = 0; number < count; ++number) {
            const unsigned byte = bytes[number];
            if (byte == LETTER_CR) continue; /* Only the LF counts. */
            if (byte == LETTER_LF) {
                if (lines_left) { --lines_left; put_byte(&writer, LETTER_CR); put_byte(&writer, LETTER_LF); }
            } else if (!facts->is_utf8) put_byte(&writer, byte);
            else {
                const uint32_t letter = add_part(&parts, byte, &is_wrong);
                if (letter != NOT_A_LETTER) {
                    const int found = byte_from_letter(letter, code_page);
                    put_byte(&writer, found < 0 ? '?' : (unsigned)found);
                }
            }
        }
        place += (uint32_t)count;
    }
    write_waiting(&writer);
    return !writer.failed;
}

/* The usual distance between tab stops, in twips. */
static void set_tabs(Document *document, unsigned distance) {
    document->options[OPTIONS_TAB] = (uint8_t)(distance & 255);
    document->options[OPTIONS_TAB + 1] = (uint8_t)(distance >> 8);
}

/* What isn't UTF-8 for certain is saved the way this system writes text. */
uint8_t usual_text_form(void) {
#ifdef __WATCOMC__
    return PLAIN_TEXT;
#elif defined(_WIN32)
    return PLAIN_TEXT | TEXT_IS_UTF8;
#else
    return PLAIN_TEXT | TEXT_IS_UTF8 | TEXT_ENDS_IN_LF;
#endif
}

/* How the file is to be saved: with the letters and line ends it has now. */
static uint8_t form_of(const TextFacts *facts) {
    uint8_t form = facts->lines ? (facts->first_end_is_pair ? PLAIN_TEXT : PLAIN_TEXT | TEXT_ENDS_IN_LF)
                                : (uint8_t)(usual_text_form() & ~TEXT_IS_UTF8);
    if (facts->start) form |= TEXT_HAS_MARK | TEXT_IS_UTF8;
    else if (facts->has_high ? facts->is_utf8 : usual_text_form() & TEXT_IS_UTF8) form |= TEXT_IS_UTF8;
    return form;
}

/* Fills the document with an opened file's text. Returns 0 without room or if the file can't be read. */
static int fill_document(Document *document, TextFacts *facts) {
    static const FormatPlaces no_formats = {0, {0, 0}, {0, 0}};
    static const uint8_t mark[] = {0xEF, 0xBB, 0xBF};
    uint8_t bytes[sizeof mark];
    Piece piece;
    memset(&piece, 0, sizeof piece);
    if (facts->size >= sizeof mark) {
        if (!store_read(facts->file, 0, bytes, sizeof bytes)) return 0;
        if (!memcmp(bytes, mark, sizeof mark)) facts->start = sizeof mark;
    }
    if (!look_at_text(facts)) return 0;
    document->text_form = form_of(facts);
    document->code_page = 437;
    if (facts->has_high && facts->is_utf8 && !facts->fits_437) {
        if (facts->fits_850) document->code_page = 850;
        else document->text_form |= TEXT_LOST_LETTERS;
        if (!facts->fits_850) document->cannot_save = "This text has letters that Electric Platen can't keep. They show as ?, and it can't be saved.";
    }
    set_tabs(document, TEXT_TAB);
    if ((facts->has_high && facts->is_utf8) || facts->pairs != facts->lines || facts->pairs != facts->carriage_returns) {
        if (!translate_text(facts, document->code_page, &piece)) return 0;
        piece.source = SCRATCH;
    } else {
        format_places_set(facts->file, &no_formats);
        piece.source = (uint16_t)facts->file;
        piece.place = facts->start;
        piece.length = facts->size - facts->start - (facts->ends_with_line ? 2 : 0);
    }
    if (piece.length && !pieces_replace(document, 0, 0, &piece, 1)) return 0;
    document->main_end = document->length;
    return 1;
}

/* Opens any file as plain text. */
static int text_open(Document *document, int file, uint32_t size, const char **problem) {
    TextFacts facts;
    *problem = "The text couldn't be opened. The disk may be full or damaged.";
    if (!document_begin(document)) return 0;
    memset(&facts, 0, sizeof facts);
    facts.file = file;
    facts.size = size;
    if (!fill_document(document, &facts)) { document_free(document); return 0; }
    *problem = NULL;
    return 1;
}

int document_open(Document *document, const char *path, const char **problem) {
    uint32_t size;
    uint8_t identity[2];
    const int file = store_open_file(path, &size);
    int done, is_word;
    if (file < 0) { *problem = "The file couldn't be opened."; return 0; }
    is_word = size >= sizeof identity && store_read(file, 0, identity, sizeof identity) &&
              (identity[0] == 0x31 || identity[0] == 0x32) && identity[1] == 0xBE;
    done = is_word ? word_open(document, path, problem) : text_open(document, file, size, problem);
    store_release_file(file); /* The document keeps it open if it needs it. */
    return done;
}

/* 1 if a name ends in .DOC, in capitals or not. */
static int is_word_name(const char *path) {
    static const char ending[] = ".doc";
    const size_t length = strlen(path);
    size_t number;
    if (length < 4) return 0;
    for (number = 0; number < 4; ++number) {
        const char letter = path[length - 4 + number];
        if ((letter >= 'A' && letter <= 'Z' ? letter + 32 : letter) != ending[number]) return 0;
    }
    return 1;
}

int document_new(Document *document, const char *path) {
    if (!document_begin(document)) return 0;
    set_tabs(document, USUAL_TAB);
    if (!*path || is_word_name(path)) return 1;
    document->text_form = usual_text_form();
    document->code_page = 437;
    set_tabs(document, TEXT_TAB);
    return 1;
}
