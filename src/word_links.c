/* Reads the tables of a Word file that point into its text: footnotes, bookmarks and sequences. */
#include "word_parts.h"
#include "memory.h"

#include <stdlib.h>

static const char no_memory[] = "There wasn't enough memory for the footnotes and bookmarks.";
static const char lost_notes[] = "The table of footnotes in the file is damaged.";
static const char lost_bookmarks[] = "The table of bookmarks in the file is damaged.";

typedef struct {
    uint32_t letter;    /* Counted from the start of the text, as Word does. */
    uint32_t order;     /* The order in which they were found. */
    size_t paragraph;   /* Known once the place is looked up. */
    Link link;
} FoundLink;

typedef struct {
    Document *document;
    Window *window;
    uint32_t text_length; /* In letters. */
    uint32_t place, limit; /* The next byte to read of the bookmark block, and its end. */
    FoundLink *links;
    size_t count, room;
    const char *problem;
} LinkReader;

static int fail(LinkReader *reader, const char *problem) {
    if (!reader->problem) reader->problem = problem;
    return 0;
}

static int add_link(LinkReader *reader, uint32_t letter, Link link) {
    FoundLink *found;
    if (!memory_grow((void **)&reader->links, &reader->room, reader->count + 1, sizeof *reader->links))
        return fail(reader, no_memory);
    found = &reader->links[reader->count];
    found->letter = letter;
    found->order = (uint32_t)reader->count++;
    found->link = link;
    return 1;
}

static int in_text_order(const void *first, const void *second) {
    const FoundLink *one = first, *other = second;
    if (one->letter != other->letter) return one->letter < other->letter ? -1 : 1;
    return one->order < other->order ? -1 : one->order > other->order;
}

/* ---- From places in the file's text to places in paragraphs ---- */

/* Finds paragraph and place of every link. Fails if one points between the CR and the LF of a mark. */
static int look_up_places(LinkReader *reader) {
    const Document *document = reader->document;
    size_t number = 0, found;
    uint32_t start = 0, letters = 0; /* Of the present paragraph. */
    int counted = 0;
    for (found = 0; found < reader->count; ++found) {
        FoundLink *link = &reader->links[found];
        const uint32_t letter = link->letter < reader->text_length ? link->letter : reader->text_length;
        const char *text;
        uint32_t offset;
        size_t place;
        if (link->letter > reader->text_length + 1) return fail(reader, lost_bookmarks);
        for (;;) {
            const Paragraph *paragraph = document->paragraphs[number];
            uint32_t next;
            if (!counted) letters = letters_in(paragraph_text(paragraph), paragraph->text_length);
            counted = 1;
            next = start + letters + (paragraph_ends_in_break(paragraph) ? 0 : 2);
            if (number + 1 == document->paragraph_count || letter < next) break;
            start = next;
            counted = 0;
            ++number;
        }
        offset = letter - start;
        if (offset > letters) return fail(reader, lost_bookmarks);
        if (link->link.kind == NOTE_TEXT && offset) return fail(reader, lost_notes);
        text = paragraph_text(document->paragraphs[number]);
        for (place = 0; offset; --offset) {
            size_t size;
            letter_at(text, document->paragraphs[number]->text_length, place, &size);
            place += size;
        }
        link->paragraph = number;
        link->link.place = (uint32_t)place;
    }
    return 1;
}

/* Gives one paragraph `added` more links. Both lists are in order of place, and so is the result. */
static int add_to_paragraph(LinkReader *reader, size_t number, const FoundLink *found, size_t added) {
    Paragraph *old = reader->document->paragraphs[number], *fresh;
    const Link *old_links = paragraph_links(old);
    Paragraph heading = *old;
    Link *links;
    size_t from_old = 0, from_new = 0, count = 0;
    if (old->link_count + added > 65535) return fail(reader, no_memory);
    links = memory_resize(NULL, (old->link_count + added) * sizeof *links);
    if (!links) return fail(reader, no_memory);
    while (from_old < old->link_count || from_new < added) {
        if (from_new == added || (from_old < old->link_count && old_links[from_old].place <= found[from_new].link.place))
            links[count++] = old_links[from_old++];
        else links[count++] = found[from_new++].link;
    }
    heading.link_count = (uint16_t)count;
    fresh = paragraph_new(&heading, links, paragraph_runs(old), paragraph_text(old));
    memory_free(links);
    if (!fresh) return fail(reader, no_memory);
    reader->document->paragraphs[number] = fresh;
    memory_free(old);
    return 1;
}

/* Puts all links found so far into the document and starts an empty list. */
static int place_links(LinkReader *reader) {
    size_t first = 0, last;
    if (reader->count > 1) qsort(reader->links, reader->count, sizeof *reader->links, in_text_order);
    if (!look_up_places(reader)) return 0;
    for (; first < reader->count; first = last) {
        for (last = first + 1; last < reader->count && reader->links[last].paragraph == reader->links[first].paragraph;) ++last;
        if (!add_to_paragraph(reader, reader->links[first].paragraph, reader->links + first, last - first)) return 0;
    }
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
    const uint8_t *bytes = window_bytes(reader->window, start, 12);
    const uint32_t count = bytes ? number16(bytes) : 0;
    const uint32_t first_text = bytes ? number32(bytes + 8) : 0;
    uint32_t entry, number_place, text_place, last_number = 0, last_text = 0;
    if (count < 2 || (4 + count * 8 + PAGE_SIZE - 1) / PAGE_SIZE != (end - start) / PAGE_SIZE) return fail(reader, lost_notes);
    for (entry = 0; entry < count; ++entry) {
        Link link = {0, NOTE_NUMBER, 0, 0, 0};
        bytes = window_bytes(reader->window, start + 4 + entry * 8, 8);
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
    const uint8_t *bytes = length <= reader->limit - reader->place ? window_bytes(reader->window, reader->place, length) : NULL;
    if (bytes) reader->place += (uint32_t)length;
    return bytes;
}

static uint32_t place_in(LinkReader *reader, const Table *table, uint32_t entry) {
    const uint8_t *bytes = window_bytes(reader->window, table->places + entry * 4, 4);
    return bytes ? number32(bytes) : 0xFFFFFFFFu; /* That fails when it is looked up. */
}

/* The two halves of an entry's value. */
static void value_in(LinkReader *reader, const Table *table, uint32_t entry, unsigned *first, unsigned *second) {
    const uint8_t *bytes = window_bytes(reader->window, table->values + entry * 4, 4);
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
    *numbers = memory_resize(NULL, *count * sizeof **numbers);
    if (!*numbers) return fail(reader, no_memory);
    (*numbers)[0] = 0;
    for (name = 1; name < *count; ++name) {
        size_t length;
        int number;
        bytes = next_bytes(reader, 1);
        if (!bytes) return fail(reader, lost_bookmarks);
        length = bytes[0];
        bytes = length ? next_bytes(reader, length) : bytes;
        if (!bytes) return fail(reader, lost_bookmarks);
        number = format_number(&reader->document->names, bytes, length);
        if (number < 0) return fail(reader, no_memory);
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
            Link link = {0, BOOKMARK_START, 0, 0, 0};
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

const char *word_read_links(Document *document, Window *window, const uint8_t *header, uint32_t file_size) {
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
    window->failed = 0; /* Unreadable tables don't make the rest unreadable. */
    return reader.problem;
}
