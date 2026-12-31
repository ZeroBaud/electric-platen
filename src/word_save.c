/* Writes a Word for DOS file, or a plain text, from what is in the document, never from the file that was opened.
 * It goes out in small pieces, so saving needs only a few KB of memory.
 * Facts and sources: docs/reference/word-doc-format/README.md */
#include "word_file.h"
#include "word_parts.h"
#include "codepage.h"
#include "utf8.h"
#include "store.h"
#include "memory.h"
#include "files.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __WATCOMC__
#define fsync(file) 0 /* DOS writes everything when the file is closed; not every DOS can do it sooner. */
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { PADDING = 0xDC, WRITTEN_VERSION = 7, HEIGHT_SIZE = 6, RUN_SIZE = 6, RUNS_START = 4, RUN_COUNT_PLACE = 127,
       MOST_RUNS = (RUN_COUNT_PLACE - RUNS_START) / RUN_SIZE, LONGEST_FILE = 65535 };

static const char no_memory[] = "There isn't enough memory to save the document.";
static const char cannot_write[] = "The file couldn't be written. The disk may be full or protected.";

/* A page with formats being filled: runs from the top, formats from the bottom. */
typedef struct {
    uint8_t bytes[PAGE_SIZE];
    unsigned run_count, formats_start;
    unsigned height_size;           /* Room kept per run for the height of a paragraph. */
    uint32_t text_start;            /* Place in the file of the first text the page is about. */
    uint16_t stored[MOST_RUNS];     /* The number of each format on the page, */
    uint8_t stored_at[MOST_RUNS];   /* and where it is. */
    unsigned stored_count;
    int any_page;                   /* 1 once a page of this table is written. */
} FormatPage;

typedef struct {
    const Document *document;
    const char *problem;   /* The first thing that went wrong, or NULL. */
    int file;
    uint32_t written;      /* The size of the file so far, with what is still in `bytes`. */
    size_t waiting;        /* How much of `bytes` isn't on disk yet. */
    uint32_t text_length;  /* In letters. */
    FormatPage page;
    uint8_t header[PAGE_SIZE];
    uint8_t bytes[2048];
} Writer;

/* ---- Bytes ---- */

/* Notes the first thing that goes wrong. */
static void fail(Writer *writer, const char *problem) {
    if (!writer->problem) writer->problem = problem;
}

/* Writes bytes to the disk at once. */
static void write_all(Writer *writer, const uint8_t *bytes, size_t length) {
    while (length && !writer->problem) {
        const long done = (long)write(writer->file, bytes, length);
        if (done <= 0) {
            fail(writer, cannot_write); /* On DOS a full disk writes nothing and gives no error. */
            return;
        }
        bytes += done;
        length -= (size_t)done;
    }
}

/* Flush. */
static void flush(Writer *writer) {
    write_all(writer, writer->bytes, writer->waiting);
    writer->waiting = 0;
}

/* Adds a byte to those waiting to be written. */
static void write_byte(Writer *writer, unsigned byte) {
    if (writer->waiting == sizeof writer->bytes) flush(writer);
    writer->bytes[writer->waiting++] = (uint8_t)byte;
    ++writer->written;
}

/* Copies output in blocks rather than making a call for every byte. */
static void write_bytes(Writer *writer, const uint8_t *bytes, size_t length) {
    while (length && !writer->problem) {
        size_t count = sizeof writer->bytes - writer->waiting;
        if (!count) { flush(writer); continue; }
        if (count > length) count = length;
        memcpy(writer->bytes + writer->waiting, bytes, count);
        writer->waiting += count;
        writer->written += (uint32_t)count;
        bytes += count;
        length -= count;
    }
}

/* Write16. */
static void write16(Writer *writer, unsigned value) {
    write_byte(writer, value & 0xFF);
    write_byte(writer, value >> 8 & 0xFF);
}

/* Write32. */
static void write32(Writer *writer, uint32_t value) {
    write16(writer, (unsigned)(value & 0xFFFF));
    write16(writer, (unsigned)(value >> 16));
}

/* Fills the rest of a page, as every part of the file starts on a new one. */
static void fill_page(Writer *writer) {
    while (writer->written % PAGE_SIZE) write_byte(writer, PADDING);
}

