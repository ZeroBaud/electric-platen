/* Reads a Word for DOS file piece by piece: the text and its two format tables side by side,
 * each through a small window, so that the file is never in memory as a whole.
 * Facts and sources: docs/reference/word-doc-format/README.md */
#include "word_file.h"
#include "codepage.h"
#include "memory.h"

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

/* Straight from the system, because DJGPP's stdio fetches an unbuffered file byte by byte
   and a buffered one would be in memory twice. Only DOS tells text files from binary ones. */
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { PAGE_SIZE = 128, WINDOW_SIZE = 2048, LONGEST_RUN = 65535 };
#define NO_SECTION_FORMAT 0xFFFFFFFFu

/* Places in the header page. The name in the format documents stands beside each. */
enum {
    HEADER_IDENTITY = 0,         /* wIdent */
    HEADER_FILE_TYPE = 2,        /* dty: 0 is a document */
    HEADER_TEXT_END = 14,        /* fcMac */
    HEADER_PARAGRAPH_PAGE = 18,  /* pnPara */
    HEADER_NOTE_PAGE = 20,       /* pnFntb */
    HEADER_BOOKMARK_PAGE = 22,   /* pnBkmk */
    HEADER_SECTION_PAGE = 24,    /* pnSetb */
    HEADER_AFTER_SECTIONS = 26,  /* pnBftb */
    HEADER_WRITE_PAGES = 96,     /* pnMac in a Write file, 0 in Word's */
    HEADER_AUTOSAVE = 117,       /* Bit 1: saved in pieces */
    HEADER_BOOKMARKS_END = 120,
    HEADER_CODE_PAGE = 126
};

static const char no_memory[] = "There isn't enough memory to open this document.";
static const char lost_formatting[] = "Some of the formatting in the file is damaged.";
static const char lost_sections[] = "The list of sections in the file is damaged.";
static const char lost_links[] = "The document has footnotes or bookmarks, which can't be kept yet.";

/* A view of a few KB of the file that moves along with the reading. */
typedef struct {
    int file;         /* The system's number for the open file. */
    uint32_t start;   /* Place in the file of the first byte. */
    size_t length;    /* How many bytes are valid. */
    int failed;       /* 1 after a read that didn't work. */
    uint8_t bytes[WINDOW_SIZE];
} Window;

/* Goes through one format table (characters or paragraphs) run by run. A run is a stretch of
   the text with one format; it starts where the run before it ends. */
typedef struct {
    Window *window;
    FormatTable *formats;
    uint32_t first_page, after_pages; /* The table's pages in the file. */
    uint32_t stop_at;    /* The table is complete once its runs reach this place. */
    uint32_t page;       /* The page being read. */
    unsigned run, run_count; /* The next run on that page, and how many it has. */
    uint32_t run_end;    /* Where the present run ends in the file. */
    uint16_t format;     /* The present run's format number. */
    int finished;        /* 1 when there are no more runs: the rest has default formatting. */
} RunReader;

typedef struct {
    uint32_t end;    /* Place in the file just after the section. */
    uint16_t format; /* Number in Document.section_formats. */
} Section;

/* Everything needed while reading; given back at the end. */
typedef struct {
    Document *document;
    const char *problem;  /* Set when reading has to stop. */
    uint8_t header[PAGE_SIZE];
    uint32_t file_size, text_end;
    Window text_window, letter_window, paragraph_window;
    RunReader letters, paragraphs;
    Section *sections;
    size_t section_count, section_room, next_section;
    uint32_t notes_start;     /* Place in the file of the first footnote's text, or 0. */
    size_t main_paragraphs;   /* How many paragraphs come before the footnotes. */
    /* The paragraph being put together. */
    char *text;
    size_t text_length, text_room;
    LetterRun *runs;
    size_t run_count, run_room;
} Reader;

