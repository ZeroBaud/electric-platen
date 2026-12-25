/* Writes a Word for DOS file from what is in the document, never from the file that was opened.
 * It goes out in small pieces, so saving needs only a few KB of memory.
 * Facts and sources: docs/reference/word-doc-format/README.md */
#include "word_file.h"
#include "word_parts.h"
#include "codepage.h"
#include "memory.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
    size_t main_end;       /* How many paragraphs come before the footnotes. */
    uint32_t text_length;  /* In letters. */
    FormatPage page;
    uint8_t header[PAGE_SIZE];
    uint8_t bytes[WINDOW_SIZE];
} Writer;

/* ---- Bytes ---- */

static void fail(Writer *writer, const char *problem) {
    if (!writer->problem) writer->problem = problem;
}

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

static void flush(Writer *writer) {
    write_all(writer, writer->bytes, writer->waiting);
    writer->waiting = 0;
}

static void write_byte(Writer *writer, unsigned byte) {
    if (writer->waiting == sizeof writer->bytes) flush(writer);
    writer->bytes[writer->waiting++] = (uint8_t)byte;
    ++writer->written;
}

static void write_bytes(Writer *writer, const uint8_t *bytes, size_t length) {
    while (length--) write_byte(writer, *bytes++);
}

static void write16(Writer *writer, unsigned value) {
    write_byte(writer, value & 0xFF);
    write_byte(writer, value >> 8 & 0xFF);
}

static void write32(Writer *writer, uint32_t value) {
    write16(writer, (unsigned)(value & 0xFFFF));
    write16(writer, (unsigned)(value >> 16));
}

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

/* Steps through the paragraphs, knowing where each will stand in the file's text. */
typedef struct {
    const Paragraph *paragraph;
    size_t next;             /* The number of the paragraph after this one. */
    uint32_t start, letters; /* Both in letters; without the ending. */
    Ending ending;
} Walk;

static uint32_t ending_length(Ending ending) {
    static const uint8_t lengths[] = {0, 2, 0, 1, 3};
    return lengths[ending];
}

static uint32_t behind(const Walk *walk) { return walk->start + walk->letters + ending_length(walk->ending); }

/* Goes to the next paragraph; returns 0 when there are no more. Starts with a Walk of zeros. */
static int walk_on(const Writer *writer, Walk *walk) {
    const Document *document = writer->document;
    const int last = walk->next + 1 == document->paragraph_count;
    if (walk->next == document->paragraph_count) return 0;
    if (walk->next) walk->start = behind(walk);
    walk->paragraph = document->paragraphs[walk->next++];
    walk->letters = letters_in(paragraph_text(walk->paragraph), walk->paragraph->text_length);
    if (document->final_section && walk->next == writer->main_end)
        walk->ending = last ? END_SECTION : END_SECTION_AND_MARK;
    else if (paragraph_ends_in_break(walk->paragraph)) walk->ending = END_NOTHING;
    /* The last footnote's mark is stored, another last mark isn't. */
    else walk->ending = last && writer->main_end == document->paragraph_count ? END_UNSTORED : END_MARK;
    return 1;
}

static void write_text(Writer *writer) {
    Walk walk = {0};
    while (walk_on(writer, &walk)) {
        const char *text = paragraph_text(walk.paragraph);
        const size_t length = walk.paragraph->text_length;
        size_t place, size;
        for (place = 0; place < length; place += size) {
            const int byte = byte_from_letter(letter_at(text, length, place, &size), writer->document->code_page);
            if (byte < 0) fail(writer, "The document has a letter that Word files can't hold.");
            write_byte(writer, (unsigned)byte);
        }
        if (walk.ending == END_SECTION || walk.ending == END_SECTION_AND_MARK) write_byte(writer, LETTER_BREAK);
        if (walk.ending == END_MARK || walk.ending == END_SECTION_AND_MARK) {
            write_byte(writer, '\r');
            write_byte(writer, '\n');
        }
        if (writer->problem) return;
    }
    writer->text_length = writer->written - PAGE_SIZE;
    fill_page(writer);
}

/* ---- Format tables. How a page looks is told at next_run() in word_read.c. ---- */

static void begin_page(FormatPage *page) {
    memset(page->bytes, PADDING, sizeof page->bytes);
    put32(page->bytes, page->text_start);
    page->run_count = page->stored_count = 0;
    page->formats_start = RUN_COUNT_PLACE;
}