/* Notes in the header at which page the next part of the file starts. */
static void note_page(Writer *writer, unsigned header_place) {
    if (writer->written / PAGE_SIZE > LONGEST_FILE) fail(writer, "The document is too long for a Word file.");
    put16(writer->header + header_place, (unsigned)(writer->written / PAGE_SIZE));
}

/* ---- Going through the text ---- */

/* What stands behind a paragraph's own text in the file. */
typedef enum {
    END_NOTHING,          /* A break already ended it. */
    END_MARK,             /* CR LF */
    END_UNSTORED,         /* The document's last mark isn't in the file. */
    END_SECTION,          /* The break of the last section, at the very end. */
    END_SECTION_AND_MARK  /* The same with footnotes behind it: an empty paragraph stands between. */
} Ending;

/* One paragraph at a time, with separate source and output places. */
typedef struct {
    TextReader reader;
    uint32_t next, source, end; /* In the document: the next paragraph, where this one starts, and the end of its letters. */
    uint32_t start, letters;    /* In the file: where it starts, and how many letters it has. */
    unsigned paragraph_format;
    int begun, finished;        /* 1 after the first paragraph was found, and after the last. */
    int main_done;              /* 1 once the main text has ended; footnotes follow it. */
    int has_notes;
    Ending ending;
} Walk;

/* How many bytes of an ending are stored. */
static uint32_t ending_length(Ending ending) {
    static const uint8_t lengths[] = {0, 2, 0, 1, 3};
    return lengths[ending];
}

/* The output place just behind this paragraph. */
static uint32_t behind(const Walk *walk) { return walk->start + walk->letters + ending_length(walk->ending); }

/* Goes to the next paragraph; returns 0 when there are no more. Starts with a Walk of zeros. */
static int walk_on(const Writer *writer, Walk *walk) {
    const Document *document = writer->document;
    uint32_t end;
    int has_mark, is_break;
    if (walk->finished) return 0;
    if (walk->begun) walk->start = behind(walk);
    else {
        reader_begin(&walk->reader, document, 0);
        walk->has_notes = document_has_notes(document);
        walk->begun = 1;
    }
    walk->source = walk->next;
    end = paragraph_end(&walk->reader, walk->source);
    walk->next = paragraph_next(&walk->reader, walk->source);
    has_mark = walk->next > end;
    is_break = walk->next == end + 1;
    walk->end = is_break ? walk->next : end; /* A break counts as a letter. */
    walk->letters = walk->end - walk->source;
    walk->paragraph_format = has_mark ? paragraph_format_at(&walk->reader, walk->next - 1, NULL) : document->last_paragraph_format;
    walk->finished = !has_mark;
    walk->ending = is_break ? END_NOTHING : has_mark || walk->has_notes ? END_MARK : END_UNSTORED;
    if (document->final_section && !walk->main_done && (walk->has_notes ? walk->next == document->main_end && !walk->finished : walk->finished)) {
        walk->ending = walk->has_notes ? END_SECTION_AND_MARK : END_SECTION;
        walk->main_done = 1;
    }
    return 1;
}

/* Writes the text between two places as it is. */
static void write_stretch(Writer *writer, TextReader *reader, uint32_t place, uint32_t end) {
    uint8_t bytes[256];
    while (place < end && !writer->problem) {
        const size_t wanted = end - place < sizeof bytes ? (size_t)(end - place) : sizeof bytes;
        const size_t count = text_copy(reader, place, bytes, wanted);
        if (!count) fail(writer, cannot_write);
        write_bytes(writer, bytes, count);
        place += (uint32_t)count;
    }
}

/* Writes all text, with the closing break of the last section and the mark of the last footnote, which aren't in it. */
static void write_text(Writer *writer) {
    const Document *document = writer->document;
    const int has_notes = document_has_notes(document);
    uint32_t place = 0;
    TextReader reader;
    reader_begin(&reader, document, 0);
    if (has_notes && document->final_section) {
        place = document->main_end - 2;
        write_stretch(writer, &reader, 0, place);
        write_byte(writer, LETTER_BREAK);
    }
    write_stretch(writer, &reader, place, document->length);
    if (has_notes) {
        write_byte(writer, LETTER_CR);
        write_byte(writer, LETTER_LF);
    } else if (document->final_section) write_byte(writer, LETTER_BREAK);
    writer->text_length = writer->written - PAGE_SIZE;
    fill_page(writer);
}