static unsigned number16(const uint8_t *bytes) { return bytes[0] | (unsigned)bytes[1] << 8; }
static uint32_t number32(const uint8_t *bytes) { return number16(bytes) | (uint32_t)number16(bytes + 2) << 16; }

/* `length` bytes (at most a page) of the file from `place`, or NULL if they can't be read. */
static const uint8_t *window_bytes(Window *window, uint32_t place, size_t length) {
    if (place < window->start || place - window->start + length > window->length) {
        long received = -1;
        window->length = 0;
        window->start = place;
        if (!window->failed && lseek(window->file, (long)place, SEEK_SET) >= 0)
            received = (long)read(window->file, window->bytes, WINDOW_SIZE);
        if (received < (long)length) {
            window->failed = 1;
            return NULL;
        }
        window->length = (size_t)received;
    }
    return window->bytes + (place - window->start);
}

/* Something would be lost on saving. The first reason is the one to tell. */
static void note_loss(Reader *reader, const char *reason) {
    if (!reader->document->cannot_save) reader->document->cannot_save = reason;
}

/* ---- Format tables ---- */

static void rewind_runs(RunReader *runs) {
    runs->page = runs->first_page;
    runs->run = runs->run_count = 0;
    runs->run_end = PAGE_SIZE; /* The text starts after the header page. */
    runs->format = 0;
    runs->finished = 0;
}

/* The length of the format that starts at `place` on a page. Word stores a positioned paragraph's
   format as 108 bytes but gives 102 as its length. Electric Platen up to 0.3.0 left the last 6 out,
   so they only count if no other format begins there. */
static size_t stored_length(const uint8_t *page, unsigned run_count, size_t place) {
    enum { WRITTEN_LENGTH = 102, REAL_LENGTH = 108 };
    const size_t length = page[place];
    unsigned run;
    if (length != WRITTEN_LENGTH || place + 1 + REAL_LENGTH > PAGE_SIZE - 1) return length;
    for (run = 0; run < run_count; ++run) {
        const size_t other = 4 + (size_t)number16(page + 8 + 6 * run);
        if (other > place && other < place + 1 + REAL_LENGTH) return length;
    }
    return REAL_LENGTH;
}

/* Goes to the next run; returns 0 if the table is damaged there. A page holds the place of its
   first text (4 bytes), 6 bytes for each run (its end, then where its format is, counted from
   byte 4; 0xFFFF is the default), the formats, each after its length, and in byte 127 the number of runs. */
static int next_run(RunReader *runs) {
    const uint8_t *page, *entry;
    uint32_t run_end;
    size_t place, length;
    int number;
    while (runs->run == runs->run_count) {
        if (runs->run_end >= runs->stop_at || runs->page == runs->after_pages) {
            runs->finished = 1;
            runs->format = 0;
            return 1;
        }
        page = window_bytes(runs->window, runs->page * PAGE_SIZE, PAGE_SIZE);
        if (!page || number32(page) != runs->run_end || 4 + page[127] * 6 > 127) return 0;
        runs->run = 0;
        runs->run_count = page[127];
        ++runs->page;
    }
    page = window_bytes(runs->window, (runs->page - 1) * PAGE_SIZE, PAGE_SIZE);
    if (!page) return 0;
    entry = page + 4 + 6 * runs->run;
    run_end = number32(entry);
    if (run_end <= runs->run_end && !(runs->run == 0 && runs->page == runs->first_page + 1)) return 0;
    runs->format = 0;
    if (number16(entry + 4) != 0xFFFF) {
        place = 4 + (size_t)number16(entry + 4);
        if (place >= 127) return 0;
        length = stored_length(page, runs->run_count, place);
        if (place + 1 + length > 127) return 0;
        number = format_number(runs->formats, page + place + 1, length);
        if (number < 0) return 0;
        runs->format = (uint16_t)number;
    }
    runs->run_end = run_end;
    ++runs->run;
    return 1;
}