static void begin_formats(Writer *writer, unsigned height_size) {
    writer->page.height_size = height_size;
    writer->page.text_start = PAGE_SIZE;
    writer->page.any_page = 0;
    begin_page(&writer->page);
}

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
static void add_run(Writer *writer, const FormatTable *table, uint32_t run_end, unsigned number) {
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

static void end_formats(Writer *writer) {
    if (writer->page.run_count || !writer->page.any_page) end_page(writer);
}

/* Letters with one format that may go on in the next paragraph. */
typedef struct { uint32_t end; unsigned format; } OpenRun;

static void extend_run(Writer *writer, OpenRun *run, uint32_t letters, unsigned format) {
    if (!letters) return;
    if (format != run->format && run->end > PAGE_SIZE) add_run(writer, &writer->document->letter_formats, run->end, run->format);
    run->format = format;
    run->end += letters;
}

static void write_letter_formats(Writer *writer) {
    Walk walk = {0};
    OpenRun open = {PAGE_SIZE, 0};
    begin_formats(writer, 0);
    while (!writer->problem && walk_on(writer, &walk)) {
        const LetterRun *runs = paragraph_runs(walk.paragraph);
        const char *text = paragraph_text(walk.paragraph);
        unsigned run;
        for (run = 0; run < walk.paragraph->run_count; ++run) {
            extend_run(writer, &open, letters_in(text, runs[run].length), runs[run].format);
            text += runs[run].length;
        }
        if (walk.ending == END_SECTION_AND_MARK) {
            extend_run(writer, &open, 1, walk.paragraph->mark_format);
            extend_run(writer, &open, 2, writer->document->closing_mark_format);
        } else extend_run(writer, &open, ending_length(walk.ending), walk.paragraph->mark_format);
    }
    if (open.end > PAGE_SIZE) add_run(writer, &writer->document->letter_formats, open.end, open.format);
    end_formats(writer);
}

static void write_paragraph_formats(Writer *writer) {
    const Document *document = writer->document;
    const FormatTable *formats = &document->paragraph_formats;
    Walk walk = {0};
    unsigned last_format = 0;
    begin_formats(writer, HEIGHT_SIZE);
    while (!writer->problem && walk_on(writer, &walk)) {
        const uint32_t end = PAGE_SIZE + behind(&walk);
        last_format = walk.paragraph->paragraph_format;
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

typedef struct { uint32_t letter; Link link; } PlacedLink;
typedef struct {
    PlacedLink *links; /* All links of the document, in the order of the text. */
    size_t count;
    size_t kinds[SEQUENCE_REFERENCE + 1]; /* How many there are of each kind. */
    uint16_t *names;       /* The document's numbers of the names used, in the file's order. */
    unsigned name_count;
} LinkList;

/* Makes a list of all links with their places counted in letters. */
static void collect_links(Writer *writer, LinkList *list) {
    const Document *document = writer->document;
    Walk walk = {0};
    size_t number, total = 0;
    for (number = 0; number < document->paragraph_count; ++number) total += document->paragraphs[number]->link_count;
    if (!total) return;
    list->links = memory_resize(NULL, total * sizeof *list->links);
    list->names = memory_resize(NULL, document->names.count * sizeof *list->names);
    if (!list->links || !list->names) {
        fail(writer, no_memory);
        return;
    }
    while (walk_on(writer, &walk)) {
        const Link *links = paragraph_links(walk.paragraph);
        for (number = 0; number < walk.paragraph->link_count; ++number) {
            PlacedLink *placed = &list->links[list->count++];
            placed->letter = walk.start + letters_in(paragraph_text(walk.paragraph), links[number].place);
            placed->link = links[number];
            ++list->kinds[links[number].kind];
        }
    }
}

/* The n-th link of a kind from `*from` on; moves `*from` behind it. */
static const PlacedLink *next_of_kind(const LinkList *list, unsigned kind, size_t *from) {
    while (*from < list->count && list->links[*from].link.kind != kind) ++*from;
    return *from < list->count ? &list->links[(*from)++] : NULL;
}

static void write_notes(Writer *writer, const LinkList *list) {
    size_t number_from = 0, text_from = 0;
    const PlacedLink *number, *text;
    if (list->kinds[NOTE_NUMBER] != list->kinds[NOTE_TEXT] || list->kinds[NOTE_NUMBER] >= 0xFFFF) {
        fail(writer, "The footnotes and their numbers don't match.");
        return;
    }
    if (!list->kinds[NOTE_NUMBER]) return;
    write16(writer, (unsigned)list->kinds[NOTE_NUMBER] + 1);
    write16(writer, (unsigned)list->kinds[NOTE_NUMBER] + 1);
    while ((number = next_of_kind(list, NOTE_NUMBER, &number_from)) != NULL &&
           (text = next_of_kind(list, NOTE_TEXT, &text_from)) != NULL) {
        write32(writer, number->letter);
        write32(writer, text->letter);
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
    const PlacedLink *end;
    size_t from = 0;
    unsigned number = 0;
    while ((end = next_of_kind(list, BOOKMARK_END, &from)) != NULL) {
        if (end->link.name == name) return number;
        ++number;
    }
    fail(writer, "A bookmark has no end.");
    return 0;
}

/* Writes the places and values of one kind of link. */
static void write_table(Writer *writer, LinkList *list, unsigned kind) {
    const PlacedLink *placed;
    size_t from = 0;
    if (list->kinds[kind] > 0xFFFF) fail(writer, "The document has too many bookmarks.");
    write16(writer, (unsigned)list->kinds[kind]);
    write16(writer, kind == BOOKMARK_END ? 0 : 4);
    while ((placed = next_of_kind(list, kind, &from)) != NULL) write32(writer, placed->letter);
    write32(writer, writer->text_length + 1);
    if (kind == BOOKMARK_END) return;
    from = 0;
    while ((placed = next_of_kind(list, kind, &from)) != NULL) {
        const Link *link = &placed->link;
        write16(writer, file_name(list, link->name));
        write16(writer, kind == BOOKMARK_START ? end_with_name(writer, list, link->name) :
                        kind == SEQUENCE_MARK ? link->value | (unsigned)link->action << 13 : file_name(list, link->value));
    }
}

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
        const uint8_t *name = format_bytes(&writer->document->names, list->names[number], &length);
        write_byte(writer, (unsigned)length);
        write_bytes(writer, name, length);
    }
    fill_page(writer);
}

static void write_links(Writer *writer) {
    LinkList list = {0};
    collect_links(writer, &list);
    note_page(writer, HEADER_NOTE_PAGE);
    if (!writer->problem) write_notes(writer, &list);
    note_page(writer, HEADER_BOOKMARK_PAGE);
    if (!writer->problem) write_bookmarks(writer, &list);
    note_page(writer, HEADER_BOOKMARKS_END);
    memory_free(list.links);
    memory_free(list.names);
}

/* ---- Sections, summary and header ---- */

/* Goes to the next section. Returns 1 + its format and where it ends in the text, or 0 if there are no more. */
static unsigned next_section(const Writer *writer, Walk *walk, uint32_t *end) {
    while (walk_on(writer, walk)) {
        *end = walk->start + walk->letters;
        if (walk->paragraph->section) return walk->paragraph->section;
        if (walk->ending == END_SECTION || walk->ending == END_SECTION_AND_MARK) {
            ++*end;
            return writer->document->final_section;
        }
    }
    return 0;
}

/* Writes the formats of the sections, then the list that says where each ends and has its format. */
static void write_sections(Writer *writer) {
    const FormatTable *formats = &writer->document->section_formats;
    uint32_t format_place = writer->written, end;
    unsigned section, count = 0;
    size_t length;
    const uint8_t *bytes;
    Walk walk = {0};
    while ((section = next_section(writer, &walk, &end)) != 0) {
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
    memset(&walk, 0, sizeof walk);
    while ((section = next_section(writer, &walk, &end)) != 0) {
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

/* Writes the whole file. The header goes last, over the empty page that keeps its place. */
static void write_file(Writer *writer) {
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
#ifdef __DJGPP__
    (void)path;
    return 0666;
#else
    struct stat old;
    return stat(path, &old) == 0 ? (int)(old.st_mode & 0777) : 0666;
#endif
}

/* Writes the new file and puts it in the place of the old one. */
static const char *save(Writer *writer, const char *path, char *name) {
    if (access(path, F_OK) == 0 && access(path, W_OK) != 0) return "The file is protected against writing.";
    writer->file = open_beside(path, name, file_mode(path));
    if (writer->file < 0) return cannot_write;
    write_file(writer);
    if (close(writer->file) != 0) fail(writer, cannot_write);
    if (!writer->problem && rename(name, path) != 0) fail(writer, cannot_write);
    if (writer->problem) remove(name);
    return writer->problem;
}

int word_write(const Document *document, const char *path, const char **problem) {
    Writer *writer;
    char *name;
    if (document->cannot_save) {
        *problem = document->cannot_save;
        return 0;
    }
    writer = memory_resize(NULL, sizeof *writer);
    name = memory_resize(NULL, strlen(path) + 13);
    *problem = no_memory;
    if (writer && name) {
        memset(writer, 0, sizeof *writer);
        writer->document = document;
        while (writer->main_end < document->paragraph_count &&
               !has_link(document->paragraphs[writer->main_end], NOTE_TEXT)) ++writer->main_end;
        *problem = save(writer, path, name);
    }
    memory_free(writer);
    memory_free(name);
    return !*problem;
}
