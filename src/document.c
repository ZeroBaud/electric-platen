/* The document in memory: paragraphs, the table of formats, and UTF-8 letters. */
#include "document.h"
#include "memory.h"

#include <string.h>

void document_begin(Document *document) {
    static const uint8_t no_bytes[1] = {0};
    memset(document, 0, sizeof *document);
    document->code_page = 437;
    /* Number 0 is Word's default formatting in every table. If there is no memory even for this,
       format_number() runs into the same shortage later and reports it. */
    format_number(&document->letter_formats, no_bytes, 0);
    format_number(&document->paragraph_formats, no_bytes, 0);
    format_number(&document->section_formats, no_bytes, 0);
    format_number(&document->names, no_bytes, 0);
}

static void free_formats(FormatTable *table) {
    memory_free(table->bytes);
    memory_free(table->places);
}

void document_free(Document *document) {
    size_t number;
    for (number = 0; number < document->paragraph_count; ++number) memory_free(document->paragraphs[number]);
    memory_free(document->paragraphs);
    free_formats(&document->letter_formats);
    free_formats(&document->paragraph_formats);
    free_formats(&document->section_formats);
    free_formats(&document->names);
    memory_free(document->summary);
    memset(document, 0, sizeof *document);
}

Paragraph *paragraph_new(const Paragraph *heading, const Link *links, const LetterRun *runs, const char *text) {
    Paragraph *paragraph = memory_resize(NULL, paragraph_size(heading));
    char *place = (char *)(paragraph + 1);
    if (!paragraph) return NULL;
    *paragraph = *heading;
    if (heading->link_count) memcpy(place, links, heading->link_count * sizeof *links);
    place += heading->link_count * sizeof *links;
    if (heading->run_count) memcpy(place, runs, heading->run_count * sizeof *runs);
    place += heading->run_count * sizeof *runs;
    if (heading->text_length) memcpy(place, text, heading->text_length);
    return paragraph;
}

size_t paragraph_size(const Paragraph *paragraph) {
    return sizeof *paragraph + paragraph->link_count * sizeof(Link) +
           paragraph->run_count * sizeof(LetterRun) + paragraph->text_length;
}

int paragraph_ends_in_break(const Paragraph *paragraph) {
    return paragraph->text_length && paragraph_text(paragraph)[paragraph->text_length - 1] == LETTER_BREAK;
}

int document_replace(Document *document, size_t first, size_t removed, Paragraph **old,
                     size_t added, Paragraph *const *fresh) {
    const size_t behind = document->paragraph_count - first - removed;
    if (added > removed && !memory_grow((void **)&document->paragraphs, &document->paragraph_room,
                                        document->paragraph_count + added - removed, sizeof *document->paragraphs)) return 0;
    if (removed) memcpy(old, document->paragraphs + first, removed * sizeof *old);
    if (added != removed && behind)
        memmove(document->paragraphs + first + added, document->paragraphs + first + removed, behind * sizeof *old);
    if (added) memcpy(document->paragraphs + first, fresh, added * sizeof *fresh);
    document->paragraph_count += added;
    document->paragraph_count -= removed;
    return 1;
}

const uint8_t *format_bytes(const FormatTable *table, unsigned number, size_t *length) {
    const uint8_t *stored;
    if (number >= table->count) {
        *length = 0;
        return NULL;
    }
    stored = table->bytes + table->places[number];
    *length = stored[0];
    return stored + 1;
}

int format_number(FormatTable *table, const uint8_t *bytes, size_t length) {
    size_t number;
    if (length > 255) return -1;
    for (number = 0; number < table->count; ++number) {
        size_t stored_length;
        const uint8_t *stored = format_bytes(table, (unsigned)number, &stored_length);
        if (stored_length == length && memcmp(stored, bytes, length) == 0) return (int)number;
    }
    /* 65535 stays free: Paragraph.section holds a number plus one in 16 bits. */
    if (table->count >= 65535) return -1;
    if (!memory_grow((void **)&table->places, &table->places_room, table->count + 1, sizeof *table->places) ||
        !memory_grow((void **)&table->bytes, &table->bytes_room, table->bytes_used + length + 1, 1)) return -1;
    table->places[table->count] = (uint32_t)table->bytes_used;
    table->bytes[table->bytes_used] = (uint8_t)length;
    memcpy(table->bytes + table->bytes_used + 1, bytes, length);
    table->bytes_used += length + 1;
    return (int)table->count++;
}

/* All text in a document was written by put_letter(), so only a cut-off letter needs a check. */
uint32_t letter_at(const char *text, size_t length, size_t place, size_t *size) {
    const uint8_t first = (uint8_t)text[place];
    const size_t wanted = first < 0xC0 ? 1 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
    uint32_t letter;
    size_t part;
    *size = 1;
    if (wanted == 1 || wanted > length - place) return first;
    letter = first & (0x7Fu >> wanted); /* The first byte's own bits. */
    for (part = 1; part < wanted; ++part) letter = letter << 6 | ((uint8_t)text[place + part] & 0x3F);
    *size = wanted;
    return letter;
}

size_t put_letter(char *text, uint32_t letter) {
    const size_t size = letter < 0x80 ? 1 : letter < 0x800 ? 2 : letter < 0x10000 ? 3 : 4;
    size_t part;
    if (size == 1) {
        text[0] = (char)letter;
        return 1;
    }
    /* Six bits in each following byte, last byte first; the rest goes behind the size mark. */
    for (part = size - 1; part > 0; --part) {
        text[part] = (char)(0x80 | (letter & 0x3F));
        letter >>= 6;
    }
    text[0] = (char)((0xF00u >> size & 0xFF) | letter);
    return size;
}

/* Word 5.0 file format, 19 May 1989, appendix CHP: byte 1 holds bold and italic, byte 3 the rest. */
unsigned letter_look(const Document *document, unsigned letter_format) {
    size_t length;
    const uint8_t *bytes = format_bytes(&document->letter_formats, letter_format, &length);
    const unsigned weight = length > 1 ? bytes[1] : 0;
    const unsigned marks = length > 3 ? bytes[3] : 0;
    unsigned look = 0;
    if (weight & 0x01) look |= LOOK_BOLD;
    if (weight & 0x02) look |= LOOK_ITALIC;
    if (marks & 0x05) look |= LOOK_UNDERLINE; /* Single or double. */
    if (marks & 0x02) look |= LOOK_STRIKE;
    if (marks & 0x80) look |= LOOK_HIDDEN;
    if ((marks & 0x30) || (length > 5 && bytes[5])) look |= LOOK_CAPITALS_OR_RAISED;
    return look;
}
