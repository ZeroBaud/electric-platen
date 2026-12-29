/* Opens Word documents without loading their text or formatting pages. */
#include "word_file.h"
#include "word_parts.h"
#include "memory.h"
#include "store.h"
#include <string.h>
#include <stdlib.h>

static const char no_memory[] = "There isn't enough memory to open this document.";
static const char lost_sections[] = "The list of sections in the file is damaged.";
static const char unknown_parts[] = "The file has parts that Electric Platen doesn't know.";

/* A Word file while it is opened. */
typedef struct {
    Document *document;
    const char *problem;           /* Why it can't be opened, or NULL. */
    int file;
    uint32_t file_size, text_end;  /* The text ends at `text_end`; the formats follow. */
    uint8_t header[PAGE_SIZE];     /* The first page. */
    uint8_t bytes[2048];           /* For whatever is read just now. */
} Reader;

/* Copies a small table record; its view lasts until the next record is requested. */
static const uint8_t *read_bytes(Reader *reader, uint32_t place, size_t length) {
    if (length > sizeof reader->bytes || place > reader->file_size ||
        length > reader->file_size - place || !store_read(reader->file, place, reader->bytes, length)) return NULL;
    return reader->bytes;
}

/* Keeps the first reason why saving would lose information. */
static void note_loss(Reader *reader, const char *reason) {
    if (!reader->document->cannot_save) reader->document->cannot_save = reason;
}
/* ---- Sections ---- */

/* Reads one entry of the list of sections: where it ends (4 bytes, counted from the start of the
   text), 2 bytes without use, and where its format is (4 bytes). Returns 0 if it is damaged. */
static int read_section(Reader *reader, Reader *window, uint32_t entry_at, uint32_t formats_start, uint32_t list_start) {
    const uint8_t *bytes = read_bytes(window, entry_at, 10);
    const uint32_t text_length = reader->text_end - PAGE_SIZE;
    uint32_t end, format_place;
    size_t length;
    int number = 0;
    if (!bytes) return 0;
    end = number32(bytes);
    format_place = number32(bytes + 6);
    if (end > text_length || (end == 0 && text_length > 0)) return 0;
    if (reader->document->link_count && end <= reader->document->links[reader->document->link_count - 1].place) return 0;
    if (format_place != NO_SECTION_FORMAT) {
        if (format_place < formats_start || format_place >= list_start) return 0;
        bytes = read_bytes(window, format_place, 1);
        if (!bytes) return 0;
        length = bytes[0];
        if (length == 0 || length > list_start - format_place - 1) return 0;
        if (length + 1 > 2048 || !(bytes = read_bytes(window, format_place, length + 1))) return 0;
        number = format_number(SECTION_FORMATS, bytes + 1, length);
        if (number < 0) return 0;
    }
    /* A section inside the text must end right after a form feed. */
    if (end < text_length) {
        bytes = read_bytes(window, PAGE_SIZE + end - 1, 1);
        if (!bytes || bytes[0] != LETTER_BREAK) return 0;
    }
    {
        Link link = {0};
        link.place = end;
        link.kind = SECTION_END;
        link.value = (uint16_t)number;
        if (!document_add_link(reader->document, link)) {
            reader->problem = no_memory;
            return 0;
        }
    }
    return 1;
}

/* Reads the list of sections. Damage loses the whole list, never the text: part of a list would
   give sections the wrong format. The list closes with an entry just past the text. */