/* Goes to the run that holds a place in the file. Places must be asked for in rising order.
   The table was checked before, so it isn't damaged; a disk error shows in the window. */
static uint16_t format_at(RunReader *runs, uint32_t place) {
    while (!runs->finished && runs->run_end <= place)
        if (!next_run(runs)) runs->finished = 1, runs->format = 0;
    return runs->format;
}

/* Prepares a table and goes through it once, because damage must be known before it is used:
   half a table would give text the wrong formatting. This also collects all the formats. */
static void open_runs(Reader *reader, RunReader *runs, Window *window, FormatTable *formats,
                      uint32_t first_page, uint32_t after_pages, uint32_t stop_at) {
    int sound = first_page <= after_pages && after_pages <= reader->file_size / PAGE_SIZE;
    runs->window = window;
    runs->formats = formats;
    runs->first_page = first_page;
    runs->after_pages = after_pages;
    runs->stop_at = stop_at;
    rewind_runs(runs);
    while (sound && !runs->finished) sound = next_run(runs);
    if (!sound || runs->run_end < reader->text_end) note_loss(reader, lost_formatting);
    rewind_runs(runs);
    if (!sound) runs->finished = 1;
}

/* ---- Sections and footnotes ---- */

/* Reads one entry of the list of sections: where it ends (4 bytes, counted from the start of the
   text), 2 bytes without use, and where its format is (4 bytes). Returns 0 if it is damaged. */
static int read_section(Reader *reader, Window *window, uint32_t entry_at, uint32_t formats_start, uint32_t list_start) {
    const uint8_t *bytes = window_bytes(window, entry_at, 10);
    const uint32_t text_length = reader->text_end - PAGE_SIZE;
    uint32_t end, format_place;
    size_t length;
    int number = 0;
    if (!bytes) return 0;
    end = number32(bytes);
    format_place = number32(bytes + 6);
    if (end > text_length || (end == 0 && text_length > 0)) return 0;
    if (reader->section_count && PAGE_SIZE + end <= reader->sections[reader->section_count - 1].end) return 0;
    if (format_place != NO_SECTION_FORMAT) {
        if (format_place < formats_start || format_place >= list_start) return 0;
        bytes = window_bytes(window, format_place, 1);
        if (!bytes) return 0;
        length = bytes[0];
        if (length == 0 || length > list_start - format_place - 1) return 0;
        if (length + 1 > WINDOW_SIZE || !(bytes = window_bytes(window, format_place, length + 1))) return 0;
        number = format_number(&reader->document->section_formats, bytes + 1, length);
        if (number < 0) return 0;
    }
    /* A section inside the text must end right after a form feed. */
    if (end < text_length) {
        bytes = window_bytes(window, PAGE_SIZE + end - 1, 1);
        if (!bytes || bytes[0] != LETTER_BREAK) return 0;
    }
    if (!memory_grow((void **)&reader->sections, &reader->section_room, reader->section_count + 1, sizeof *reader->sections)) {
        reader->problem = no_memory;
        return 0;
    }
    reader->sections[reader->section_count].end = PAGE_SIZE + end;
    reader->sections[reader->section_count].format = (uint16_t)number;
    ++reader->section_count;
    return 1;
}

/* Reads the list of sections. Damage loses the whole list, never the text: part of a list would
   give sections the wrong format. The list closes with an entry just past the text. */