/* ---- Format tables. How a page looks is told at next_run() in word_read.c. ---- */

/* Empties the page for the formats that follow. */
static void begin_page(FormatPage *page) {
    memset(page->bytes, PADDING, sizeof page->bytes);
    put32(page->bytes, page->text_start);
    page->run_count = page->stored_count = 0;
    page->formats_start = RUN_COUNT_PLACE;
}

/* Starts a table of formats. */
static void begin_formats(Writer *writer, unsigned height_size) {
    writer->page.height_size = height_size;
    writer->page.text_start = PAGE_SIZE;
    writer->page.any_page = 0;
    begin_page(&writer->page);
}

/* Writes a full page and starts the next. */
static void end_page(Writer *writer) {
    FormatPage *page = &writer->page;
    /* Heights of zero mean that they haven't been worked out. */
    memset(page->bytes + RUNS_START + page->run_count * RUN_SIZE, 0, page->run_count * page->height_size);
    page->bytes[RUN_COUNT_PLACE] = (uint8_t)page->run_count;
    write_bytes(writer, page->bytes, PAGE_SIZE);
    page->any_page = 1;
    begin_page(page);
}

/* Puts a format at the bottom of the page; its length stands before it. */
static void store_format(FormatPage *page, unsigned number, const uint8_t *bytes, size_t length, size_t size) {
    /* What Word writes for a paragraph that isn't positioned: left, in line, one column wide. */
    static const uint8_t standard_position[] = {0xB0, 0xFF, 0xBA, 0xFF, 0xA6, 0xFF};
    uint8_t *place;
    page->formats_start -= (unsigned)size + 1;
    place = page->bytes + page->formats_start;
    place[0] = (uint8_t)(size == POSITIONED_SIZE ? POSITIONED_LENGTH : size);
    memcpy(place + 1, bytes, length);
    if (size > length) memcpy(place + 1 + length, standard_position + (length - POSITIONED_LENGTH), size - length);
    page->stored[page->stored_count] = (uint16_t)number;
    page->stored_at[page->stored_count++] = (uint8_t)page->formats_start;
}

/* Adds a run that ends at `run_end`, a place in the file. */
static void add_run(Writer *writer, int table, uint32_t run_end, unsigned number) {
    FormatPage *page = &writer->page;
    size_t length;
    const uint8_t *bytes = format_bytes(table, number, &length);
    /* Without all 108 bytes Word would take whatever follows for a position. */
    const size_t size = length >= POSITIONED_LENGTH && length < POSITIONED_SIZE ? POSITIONED_SIZE : length;
    unsigned stored, room, format_place = 0xFFFF;
    for (;;) {
        for (stored = 0; stored < page->stored_count && page->stored[stored] != number; ++stored) {}
        room = page->formats_start - RUNS_START - page->run_count * (RUN_SIZE + page->height_size);
        if (room >= RUN_SIZE + page->height_size + (length && stored == page->stored_count ? size + 1 : 0)) break;
        if (!page->run_count) {
            fail(writer, "The document has formatting that Word files can't hold.");
            return;
        }
        end_page(writer);
    }
    if (length) {
        if (stored == page->stored_count) store_format(page, number, bytes, length, size);
        format_place = page->stored_at[stored] - 4u; /* Word counts from the first run. */
    }
    put32(page->bytes + RUNS_START + page->run_count * RUN_SIZE, run_end);
    put16(page->bytes + RUNS_START + page->run_count * RUN_SIZE + 4, format_place);
    ++page->run_count;
    page->text_start = run_end;
}

/* Writes the last page of a table; there is always at least one. */
static void end_formats(Writer *writer) {
    if (writer->page.run_count || !writer->page.any_page) end_page(writer);
}

/* Letters with one format that may go on in the next paragraph. */
typedef struct { uint32_t end; unsigned format; } OpenRun;

/* Adds letters to the open run, or writes it out and starts a new one if they look different. */
static void extend_run(Writer *writer, OpenRun *run, uint32_t letters, unsigned format) {
    if (!letters) return;
    if (format != run->format && run->end > PAGE_SIZE) add_run(writer, LETTER_FORMATS, run->end, run->format);
    run->format = format;
    run->end += letters;
}