static void read_sections(Reader *reader) {
    Reader *window = reader;
    const uint32_t formats_start = number16(reader->header + HEADER_BOOKMARK_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t list_start = number16(reader->header + HEADER_SECTION_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t list_end = number16(reader->header + HEADER_AFTER_SECTIONS) * (uint32_t)PAGE_SIZE;
    const uint8_t *bytes;
    uint32_t count, entry;
    int sound;
    if (list_start == list_end) return;
    sound = formats_start >= reader->text_end && formats_start <= list_start &&
            list_start < list_end && list_end <= reader->file_size;
    bytes = sound ? read_bytes(window, list_start, 2) : NULL;
    count = bytes ? number16(bytes) : 0;
    /* The list fills its last page, but never has pages to spare. */
    sound = count >= 2 && (4 + count * 10ul + PAGE_SIZE - 1) / PAGE_SIZE == (list_end - list_start) / PAGE_SIZE;
    for (entry = 0; sound && entry + 1 < count; ++entry)
        sound = read_section(reader, window, list_start + 4 + entry * 10, formats_start, list_start);
    if (sound) {
        bytes = read_bytes(window, list_start + 4 + entry * 10, 10);
        sound = bytes && number32(bytes) == reader->text_end - PAGE_SIZE + 1 && number32(bytes + 6) == NO_SECTION_FORMAT;
    }
    if (!sound) {
        reader->document->link_count = 0;
        reader->document->section_ends = 0;
        note_loss(reader, lost_sections);
    }
}

/* Why this file can't be opened as a document, or NULL if it can. */
static const char *refusal(const Reader *reader) {
    const uint8_t *header = reader->header;
    const unsigned identity = number16(header + HEADER_IDENTITY);
    if (identity != WORD_IDENTITY && identity != WORD_IDENTITY_LINKED) return "This is not a Word for DOS document.";
    if (number16(header + HEADER_WRITE_PAGES)) return "This is a Windows Write file, not a Word document.";
    switch (number16(header + HEADER_FILE_TYPE)) {
        case 0: break;
        case 1: return "This is a glossary, not a document.";
        case 2: return "This is a style sheet, not a document.";
        case 3: return "This is a printer file, not a document.";
        default: return "This is a kind of Word file that can't be opened.";
    }
    if (header[HEADER_AUTOSAVE] & 2) return "This is an autosave file. Its text is stored in pieces and can't be opened.";
    if (reader->text_end < PAGE_SIZE || reader->text_end > reader->file_size) return "The file is damaged: its text is incomplete.";
    return NULL;
}

/* Reads the summary: title, author, dates and so on. It is kept as it is, if its places are sound. */
static void read_summary(Reader *reader) {
    const uint32_t start = number16(reader->header + HEADER_SUMMARY_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t end = number16(reader->header + HEADER_PAGE_COUNT) * (uint32_t)PAGE_SIZE;
    const uint32_t size = end - start;
    Document *document = reader->document;
    const uint8_t *bytes;
    unsigned value;
    if (start == end) return;
    if (start > end || end > reader->file_size || size > 2048 ||
        !(bytes = read_bytes(reader, start, size))) {
        note_loss(reader, "The summary in the file is damaged.");
        return;
    }
    for (value = 0; value < SUMMARY_VALUES; ++value) {
        const unsigned place = number16(bytes + value * 2);
        /* The last value, the length of the text, takes four bytes. */
        if (place < SUMMARY_HEADING || place + (value + 1 == SUMMARY_VALUES ? 4 : 0) > size) {
            note_loss(reader, "The summary in the file is damaged.");
            return;
        }
    }
    document->summary = memory_resize(NULL, size);
    if (!document->summary) {
        reader->problem = no_memory;
        return;
    }
    memcpy(document->summary, bytes, size);
    document->summary_size = size;
}

/* Keeps what the header page itself says, and looks for anything in it that we don't know. */
static void read_details(Reader *reader) {
    static const uint8_t no_pieces[8] = {0};
    Document *document = reader->document;
    const uint8_t *header = reader->header;
    const unsigned version = header[HEADER_VERSION];
    const unsigned code_page = number16(header + HEADER_CODE_PAGE);
    if (code_page == 0 || code_page == 850) document->code_page = (int)code_page;
    else if (code_page != 437) note_loss(reader, "The document's letters belong to an unknown code page.");
    memcpy(document->style_sheet, header + HEADER_STYLE_SHEET, sizeof document->style_sheet);
    if (document->style_sheet[sizeof document->style_sheet - 1]) note_loss(reader, unknown_parts);
    document->style_sheet[sizeof document->style_sheet - 1] = 0;
    memcpy(document->printer, header + HEADER_PRINTER, sizeof document->printer);
    memcpy(document->options, header + HEADER_OPTIONS, sizeof document->options);
    document->autosave_flags = header[HEADER_AUTOSAVE];
    if ((version != 0 && version != 3 && version != 4 && version != 7) || (header[HEADER_AUTOSAVE] & 0xFC) ||
        number16(header + HEADER_TOOL) != WORD_TOOL || memcmp(header + HEADER_PIECES, no_pieces, 8) != 0 ||
        number16(header + HEADER_AUTOSAVE_NAMES) ||
        number16(header + HEADER_AFTER_SECTIONS) != number16(header + HEADER_SUMMARY_PAGE)) note_loss(reader, unknown_parts);
}

static const char links_no_memory[] = "There wasn't enough memory for the footnotes and bookmarks.";
static const char lost_notes[] = "The table of footnotes in the file is damaged.";
static const char lost_bookmarks[] = "The table of bookmarks in the file is damaged.";

typedef struct {
    uint32_t letter;    /* Counted from the start of the text, as Word does. */
    uint32_t order;     /* The order in which they were found. */
    Link link;
} FoundLink;

typedef struct {
    Document *document;
    Reader *window;
    uint32_t text_length; /* In letters. */
    uint32_t place, limit; /* The next byte to read of the bookmark block, and its end. */
    FoundLink *links;
    size_t count, room;
    const char *problem;
} LinkReader;

/* Fail. */
static int fail(LinkReader *reader, const char *problem) {
    if (!reader->problem) reader->problem = problem;
    return 0;
}

/* Adds a link that was read, in the order in which they were found. */
static int add_link(LinkReader *reader, uint32_t letter, Link link) {
    FoundLink *found;
    if (reader->count == reader->room) {
        size_t room = reader->count + reader->count / 8 + 8;
        FoundLink *links;
        if (room > 60000u / sizeof *links) room = 60000u / sizeof *links;
        if (room <= reader->count) return fail(reader, links_no_memory);
        links = memory_resize(reader->links, room * sizeof *links);
        if (!links) return fail(reader, links_no_memory);
        reader->links = links;
        reader->room = room;
    }
    found = &reader->links[reader->count];
    found->letter = letter;
    found->order = (uint32_t)reader->count++;
    found->link = link;
    return 1;
}

/* Sorts links by their place, and those at one place as they were found. */
static int in_text_order(const void *first, const void *second) {
    const FoundLink *one = first, *other = second;
    if (one->letter != other->letter) return one->letter < other->letter ? -1 : 1;
    return one->order < other->order ? -1 : one->order > other->order;
}

/* Validates places without reading any unrelated text, then merges the sorted links. */
static int place_links(LinkReader *reader) {
    size_t found;
    for (found = 0; found < reader->count; ++found) {
        FoundLink *link = &reader->links[found];
        uint32_t place = link->letter;
        const uint8_t *bytes;
        if (place > reader->text_length + 1) return fail(reader, lost_bookmarks);
        if (place > reader->text_length) place = reader->text_length;
        if (place && place < reader->text_length) {
            bytes = read_bytes(reader->window, PAGE_SIZE + place - 1, 2);
            if (!bytes || (bytes[0] == LETTER_CR && bytes[1] == LETTER_LF)) return fail(reader, lost_bookmarks);
        }
        if (link->link.kind == NOTE_TEXT && place) {
            bytes = read_bytes(reader->window, PAGE_SIZE + place - 1, 1);
            if (!bytes || (bytes[0] != LETTER_LF && bytes[0] != LETTER_BREAK)) return fail(reader, lost_notes);
            if (bytes[0] == LETTER_LF) {
                bytes = place >= 2 ? read_bytes(reader->window, PAGE_SIZE + place - 2, 1) : NULL;
                if (!bytes || bytes[0] != LETTER_CR) return fail(reader, lost_notes);
            }
        }
        link->link.place = place;
    }
    if (reader->count > 1) qsort(reader->links, reader->count, sizeof *reader->links, in_text_order);
    for (found = 0; found < reader->count; ++found)
        if (!document_add_link(reader->document, reader->links[found].link)) return fail(reader, links_no_memory);
    reader->count = 0;
    return 1;
}

/* A table closes just past the text, before or after the last mark, which isn't stored. */
static int closes_text(const LinkReader *reader, uint32_t letter) {
    return letter == reader->text_length || letter == reader->text_length + 1;
}

/* ---- Footnotes ---- */

/* The table has the number of entries (twice), then for each footnote the place of its number in the
   text and the place where its own text begins. One more entry closes the table. */
static int read_notes(LinkReader *reader, uint32_t start, uint32_t end) {
    const uint8_t *bytes = read_bytes(reader->window, start, 12);
    const uint32_t count = bytes ? number16(bytes) : 0;
    const uint32_t first_text = bytes ? number32(bytes + 8) : 0;
    uint32_t entry, number_place, text_place, last_number = 0, last_text = 0;
    if (count < 2 || (4 + count * 8ul + PAGE_SIZE - 1) / PAGE_SIZE != (end - start) / PAGE_SIZE) return fail(reader, lost_notes);
    for (entry = 0; entry < count; ++entry) {
        Link link = {0};
        link.kind = NOTE_NUMBER;
        bytes = read_bytes(reader->window, start + 4 + entry * 8, 8);
        if (!bytes) return fail(reader, lost_notes);
        number_place = number32(bytes);
        text_place = number32(bytes + 4);
        if (entry && (number_place <= last_number || text_place <= last_text)) return fail(reader, lost_notes);
        last_number = number_place;
        last_text = text_place;
        if (entry + 1 == count) break;
        if (number_place >= first_text) return fail(reader, lost_notes);
        if (!add_link(reader, number_place, link)) return 0;
        link.kind = NOTE_TEXT;
        if (!add_link(reader, text_place, link)) return 0;
    }
    if (!closes_text(reader, last_number) || last_text != reader->text_length) return fail(reader, lost_notes);
    return place_links(reader);
}

/* ---- Bookmarks and sequences ---- */

/* A table in the bookmark block: how many entries, the size of an entry's value (4 or 0 bytes), the
   places in the text with one more to close them, then the values. */
typedef struct { uint32_t places, values, count; } Table;

/* The next `length` bytes of the block, or NULL if it has no more. */
static const uint8_t *next_bytes(LinkReader *reader, size_t length) {
    const uint8_t *bytes = length <= reader->limit - reader->place ? read_bytes(reader->window, reader->place, length) : NULL;
    if (bytes) reader->place += (uint32_t)length;
    return bytes;
}

/* The place that a table's entry points to. */
static uint32_t place_in(LinkReader *reader, const Table *table, uint32_t entry) {
    const uint8_t *bytes = read_bytes(reader->window, table->places + entry * 4, 4);
    return bytes ? number32(bytes) : 0xFFFFFFFFu; /* That fails when it is looked up. */
}

/* The two halves of an entry's value. */
static void value_in(LinkReader *reader, const Table *table, uint32_t entry, unsigned *first, unsigned *second) {
    const uint8_t *bytes = read_bytes(reader->window, table->values + entry * 4, 4);
    *first = bytes ? number16(bytes) : 0;
    *second = bytes ? number16(bytes + 2) : 0;
}

/* Checks a table and moves on to what follows it. */
static int find_table(LinkReader *reader, Table *table, unsigned value_size) {
    const uint8_t *bytes = next_bytes(reader, 4);
    uint32_t size, entry, last = 0;
    if (!bytes || number16(bytes + 2) != value_size) return fail(reader, lost_bookmarks);
    table->count = number16(bytes);
    table->places = reader->place;
    table->values = table->places + (table->count + 1) * 4;
    size = (table->count + 1) * 4 + table->count * value_size;
    if (size > reader->limit - reader->place) return fail(reader, lost_bookmarks);
    reader->place += size;
    for (entry = 0; entry < table->count; ++entry) {
        const uint32_t place = place_in(reader, table, entry);
        if (place < last) return fail(reader, lost_bookmarks);
        last = place;
    }
    return closes_text(reader, place_in(reader, table, table->count)) ? 1 : fail(reader, lost_bookmarks);
}

/* Reads the list of names into the document. `*numbers` gets the document's number for each. */
static int read_names(LinkReader *reader, uint16_t **numbers, unsigned *count) {
    const uint8_t *bytes = next_bytes(reader, 2);
    unsigned name;
    *count = bytes ? number16(bytes) : 0; /* One more than there are names. */
    if (!*count) return fail(reader, lost_bookmarks);
    if (*count > 60000u / sizeof **numbers) return fail(reader, links_no_memory);
    *numbers = memory_resize(NULL, *count * sizeof **numbers);
    if (!*numbers) return fail(reader, links_no_memory);
    (*numbers)[0] = 0;
    for (name = 1; name < *count; ++name) {
        size_t length;
        int number;
        bytes = next_bytes(reader, 1);
        if (!bytes) return fail(reader, lost_bookmarks);
        length = bytes[0];
        bytes = length ? next_bytes(reader, length) : bytes;
        if (!bytes) return fail(reader, lost_bookmarks);
        number = format_number(NAMES, bytes, length);
        if (number < 0) return fail(reader, links_no_memory);
        (*numbers)[name] = (uint16_t)number;
    }
    return 1;
}

/* Collects all links of the bookmark block, once its tables and names are known. */
static int collect_bookmarks(LinkReader *reader, const Table tables[4], const uint16_t *names, unsigned name_count) {
    enum { STARTS, ENDS, SEQUENCES, REFERENCES };
    unsigned table, name, other;
    uint32_t entry;
    for (table = STARTS; table <= REFERENCES; ++table) {
        if (table == ENDS) continue; /* The starts lead to them. */
        for (entry = 0; entry < tables[table].count; ++entry) {
            Link link = {0};
            link.kind = BOOKMARK_START;
            value_in(reader, &tables[table], entry, &name, &other);
            if (!name || name >= name_count) return fail(reader, lost_bookmarks);
            link.name = names[name];
            if (table == SEQUENCES) {
                link.kind = SEQUENCE_MARK;
                link.value = (uint16_t)(other & 0x1FFF);
                link.action = (uint8_t)(other >> 13);
                if (link.action > 2) return fail(reader, lost_bookmarks);
            } else if (table == REFERENCES) {
                if (!other || other >= name_count) return fail(reader, lost_bookmarks);
                link.kind = SEQUENCE_REFERENCE;
                link.value = names[other];
            }
            if (!add_link(reader, place_in(reader, &tables[table], entry), link)) return 0;
            if (table != STARTS) continue;
            if (other >= tables[ENDS].count) return fail(reader, lost_bookmarks);
            link.kind = BOOKMARK_END;
            if (!add_link(reader, place_in(reader, &tables[ENDS], other), link)) return 0;
        }
    }
    return 1;
}

/* The block starts with flags for the tables that follow: 1 bookmarks (starts, then ends),
   2 sequences, 4 references to sequences, 8 names. */
static int read_bookmarks(LinkReader *reader) {
    Table tables[4] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
    const uint8_t *bytes = next_bytes(reader, 2);
    const unsigned flags = bytes ? number16(bytes) : 0;
    uint16_t *names = NULL;
    unsigned name_count = 0;
    int sound = bytes && !(flags & ~15u);
    if (sound && (flags & 1)) sound = find_table(reader, &tables[0], 4) && find_table(reader, &tables[1], 0);
    if (sound && (flags & 2)) sound = find_table(reader, &tables[2], 4);
    if (sound && (flags & 4)) sound = find_table(reader, &tables[3], 4);
    if (sound && (flags & 8)) sound = read_names(reader, &names, &name_count);
    /* Each end belongs to one start, and only padding may follow the names. */
    sound = sound && tables[0].count == tables[1].count && reader->limit - reader->place < PAGE_SIZE &&
            collect_bookmarks(reader, tables, names, name_count) && place_links(reader);
    memory_free(names);
    return sound || fail(reader, lost_bookmarks);
}

/* Reads all tables that point into the text. Returns what was damaged, or NULL. */
static const char *word_read_links(Document *document, Reader *window, const uint8_t *header, uint32_t file_size) {
    const uint32_t notes = number16(header + HEADER_NOTE_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t bookmarks = number16(header + HEADER_BOOKMARK_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t bookmarks_end = number16(header + HEADER_BOOKMARKS_END) * (uint32_t)PAGE_SIZE;
    LinkReader reader = {0};
    reader.document = document;
    reader.window = window;
    reader.text_length = number32(header + HEADER_TEXT_END) - PAGE_SIZE;
    if (notes != bookmarks) {
        if (notes > bookmarks || bookmarks > file_size) fail(&reader, lost_notes);
        else read_notes(&reader, notes, bookmarks);
        reader.count = 0; /* Whatever a damaged table left. */
    }
    if (bookmarks_end && bookmarks != bookmarks_end) {
        reader.place = bookmarks;
        reader.limit = bookmarks_end;
        if (bookmarks > bookmarks_end || bookmarks_end > file_size) fail(&reader, lost_bookmarks);
        else read_bookmarks(&reader);
    }
    memory_free(reader.links);
    store_failed(); /* Unreadable tables don't make the rest unreadable. */
    return reader.problem;
}

/* Reads a format while retaining the range outputs required by stored_format. */
static unsigned file_format(int file, int table, uint32_t place) {
    uint32_t from, until;
    return stored_format(file, table, place, &from, &until);
}

/* Finds the section that ends with the main text, or behind which only an empty paragraph stands. Returns the
   number of its link, or the number of links if there is none. */
static size_t find_closing_section(const Document *document, int has_notes) {
    const uint32_t wanted = document->main_end - (has_notes ? 2 : 0);
    size_t number, found = document->link_count;
    for (number = 0; number < document->link_count; ++number)
        if (document->links[number].kind == SECTION_END && document->links[number].place == wanted) found = number;
    if (found == document->link_count) return found;
    /* An empty paragraph with links of its own must stay. */
    for (number = 0; number < document->link_count; ++number)
        if (number != found && document->links[number].place >= wanted && document->links[number].kind != NOTE_TEXT &&
            (document->links[number].place < document->main_end || !has_notes)) return document->link_count;
    return found;
}

/* Takes the break that closes the last section out of the text. With footnotes behind it, the empty paragraph's
   mark stays, and becomes the mark of the paragraph that the break ended. Returns 0 without room. */
static int take_closing_break(Reader *reader) {
    static const uint8_t mark_bytes[] = {LETTER_CR, LETTER_LF};
    Document *document = reader->document;
    const int has_notes = document_has_notes(document), file = reader->file;
    const size_t section = find_closing_section(document, has_notes);
    const uint32_t end = document->main_end, start = end - (has_notes ? 3 : 1);
    uint8_t bytes[3];
    unsigned letters, paragraphs;
    Piece mark = {0};
    size_t number;
    if (section == document->link_count) return 1;
    if (end < (has_notes ? 3u : 1u) || !store_read(file, PAGE_SIZE + start, bytes, (size_t)(end - start)) || bytes[0] != LETTER_BREAK ||
        (has_notes && (bytes[1] != LETTER_CR || bytes[2] != LETTER_LF))) {
        store_failed();
        if (has_notes) return 1;
        /* A section that ends with the text but has no break gets one when it is saved. */
    } else {
        letters = file_format(file, LETTER_FORMATS, PAGE_SIZE + start);
        paragraphs = file_format(file, PARAGRAPH_FORMATS, PAGE_SIZE + start);
        document->closing_paragraph_format = document->last_paragraph_format;
        if (has_notes) {
            document->closing_mark_format = (uint16_t)file_format(file, LETTER_FORMATS, PAGE_SIZE + start + 1);
            document->closing_paragraph_format = (uint16_t)file_format(file, PARAGRAPH_FORMATS, PAGE_SIZE + start + 2);
            mark.source = SCRATCH;
            mark.place = store_add(mark_bytes, sizeof mark_bytes);
            mark.length = sizeof mark_bytes;
            mark.letters = (uint16_t)letters;
            mark.paragraphs = (uint16_t)paragraphs;
            if (mark.place == NO_ROOM) return 0;
        } else {
            document->last_mark_format = (uint16_t)letters;
            document->last_paragraph_format = (uint16_t)paragraphs;
        }
        if (!pieces_replace(document, start, end, &mark, has_notes ? 1 : 0)) return 0;
        for (number = 0; number < document->link_count; ++number) if (document->links[number].place >= end) --document->links[number].place;
        --document->main_end;
    }
    document->final_section = (uint16_t)(document->links[section].value + 1);
    memmove(document->links + section, document->links + section + 1, (document->link_count - section - 1) * sizeof *document->links);
    --document->link_count;
    --document->section_ends; /* That one ended the last section. */
    return 1;
}

/* The mark that closes the last footnote starts no new paragraph, so it isn't kept in the text. */
static int take_last_mark(Reader *reader) {
    static const char lost_bookmarks_at_end[] = "The table of bookmarks in the file is damaged.";
    Document *document = reader->document;
    uint8_t bytes[2];
    size_t number;
    if (!document_has_notes(document) || reader->text_end < PAGE_SIZE + 2) return 1;
    if (!store_read(reader->file, reader->text_end - 2, bytes, 2) || bytes[0] != LETTER_CR || bytes[1] != LETTER_LF) return 1;
    document->last_mark_format = (uint16_t)file_format(reader->file, LETTER_FORMATS, reader->text_end - 2);
    document->last_paragraph_format = (uint16_t)file_format(reader->file, PARAGRAPH_FORMATS, reader->text_end - 1);
    if (!pieces_replace(document, document->length - 2, document->length, NULL, 0)) return 0;
    for (number = 0; number < document->link_count; ++number)
        if (document->links[number].place > document->length) {
            document->links[number].place = document->length;
            note_loss(reader, lost_bookmarks_at_end);
        }
    return 1;
}

/* Notes where the footnotes begin. */
static void find_main_end(Document *document) {
    size_t number;
    document->main_end = document->length;
    for (number = document->link_count; number; --number)
        if (document->links[number - 1].kind == NOTE_TEXT) document->main_end = document->links[number - 1].place;
}

/* Opens the header and small metadata tables, leaving the text in its source file. */
int word_open(Document *document, const char *path, const char **problem) {
    Reader *reader;
    FormatPlaces places;
    Piece piece = {0};
    int file, done = 0;
    *problem = no_memory;
    if (!document_begin(document)) return 0;
    reader = memory_resize(NULL, sizeof *reader);
    if (!reader) { document_free(document); return 0; }
    memset(reader, 0, sizeof *reader);
    reader->document = document;
    file = store_open_file(path, &reader->file_size);
    reader->file = file;
    if (file < 0) reader->problem = "The file couldn't be opened.";
    else if (reader->file_size < PAGE_SIZE || !store_read(file, 0, reader->header, PAGE_SIZE))
        reader->problem = "This is not a Word for DOS document.";
    else {
        reader->text_end = number32(reader->header + HEADER_TEXT_END);
        reader->problem = refusal(reader);
        if (!reader->problem) {
            places.text_end = reader->text_end;
            places.first_page[0] = (reader->text_end + PAGE_SIZE - 1) / PAGE_SIZE;
            places.after_pages[0] = places.first_page[1] = number16(reader->header + HEADER_PARAGRAPH_PAGE);
            places.after_pages[1] = number16(reader->header + HEADER_NOTE_PAGE);
            format_places_set(file, &places);
            read_details(reader);
            read_sections(reader);
            read_summary(reader);
            if (!reader->problem) {
                piece.source = (uint16_t)file;
                piece.place = PAGE_SIZE;
                piece.length = reader->text_end - PAGE_SIZE;
                if (piece.length && !pieces_replace(document, 0, 0, &piece, 1)) reader->problem = no_memory;
                else {
                    const char *lost = word_read_links(document, reader, reader->header, reader->file_size);
                    if (lost) note_loss(reader, lost);
                    document->last_paragraph_format = (uint16_t)file_format(file, PARAGRAPH_FORMATS, reader->text_end);
                    find_main_end(document);
                    if (!take_closing_break(reader) || !take_last_mark(reader)) reader->problem = no_memory;
                }
            }
            done = !reader->problem;
        }
    }
    if (file >= 0) store_release_file(file);
    if (!done) { *problem = reader->problem; document_free(document); }
    else *problem = NULL;
    memory_free(reader);
    return done;
}