static void read_sections(Reader *reader) {
    Window *window = &reader->text_window;
    const uint32_t formats_start = number16(reader->header + HEADER_BOOKMARK_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t list_start = number16(reader->header + HEADER_SECTION_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t list_end = number16(reader->header + HEADER_AFTER_SECTIONS) * (uint32_t)PAGE_SIZE;
    const uint8_t *bytes;
    uint32_t count, entry;
    int sound;
    if (list_start == list_end) return;
    sound = formats_start >= reader->text_end && formats_start <= list_start &&
            list_start < list_end && list_end <= reader->file_size;
    bytes = sound ? window_bytes(window, list_start, 2) : NULL;
    count = bytes ? number16(bytes) : 0;
    /* The list fills its last page, but never has pages to spare. */
    sound = count >= 2 && (4 + count * 10 + PAGE_SIZE - 1) / PAGE_SIZE == (list_end - list_start) / PAGE_SIZE;
    for (entry = 0; sound && entry + 1 < count; ++entry)
        sound = read_section(reader, window, list_start + 4 + entry * 10, formats_start, list_start);
    if (sound) {
        bytes = window_bytes(window, list_start + 4 + entry * 10, 10);
        sound = bytes && number32(bytes) == reader->text_end - PAGE_SIZE + 1 && number32(bytes + 6) == NO_SECTION_FORMAT;
    }
    if (!sound) {
        reader->section_count = 0;
        note_loss(reader, lost_sections);
    }
}

/* Finds where the footnotes' text begins. The table has a 4-byte heading and then, for each note,
   the place of its number in the text and the place of its own text, counted from the text's start. */
static void find_notes(Reader *reader) {
    const uint32_t table_start = number16(reader->header + HEADER_NOTE_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t table_end = number16(reader->header + HEADER_BOOKMARK_PAGE) * (uint32_t)PAGE_SIZE;
    const unsigned bookmarks_end = number16(reader->header + HEADER_BOOKMARKS_END);
    const uint8_t *bytes;
    if (bookmarks_end && bookmarks_end != number16(reader->header + HEADER_BOOKMARK_PAGE)) note_loss(reader, lost_links);
    if (table_start == table_end) return;
    note_loss(reader, lost_links);
    if (table_start < reader->text_end || table_start > table_end || table_end > reader->file_size) return;
    bytes = window_bytes(&reader->text_window, table_start, 12);
    if (bytes && number16(bytes) >= 2 && number32(bytes + 8) < reader->text_end - PAGE_SIZE)
        reader->notes_start = PAGE_SIZE + number32(bytes + 8);
}

/* ---- Text ---- */

/* Adds a letter to the paragraph being put together; returns 0 when that isn't possible. */
static int add_letter(Reader *reader, uint8_t byte, uint16_t format) {
    LetterRun *run = reader->run_count ? &reader->runs[reader->run_count - 1] : NULL;
    size_t size;
    if (!memory_grow((void **)&reader->text, &reader->text_room, reader->text_length + 4, 1)) return 0;
    size = put_letter(reader->text + reader->text_length, letter_from_byte(byte, reader->document->code_page));
    if (!run || run->format != format || run->length + size > LONGEST_RUN) {
        if (reader->run_count == 65535 ||
            !memory_grow((void **)&reader->runs, &reader->run_room, reader->run_count + 1, sizeof *run)) return 0;
        run = &reader->runs[reader->run_count++];
        run->length = 0;
        run->format = format;
    }
    run->length = (uint16_t)(run->length + size);
    reader->text_length += size;
    return 1;
}

/* 1 + the format of the section that ends at this place in the file, or 0 if none does. */
static uint16_t section_ending_at(Reader *reader, uint32_t place) {
    while (reader->next_section < reader->section_count && reader->sections[reader->next_section].end < place)
        ++reader->next_section;
    if (reader->next_section == reader->section_count || reader->sections[reader->next_section].end != place) return 0;
    return (uint16_t)(reader->sections[reader->next_section].format + 1);
}

/* Reads the paragraph that starts at `*place` and moves `*place` to the next one.
   A paragraph ends at CR LF, after a form feed (which stays as its last letter), or with the text.
   Its format is the one stored for the LF, the form feed, or the place behind the text.
   Returns 1 after the last paragraph, 0 if more follow, -1 if reading had to stop. */
static int read_paragraph(Reader *reader, uint32_t *place) {
    Paragraph heading;
    uint32_t at = *place;
    int finished = 0;
    memset(&heading, 0, sizeof heading);
    reader->text_length = reader->run_count = 0;
    for (;;) {
        const uint8_t *byte;
        int letter;
        if (at == reader->text_end) {
            heading.paragraph_format = format_at(&reader->paragraphs, at);
            finished = 1;
            break;
        }
        byte = window_bytes(&reader->text_window, at, 1);
        if (!byte) {
            reader->problem = "The file couldn't be read to the end.";
            return -1;
        }
        letter = byte[0];
        if (letter == '\r' && at + 1 < reader->text_end &&
            (byte = window_bytes(&reader->text_window, at + 1, 1)) != NULL && byte[0] == '\n') {
            heading.mark_format = format_at(&reader->letters, at);
            heading.paragraph_format = format_at(&reader->paragraphs, at + 1);
            at += 2;
            break;
        }
        if (!add_letter(reader, (uint8_t)letter, format_at(&reader->letters, at))) {
            reader->problem = no_memory;
            return -1;
        }
        ++at;
        if (letter == LETTER_BREAK) {
            heading.paragraph_format = format_at(&reader->paragraphs, at - 1);
            heading.section = section_ending_at(reader, at);
            break;
        }
    }
    heading.text_length = (uint32_t)reader->text_length;
    heading.run_count = (uint16_t)reader->run_count;
    if (!document_add(reader->document, &heading, reader->runs, reader->text)) {
        reader->problem = no_memory;
        return -1;
    }
    *place = at;
    return finished;
}

/* Takes the paragraph with this number out of the list. */
static void remove_paragraph(Document *document, size_t number) {
    memory_free(document->paragraphs[number]);
    --document->paragraph_count;
    memmove(document->paragraphs + number, document->paragraphs + number + 1,
            (document->paragraph_count - number) * sizeof *document->paragraphs);
}

/* Word ends its last section with a break too, and an empty paragraph after it. Without them the
   user can go on typing at the end in the same section; saving puts them back. */
static void take_closing_break(Document *document, size_t main_paragraphs) {
    Paragraph *last;
    LetterRun *runs;
    char *text;
    if (main_paragraphs < 2) return;
    last = document->paragraphs[main_paragraphs - 2];
    if (document->paragraphs[main_paragraphs - 1]->text_length || !last->section) return;
    document->final_section = last->section;
    last->section = 0;
    /* The break letter is one byte. Its format goes to the mark that takes its place. */
    runs = (LetterRun *)(last + 1);
    text = (char *)(runs + last->run_count);
    last->mark_format = runs[last->run_count - 1].format;
    --last->text_length;
    if (--runs[last->run_count - 1].length == 0) {
        /* The text starts right after the runs, so it moves up. */
        --last->run_count;
        memmove(runs + last->run_count, text, last->text_length);
    }
    remove_paragraph(document, main_paragraphs - 1);
}

/* Reads all text, then puts the document's end right. */
static int read_text(Reader *reader) {
    Document *document = reader->document;
    uint32_t place = PAGE_SIZE;
    int finished = 0;
    const uint8_t *ending;
    while (!finished) {
        if (reader->notes_start && place == reader->notes_start) reader->main_paragraphs = document->paragraph_count;
        finished = read_paragraph(reader, &place);
        if (finished < 0) return 0;
    }
    if (reader->letter_window.failed || reader->paragraph_window.failed) note_loss(reader, lost_formatting);
    /* The CR LF at the end of the last footnote closes it; no new paragraph starts there. */
    if (number16(reader->header + HEADER_NOTE_PAGE) != number16(reader->header + HEADER_BOOKMARK_PAGE) &&
        document->paragraph_count > 1 && !document->paragraphs[document->paragraph_count - 1]->text_length) {
        ending = window_bytes(&reader->text_window, reader->text_end - 2, 2);
        if (ending && ending[0] == '\r' && ending[1] == '\n') remove_paragraph(document, document->paragraph_count - 1);
    }
    if (!reader->main_paragraphs || reader->main_paragraphs > document->paragraph_count)
        reader->main_paragraphs = document->paragraph_count;
    /* The last section can end with the text itself, without a break. */
    if (reader->section_count && reader->sections[reader->section_count - 1].end == reader->text_end) {
        const Paragraph *last = document->paragraphs[document->paragraph_count - 1];
        if (last->text_length || document->paragraph_count == 1 ||
            !document->paragraphs[document->paragraph_count - 2]->section)
            document->final_section = (uint16_t)(reader->sections[reader->section_count - 1].format + 1);
    }
    take_closing_break(document, reader->main_paragraphs);
    return 1;
}

/* ---- The file as a whole ---- */

/* Why this file can't be opened as a document, or NULL if it can. */
static const char *refusal(const Reader *reader) {
    const uint8_t *header = reader->header;
    const unsigned identity = number16(header + HEADER_IDENTITY);
    if (identity != 0xBE31 && identity != 0xBE32) return "This is not a Word for DOS document.";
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

/* Reads the header page and the file's size. */
static int read_header(Reader *reader, int file) {
    long size;
    if (read(file, reader->header, PAGE_SIZE) != PAGE_SIZE) {
        reader->problem = "This is not a Word for DOS document.";
        return 0;
    }
    size = (long)lseek(file, 0, SEEK_END);
    if (size < 0) {
        reader->problem = "The file couldn't be read.";
        return 0;
    }
    reader->file_size = (uint32_t)size;
    reader->text_end = number32(reader->header + HEADER_TEXT_END);
    reader->problem = refusal(reader);
    return !reader->problem;
}

/* Reads everything after the header. */
static int read_document(Reader *reader, int file) {
    Document *document = reader->document;
    const uint32_t letter_page = (reader->text_end + PAGE_SIZE - 1) / PAGE_SIZE;
    const uint32_t paragraph_page = number16(reader->header + HEADER_PARAGRAPH_PAGE);
    const uint32_t note_page = number16(reader->header + HEADER_NOTE_PAGE);
    const unsigned code_page = number16(reader->header + HEADER_CODE_PAGE);
    reader->text_window.file = reader->letter_window.file = reader->paragraph_window.file = file;
    if (!document->letter_formats.count || !document->paragraph_formats.count || !document->section_formats.count) {
        reader->problem = no_memory;
        return 0;
    }
    if (code_page == 850) document->code_page = 850;
    else if (code_page && code_page != 437) note_loss(reader, "The document's letters belong to an unknown code page.");
    open_runs(reader, &reader->letters, &reader->letter_window, &document->letter_formats,
              letter_page, paragraph_page, reader->text_end);
    /* The last paragraph's mark isn't stored, but its format covers one place past the text. */
    open_runs(reader, &reader->paragraphs, &reader->paragraph_window, &document->paragraph_formats,
              paragraph_page, note_page, reader->text_end + 1);
    read_sections(reader);
    find_notes(reader);
    if (reader->problem) return 0;
    reader->text_window.failed = 0; /* A damaged table doesn't make the text unreadable. */
    return read_text(reader);
}

int word_read(Document *document, const char *path, const char **problem) {
    Reader *reader;
    int file, done;
    document_begin(document);
    reader = memory_resize(NULL, sizeof *reader);
    if (!reader) {
        *problem = no_memory;
        document_free(document);
        return 0;
    }
    memset(reader, 0, sizeof *reader);
    reader->document = document;
    file = open(path, O_RDONLY | O_BINARY);
    if (file >= 0) {
        done = read_header(reader, file) && read_document(reader, file);
        close(file);
    } else {
        reader->problem = "The file couldn't be opened.";
        done = 0;
    }
    if (!done) {
        *problem = reader->problem;
        document_free(document);
    }
    memory_free(reader->text);
    memory_free(reader->runs);
    memory_free(reader->sections);
    memory_free(reader);
    return done;
}