/* Adds the letters between two places to the runs. */
static void extend_runs(Writer *writer, OpenRun *open, TextReader *reader, uint32_t place, uint32_t end) {
    while (place < end && !writer->problem) {
        uint32_t until;
        const unsigned format = letter_format_at(reader, place, &until);
        if (until > end) until = end;
        if (until <= place) fail(writer, cannot_write);
        else extend_run(writer, open, until - place, format);
        place = until;
    }
}

/* Writes the pages that say which letters have which format. The text itself isn't needed for that. */
static void write_letter_formats(Writer *writer) {
    const Document *document = writer->document;
    const int has_notes = document_has_notes(document);
    TextReader reader;
    OpenRun open = {PAGE_SIZE, 0};
    begin_formats(writer, 0);
    reader_begin(&reader, document, 0);
    if (has_notes && document->final_section) {
        /* The closing break takes the format of the mark that stands there, and the mark behind it has its own. */
        extend_runs(writer, &open, &reader, 0, document->main_end - 2);
        extend_run(writer, &open, 1, letter_format_at(&reader, document->main_end - 2, NULL));
        extend_run(writer, &open, 2, document->closing_mark_format);
        extend_runs(writer, &open, &reader, document->main_end, document->length);
    } else extend_runs(writer, &open, &reader, 0, document->length);
    if (has_notes) extend_run(writer, &open, 2, document->last_mark_format);
    else if (document->final_section) extend_run(writer, &open, 1, document->last_mark_format);
    if (open.end > PAGE_SIZE) add_run(writer, LETTER_FORMATS, open.end, open.format);
    end_formats(writer);
}

/* The same for paragraphs. */
static void write_paragraph_formats(Writer *writer) {
    const Document *document = writer->document;
    const int formats = PARAGRAPH_FORMATS;
    Walk walk = {0};
    unsigned last_format = 0;
    begin_formats(writer, HEIGHT_SIZE);
    while (!writer->problem && walk_on(writer, &walk)) {
        const uint32_t end = PAGE_SIZE + behind(&walk);
        last_format = walk.paragraph_format;
        if (walk.ending == END_SECTION_AND_MARK) {
            add_run(writer, formats, end - 2, last_format);
            add_run(writer, formats, end, document->closing_paragraph_format);
        } else if (walk.ending != END_UNSTORED) add_run(writer, formats, end, last_format);
        if (walk.ending == END_SECTION) last_format = document->closing_paragraph_format;
    }
    /* The last mark has a format, though it isn't stored itself. */
    add_run(writer, formats, PAGE_SIZE + writer->text_length + 1, last_format);
    end_formats(writer);
}

/* ---- Footnotes, bookmarks and sequences. How the tables look is told in word_links.c. ---- */

/* The document's links, for writing the tables of footnotes, bookmarks and sequences. */
typedef struct {
    const Link *links;
    size_t count;
    size_t kinds[SEQUENCE_REFERENCE + 1]; /* How many there are of each kind. */
    uint16_t *names;                      /* The different names in them. */
    unsigned name_count;
    const Document *document;
} LinkList;

/* Describes the links already stored in order in the document. */
static void collect_links(Writer *writer, LinkList *list) {
    const Document *document = writer->document;
    size_t number;
    list->links = document->links;
    list->count = document->link_count;
    list->document = document;
    for (number = 0; number < list->count; ++number)
        if (list->links[number].kind <= SEQUENCE_REFERENCE) ++list->kinds[list->links[number].kind];
    if (list->count > 15000) { fail(writer, no_memory); return; }
    if (list->count) {
        list->names = memory_resize(NULL, list->count * 4);
        if (!list->names) fail(writer, no_memory);
    }
}

/* A place in the saved text, which has the closing break of the last section before the footnotes. */
static uint32_t saved_place(const LinkList *list, uint32_t place) {
    return place + (list->document->final_section && list->kinds[NOTE_TEXT] && place >= list->document->main_end ? 1 : 0);
}

/* The n-th link of a kind from `*from` on; moves `*from` behind it. */
static const Link *next_of_kind(const LinkList *list, unsigned kind, size_t *from) {
    while (*from < list->count && list->links[*from].kind != kind) ++*from;
    return *from < list->count ? &list->links[(*from)++] : NULL;
}

