/* Reads a Word for DOS file piece by piece: the text and its two format tables side by side,
 * each through a small window, so that the file is never in memory as a whole.
 * Facts and sources: docs/reference/word-doc-format/README.md */
#include "word_file.h"
#include "word_parts.h"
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

enum { LONGEST_RUN = 65535 };

static const char no_memory[] = "There isn't enough memory to open this document.";
static const char lost_formatting[] = "Some of the formatting in the file is damaged.";
static const char lost_sections[] = "The list of sections in the file is damaged.";
static const char unknown_parts[] = "The file has parts that Electric Platen doesn't know.";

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
    /* The paragraph being put together. */
    char *text;
    size_t text_length, text_room;
    LetterRun *runs;
    size_t run_count, run_room;
} Reader;

const uint8_t *window_bytes(Window *window, uint32_t place, size_t length) {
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
    const size_t length = page[place];
    unsigned run;
    if (length != POSITIONED_LENGTH || place + 1 + POSITIONED_SIZE > PAGE_SIZE - 1) return length;
    for (run = 0; run < run_count; ++run) {
        const size_t other = 4 + (size_t)number16(page + 8 + 6 * run);
        if (other > place && other < place + 1 + POSITIONED_SIZE) return length;
    }
    return POSITIONED_SIZE;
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

/* ---- Sections ---- */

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
    Paragraph heading, *paragraph;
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
    paragraph = paragraph_new(&heading, NULL, reader->runs, reader->text);
    if (!paragraph || !document_replace(reader->document, reader->document->paragraph_count, 0, NULL, 1, &paragraph)) {
        memory_free(paragraph);
        reader->problem = no_memory;
        return -1;
    }
    *place = at;
    return finished;
}

/* Takes the paragraph with this number out of the document. */
static void remove_paragraph(Document *document, size_t number) {
    Paragraph *removed;
    document_replace(document, number, 1, &removed, 0, NULL);
    memory_free(removed);
}

/* How many paragraphs come before the first footnote's text. */
static size_t main_paragraphs(const Document *document) {
    size_t number = 0;
    while (number < document->paragraph_count && !has_link(document->paragraphs[number], NOTE_TEXT)) ++number;
    return number;
}

/* Word ends its last section with a break too, and an empty paragraph after it. Without them the
   user can go on typing at the end in the same section; saving puts them back.
   Returns 0 when there is no memory. */
static int take_closing_break(Document *document) {
    const size_t main_end = main_paragraphs(document);
    const Paragraph *behind;
    Paragraph *last, *fresh, heading;
    const LetterRun *final_run;
    if (main_end < 2) return 1;
    behind = document->paragraphs[main_end - 1];
    last = document->paragraphs[main_end - 2];
    if (behind->text_length || behind->link_count || !last->section) return 1;
    /* A link behind the break would have no place any more. */
    if (last->link_count && paragraph_links(last)[last->link_count - 1].place >= last->text_length) return 1;
    /* The break letter is one byte. Its format goes to the mark that takes its place. */
    final_run = paragraph_runs(last) + last->run_count - 1;
    heading = *last;
    heading.section = 0;
    heading.mark_format = final_run->format;
    --heading.text_length;
    if (final_run->length == 1) --heading.run_count;
    fresh = paragraph_new(&heading, paragraph_links(last), paragraph_runs(last), paragraph_text(last));
    if (!fresh) return 0;
    if (final_run->length > 1) --((LetterRun *)paragraph_runs(fresh))[heading.run_count - 1].length;
    document->final_section = last->section;
    document->closing_mark_format = behind->mark_format;
    document->closing_paragraph_format = behind->paragraph_format;
    document->paragraphs[main_end - 2] = fresh;
    memory_free(last);
    remove_paragraph(document, main_end - 1);
    return 1;
}

/* Reads all text, then puts the document's end right. */
static int read_text(Reader *reader) {
    Document *document = reader->document;
    uint32_t place = PAGE_SIZE;
    int finished = 0;
    const uint8_t *ending;
    const Paragraph *last;
    const char *lost;
    while (!finished) {
        finished = read_paragraph(reader, &place);
        if (finished < 0) return 0;
    }
    if (reader->letter_window.failed || reader->paragraph_window.failed) note_loss(reader, lost_formatting);
    lost = word_read_links(document, &reader->text_window, reader->header, reader->file_size);
    if (lost) note_loss(reader, lost);
    /* The CR LF at the end of the last footnote closes it; no new paragraph starts there. */
    last = document->paragraphs[document->paragraph_count - 1];
    if (number16(reader->header + HEADER_NOTE_PAGE) != number16(reader->header + HEADER_BOOKMARK_PAGE) &&
        document->paragraph_count > 1 && !last->text_length && !last->link_count) {
        ending = window_bytes(&reader->text_window, reader->text_end - 2, 2);
        if (ending && ending[0] == '\r' && ending[1] == '\n') remove_paragraph(document, document->paragraph_count - 1);
    }
    /* The last section can end with the text itself, without a break. */
    if (reader->section_count && reader->sections[reader->section_count - 1].end == reader->text_end) {
        last = document->paragraphs[document->paragraph_count - 1];
        if (last->text_length || document->paragraph_count == 1 ||
            !document->paragraphs[document->paragraph_count - 2]->section)
            document->final_section = (uint16_t)(reader->sections[reader->section_count - 1].format + 1);
    }
    if (!take_closing_break(document)) {
        reader->problem = no_memory;
        return 0;
    }
    return 1;
}

/* ---- The file as a whole ---- */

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

/* Reads the summary: title, author, dates and so on. It is kept as it is, if its places are sound. */
static void read_summary(Reader *reader) {
    const uint32_t start = number16(reader->header + HEADER_SUMMARY_PAGE) * (uint32_t)PAGE_SIZE;
    const uint32_t end = number16(reader->header + HEADER_PAGE_COUNT) * (uint32_t)PAGE_SIZE;
    const uint32_t size = end - start;
    Document *document = reader->document;
    const uint8_t *bytes;
    unsigned value;
    if (start == end) return;
    if (start > end || end > reader->file_size || size > WINDOW_SIZE ||
        !(bytes = window_bytes(&reader->text_window, start, size))) {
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

/* Reads everything after the header. */
static int read_document(Reader *reader, int file) {
    Document *document = reader->document;
    const uint32_t letter_page = (reader->text_end + PAGE_SIZE - 1) / PAGE_SIZE;
    const uint32_t paragraph_page = number16(reader->header + HEADER_PARAGRAPH_PAGE);
    const uint32_t note_page = number16(reader->header + HEADER_NOTE_PAGE);
    reader->text_window.file = reader->letter_window.file = reader->paragraph_window.file = file;
    if (!document->letter_formats.count || !document->paragraph_formats.count || !document->section_formats.count || !document->names.count) {
        reader->problem = no_memory;
        return 0;
    }
    read_details(reader);
    open_runs(reader, &reader->letters, &reader->letter_window, &document->letter_formats,
              letter_page, paragraph_page, reader->text_end);
    /* The last paragraph's mark isn't stored, but its format covers one place past the text. */
    open_runs(reader, &reader->paragraphs, &reader->paragraph_window, &document->paragraph_formats,
              paragraph_page, note_page, reader->text_end + 1);
    read_sections(reader);
    read_summary(reader);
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