/* Writes the table of footnotes: where each number and each text stands. */
static void write_notes(Writer *writer, const LinkList *list) {
    size_t number_from = 0, text_from = 0;
    const Link *number, *text;
    if (list->kinds[NOTE_NUMBER] != list->kinds[NOTE_TEXT] || list->kinds[NOTE_NUMBER] >= 0xFFFF) {
        fail(writer, "The footnotes and their numbers don't match.");
        return;
    }
    if (!list->kinds[NOTE_NUMBER]) return;
    write16(writer, (unsigned)list->kinds[NOTE_NUMBER] + 1);
    write16(writer, (unsigned)list->kinds[NOTE_NUMBER] + 1);
    while ((number = next_of_kind(list, NOTE_NUMBER, &number_from)) != NULL &&
           (text = next_of_kind(list, NOTE_TEXT, &text_from)) != NULL) {
        write32(writer, saved_place(list, number->place));
        write32(writer, saved_place(list, text->place));
    }
    write32(writer, writer->text_length);
    write32(writer, writer->text_length);
    fill_page(writer);
}

/* A name's number in the file, where names count from 1 in the order of their first use. */
static unsigned file_name(LinkList *list, uint16_t name) {
    unsigned number;
    for (number = 0; number < list->name_count; ++number)
        if (list->names[number] == name) return number + 1;
    list->names[list->name_count++] = name;
    return list->name_count;
}

/* Which of the bookmark ends has this name. */
static unsigned end_with_name(Writer *writer, const LinkList *list, uint16_t name) {
    const Link *end;
    size_t from = 0;
    unsigned number = 0;
    while ((end = next_of_kind(list, BOOKMARK_END, &from)) != NULL) {
        if (end->name == name) return number;
        ++number;
    }
    fail(writer, "A bookmark has no end.");
    return 0;
}

/* Writes the places and values of one kind of link. */
static void write_table(Writer *writer, LinkList *list, unsigned kind) {
    const Link *placed;
    size_t from = 0;
    if (list->kinds[kind] >= 0xFFFFu) fail(writer, "The document has too many bookmarks.");
    write16(writer, (unsigned)list->kinds[kind]);
    write16(writer, kind == BOOKMARK_END ? 0 : 4);
    while ((placed = next_of_kind(list, kind, &from)) != NULL) write32(writer, saved_place(list, placed->place));
    write32(writer, writer->text_length + 1);
    if (kind == BOOKMARK_END) return;
    from = 0;
    while ((placed = next_of_kind(list, kind, &from)) != NULL) {
        const Link *link = placed;
        write16(writer, file_name(list, link->name));
        write16(writer, kind == BOOKMARK_START ? end_with_name(writer, list, link->name) :
                        kind == SEQUENCE_MARK ? link->value | (unsigned)link->action << 13 : file_name(list, link->value));
    }
}

/* Writes the block with bookmarks, sequences and their names. */
static void write_bookmarks(Writer *writer, LinkList *list) {
    unsigned flags = 0, number;
    if (list->kinds[BOOKMARK_START] != list->kinds[BOOKMARK_END]) fail(writer, "A bookmark has no end.");
    if (list->kinds[BOOKMARK_START]) flags |= 1 | 8;
    if (list->kinds[SEQUENCE_MARK]) flags |= 2 | 8;
    if (list->kinds[SEQUENCE_REFERENCE]) flags |= 4 | 8;
    if (!flags) return;
    write16(writer, flags);
    if (flags & 1) {
        write_table(writer, list, BOOKMARK_START);
        write_table(writer, list, BOOKMARK_END);
    }
    if (flags & 2) write_table(writer, list, SEQUENCE_MARK);
    if (flags & 4) write_table(writer, list, SEQUENCE_REFERENCE);
    write16(writer, list->name_count + 1);
    for (number = 0; number < list->name_count; ++number) {
        size_t length;
        const uint8_t *name = format_bytes(NAMES, list->names[number], &length);
        write_byte(writer, (unsigned)length);
        write_bytes(writer, name, length);
    }
    fill_page(writer);
}

/* Writes the tables of all that points into the text. */
static void write_links(Writer *writer) {
    LinkList list = {0};
    collect_links(writer, &list);
    note_page(writer, HEADER_NOTE_PAGE);
    if (!writer->problem) write_notes(writer, &list);
    note_page(writer, HEADER_BOOKMARK_PAGE);
    if (!writer->problem) write_bookmarks(writer, &list);
    note_page(writer, HEADER_BOOKMARKS_END);
    memory_free(list.names);
}

/* ---- Sections, summary and header ---- */

/* Goes to the next section, `*next` being the number of the next link to look at. Returns 1 + its format and where it
   ends in the saved text, or 0 if there are no more. */
static unsigned next_section(const Writer *writer, size_t *next, uint32_t *end) {
    const Document *document = writer->document;
    while (*next < document->link_count) {
        const Link *link = document->links + (*next)++;
        if (link->kind != SECTION_END) continue;
        *end = link->place;
        return link->value + 1u;
    }
    if (*next > document->link_count || !document->final_section) return 0;
    ++*next; /* The last one comes once. */
    *end = document_has_notes(document) ? document->main_end - 1 : document->length + 1;
    return document->final_section;
}

/* Writes the formats of the sections, then the list that says where each ends and has its format. */
static void write_sections(Writer *writer) {
    const int formats = SECTION_FORMATS;
    uint32_t format_place = writer->written, end;
    unsigned section, count = 0;
    size_t length;
    const uint8_t *bytes;
    size_t next = 0;
    while ((section = next_section(writer, &next, &end)) != 0) {
        bytes = format_bytes(formats, section - 1, &length);
        if (length) {
            write_byte(writer, (unsigned)length);
            write_bytes(writer, bytes, length);
        }
        if (++count == 0xFFFF) fail(writer, "The document has too many sections.");
        if (writer->problem) return;
    }
    fill_page(writer);
    note_page(writer, HEADER_SECTION_PAGE);
    if (!count) return;
    write16(writer, count + 1);
    write16(writer, count + 1);
    next = 0;
    while ((section = next_section(writer, &next, &end)) != 0) {
        format_bytes(formats, section - 1, &length);
        write32(writer, end);
        write16(writer, 0);
        write32(writer, length ? format_place : NO_SECTION_FORMAT);
        if (length) format_place += (uint32_t)length + 1;
    }
    write32(writer, writer->text_length + 1);
    write16(writer, 0);
    write32(writer, NO_SECTION_FORMAT);
    fill_page(writer);
}

/* The summary goes out as it came in, but for the length of the text. */
static void write_summary(Writer *writer) {
    const Document *document = writer->document;
    uint8_t length[4];
    uint32_t place, length_place;
    if (!document->summary) return;
    put32(length, writer->text_length);
    length_place = number16(document->summary + (SUMMARY_VALUES - 1) * 2);
    for (place = 0; place < document->summary_size; ++place)
        write_byte(writer, place >= length_place && place < length_place + 4 ? length[place - length_place] : document->summary[place]);
    fill_page(writer);
}

/* Fills in what isn't noted along the way. */
static void finish_header(Writer *writer) {
    const Document *document = writer->document;
    uint8_t *header = writer->header;
    put16(header + HEADER_IDENTITY, WORD_IDENTITY);
    put16(header + HEADER_TOOL, WORD_TOOL);
    put32(header + HEADER_TEXT_END, PAGE_SIZE + writer->text_length);
    memcpy(header + HEADER_STYLE_SHEET, document->style_sheet, sizeof document->style_sheet);
    memcpy(header + HEADER_PRINTER, document->printer, sizeof document->printer);
    memcpy(header + HEADER_OPTIONS, document->options, sizeof document->options);
    header[HEADER_VERSION] = WRITTEN_VERSION;
    header[HEADER_AUTOSAVE] = document->autosave_flags;
    put16(header + HEADER_CODE_PAGE, (unsigned)document->code_page);
}

/* Checks one stored format record, including Word's longer positioned paragraph prefix. */
static int sound_format(const uint8_t *page, unsigned run, unsigned count) {
    unsigned offset = number16(page + 8 + run * 6), other_run;
    uint32_t place = 4ul + offset, length;
    if (offset == 0xFFFF) return 1;
    if (place >= 127) return 0;
    length = page[(size_t)place];
    if (length == POSITIONED_LENGTH && place + 1 + POSITIONED_SIZE <= 127) {
        for (other_run = 0; other_run < count; ++other_run) {
            uint32_t other = 4ul + number16(page + 8 + other_run * 6);
            if (other > place && other < place + 1 + POSITIONED_SIZE) break;
        }
        if (other_run == count) length = POSITIONED_SIZE;
    }
    return place + 1 + length <= 127;
}

/* Checks every run that the established reader would use, once, at save time. */
static int sound_table(int file, int table) {
    const FormatPlaces *places = format_places(file);
    uint32_t page_number, end = PAGE_SIZE, stop = places->text_end + (table == PARAGRAPH_FORMATS);
    uint8_t page[PAGE_SIZE], last;
    unsigned run, count;
    if (places->first_page[table] > places->after_pages[table]) return 0;
    if (places->after_pages[table] && !store_read(file, places->after_pages[table] * PAGE_SIZE - 1, &last, 1)) return 0;
    for (page_number = places->first_page[table]; end < stop && page_number < places->after_pages[table]; ++page_number) {
        if (!store_read(file, page_number * PAGE_SIZE, page, sizeof page) || number32(page) != end) return 0;
        count = page[127];
        if (4 + count * 6 > 127) return 0;
        for (run = 0; run < count; ++run) {
            uint32_t next = number32(page + 4 + run * 6);
            if (next <= end && !(run == 0 && page_number == places->first_page[table])) return 0;
            if (!sound_format(page, run, count)) return 0;
            end = next;
        }
    }
    return end >= places->text_end;
}

/* Collects the files used by pieces without allocating a second piece list. */
static int note_source(void *context, const Piece *piece) {
    unsigned *sources = context;
    if (piece->source) *sources |= 1u << piece->source;
    return 1;
}

/* Finds damage even in format runs skipped by a paragraph lookup. */
static void check_formats(Writer *writer) {
    unsigned sources = 0, file;
    if (!pieces_between(writer->document, 0, writer->document->length, note_source, &sources)) {
        fail(writer, cannot_write);
        return;
    }
    for (file = 1; file < MOST_FILES; ++file)
        if ((sources & (1u << file)) && (!sound_table((int)file, LETTER_FORMATS) || !sound_table((int)file, PARAGRAPH_FORMATS))) {
            fail(writer, "Some of the formatting in the file is damaged.");
            return;
        }
}

/* Ends a line of plain text as its file does. */
static void end_line(Writer *writer, int only_lf) {
    if (!only_lf) write_byte(writer, LETTER_CR);
    write_byte(writer, LETTER_LF);
}

/* Writes a plain text with the letters and line ends that its file had. Every paragraph is a line. */
static void write_plain_text(Writer *writer) {
    const Document *document = writer->document;
    const int is_utf8 = document->text_form & TEXT_IS_UTF8, only_lf = document->text_form & TEXT_ENDS_IN_LF;
    TextReader reader;
    uint32_t place = 0;
    reader_begin(&reader, document, 0);
    if (document->text_form & TEXT_HAS_MARK) write_bytes(writer, (const uint8_t *)"\xEF\xBB\xBF", 3);
    while (place < document->length && !writer->problem) {
        unsigned count, number;
        const uint8_t *bytes = text_run(&reader, place, &count);
        if (!bytes) { fail(writer, "Part of the document couldn't be read from the disk."); return; }
        for (number = 0; number < count; ++number) {
            const uint8_t byte = bytes[number];
            if (byte == LETTER_CR && only_lf) continue;
            if (byte < 0x80 || !is_utf8) write_byte(writer, byte);
            else {
                char letter[4];
                const size_t size = put_letter(letter, letter_from_byte(byte, document->code_page));
                write_bytes(writer, (const uint8_t *)letter, size);
            }
            if (byte == LETTER_BREAK && document->text_form & TEXT_FROM_WORD) end_line(writer, only_lf);
        }
        place += count;
    }
    end_line(writer, only_lf);
    flush(writer);
    if (!writer->problem && fsync(writer->file) != 0) fail(writer, cannot_write);
}

/* Writes the whole file. The header goes last, over the empty page that keeps its place. */
static void write_file(Writer *writer) {
    if (writer->document->text_form) { write_plain_text(writer); return; }
    check_formats(writer);
    if (writer->problem) return;
    write_bytes(writer, writer->header, PAGE_SIZE);
    write_text(writer);
    if (!writer->problem) write_letter_formats(writer);
    note_page(writer, HEADER_PARAGRAPH_PAGE);
    if (!writer->problem) write_paragraph_formats(writer);
    if (!writer->problem) write_links(writer);
    if (!writer->problem) write_sections(writer);
    note_page(writer, HEADER_AFTER_SECTIONS);
    note_page(writer, HEADER_SUMMARY_PAGE);
    if (!writer->problem) write_summary(writer);
    note_page(writer, HEADER_PAGE_COUNT);
    flush(writer);
    finish_header(writer);
    if (!writer->problem && lseek(writer->file, 0, SEEK_SET) != 0) fail(writer, cannot_write);
    write_all(writer, writer->header, PAGE_SIZE);
    if (!writer->problem && fsync(writer->file) != 0) fail(writer, cannot_write);
}

/* ---- The file on disk ---- */

/* Opens a new file with an unused short name in the folder of `path`; its name goes into `name`. */
static int open_beside(const char *path, char *name, int mode) {
    size_t folder = strlen(path);
    unsigned number, rest, digit;
    int file;
    while (folder && path[folder - 1] != '/' && path[folder - 1] != '\\' && path[folder - 1] != ':') --folder;
    memcpy(name, path, folder);
    for (number = 0; number < 1000; ++number) {
        memcpy(name + folder, "EPSAV000.TMP", 13);
        for (rest = number, digit = 0; digit < 3; ++digit, rest /= 10) name[folder + 7 - digit] = (char)('0' + rest % 10);
        file = open(name, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, mode);
        if (file >= 0 || errno != EEXIST) return file;
    }
    return -1;
}

/* Who may read and write the new file: the same people as the old one. DOS has no such thing,
   and stat() there would add 25 KB of library to the program. */
static int file_mode(const char *path) {
#if defined(__DJGPP__) || defined(__WATCOMC__)
    (void)path;
    return 0666;
#else
    struct stat old;
    return stat(path, &old) == 0 ? (int)(old.st_mode & 0777) : 0666;
#endif
}

/* Writes the new file and puts it in the place of the old one. */
static const char *save(Writer *writer, const char *path, char *name, char *backup, int keep_old) {
    int old_exists;
    const char *loss = writer->document->cannot_save;
    if (loss && (!writer->document->text_form || writer->document->text_form & TEXT_LOST_LETTERS)) return loss;
    old_exists = access(path, F_OK) == 0;
    if (old_exists && access(path, W_OK) != 0) return "The file is protected against writing.";
    writer->file = open_beside(path, name, file_mode(path));
    if (writer->file < 0) return cannot_write;
    format_damage(); /* Damage seen earlier may have been in another document. */
    write_file(writer);
    if (format_damage()) writer->problem = "Some of the formatting in the file is damaged.";
    if (store_failed()) fail(writer, cannot_write);
    if (close(writer->file) != 0) fail(writer, cannot_write);
    if (!writer->problem && keep_old && old_exists) {
        char *extension = NULL, *place;
        strcpy(backup, path);
        for (place = backup; *place; ++place) {
            if (*place == '/' || *place == '\\' || *place == ':') extension = NULL;
            else if (*place == '.') extension = place;
        }
        if (!extension) extension = place;
        strcpy(extension, ".BAK");
        if (!strcmp(backup, path)) strcpy(extension, ".BK1");
        if (!store_rename_file(path, backup)) fail(writer, cannot_write);
        else if (!store_rename_file(name, path)) {
            store_rename_file(backup, path);
            fail(writer, cannot_write);
        }
    } else if (!writer->problem && !store_rename_file(name, path)) fail(writer, cannot_write);
    if (writer->problem) remove(name);
    return writer->problem;
}

/* Writes a complete replacement before changing either the target or its backup. */
int word_save(const Document *document, const char *path, int keep_old, const char **problem) {
    Writer *writer;
    char *name, *backup;
    writer = memory_resize(NULL, sizeof *writer);
    name = memory_resize(NULL, strlen(path) + 14);
    backup = memory_resize(NULL, strlen(path) + 5);
    *problem = no_memory;
    if (writer && name && backup) {
        memset(writer, 0, sizeof *writer);
        writer->document = document;
        *problem = save(writer, path, name, backup, keep_old);
    }
    memory_free(writer);
    memory_free(name);
    memory_free(backup);
    return !*problem;
}
