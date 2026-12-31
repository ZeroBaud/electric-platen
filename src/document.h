#ifndef EP_DOCUMENT_H
#define EP_DOCUMENT_H
/* A document that stays on disk. Its text is a list of pieces, each a stretch of an opened file or of
 * the scratch file. Text is never changed or moved: an edit changes the list.
 *
 * The text is as Word has it: one byte per letter in the document's code page, CR LF at a paragraph's end, and
 * a form feed for a page or section break, which ends its paragraph too. A place counts bytes from the
 * start of the text. No place lies between a CR and its LF. */
#include <stddef.h>
#include <stdint.h>
#include "formats.h"

enum { LETTER_TAB = 9, LETTER_LF = 10, LETTER_NEW_LINE = 11, LETTER_BREAK = 12, LETTER_CR = 13, LETTER_COLUMN_BREAK = 14,
       LETTER_SOFT_HYPHEN = 31 };

typedef struct {
    uint32_t place, length;  /* In the file `source`. */
    /* Of scratch text: format numbers. Of a file's text: numbers of changes; the format itself is
       looked up in the file. */
    uint16_t letters, paragraphs;
    uint16_t source;
} Piece;

/* What else points at a place in the text, in the order of the places. */
enum { BOOKMARK_START, BOOKMARK_END, NOTE_NUMBER, NOTE_TEXT, SEQUENCE_MARK, SEQUENCE_REFERENCE,
       SECTION_END /* Just behind the break; `value` is the section's format. */ };
typedef struct {
    uint32_t place;
    uint16_t name, value;
    uint8_t kind, action;
} Link;

/* How a plain text is saved; 0 for a Word document. */
enum { PLAIN_TEXT = 1, TEXT_IS_UTF8 = 2 /* else the document's code page */, TEXT_ENDS_IN_LF = 4 /* else CR LF */,
       TEXT_HAS_MARK = 8 /* Begins with the mark of UTF-8. */,
       TEXT_LOST_LETTERS = 16 /* Some show as ?, so not even the text may be saved. */,
       TEXT_FROM_WORD = 32 /* A Word document that was saved as text: it keeps its looks while it is open. */ };

/* Where a Word file keeps its formats, so that they can be looked up when needed. */
typedef struct {
    uint32_t text_end;                                       /* Place in the file just behind the text. */
    uint32_t first_page[2], after_pages[2];                  /* For letters and paragraphs, in pages of 128 bytes. */
} FormatPlaces;

typedef struct { uint32_t place; uint32_t length; uint16_t count; } PieceBlock; /* A page of pieces in the scratch file. */

typedef struct {
    PieceBlock *blocks;        /* In the order of the text. */
    size_t block_count, block_room;
    size_t near_block;         /* Where the last edit was, and where that block starts: finding a place begins there. */
    uint32_t near_start;
    uint32_t length;           /* Of all text, in bytes. */
    uint32_t main_end;         /* Where the footnotes' texts begin, or `length`. */
    /* If the last section has a format, Word closes it with a break and an empty paragraph, and that break
       isn't in the text. 1 + the section's format, or 0; then the formats of the empty paragraph's mark. */
    uint16_t final_section, closing_mark_format, closing_paragraph_format;
    uint16_t last_paragraph_format, last_mark_format; /* Of the last paragraph, whose mark isn't in the text. */
    uint16_t files;                 /* A bit for each file that pieces came from; the document keeps them open. */
    Link *links;
    size_t link_count, link_room;
    unsigned section_ends;     /* How many of the links end a section. */
    int code_page;             /* 437 or 850; 0 in a file means 437 too. */
    uint8_t text_form;         /* PLAIN_TEXT and more, or 0. */
    const char *cannot_save;   /* Why saving would lose something, or NULL. */
    char style_sheet[66], printer[8];
    uint16_t shown_sheet;      /* The number of the sheet that is applied (styles.h), or 0. */
    uint8_t options[8], autosave_flags;
    uint8_t *summary;
    size_t summary_size;
} Document;

int document_begin(Document *document); /* Empty text. 0 without memory. */
void document_free(Document *document);

/* ---- Reading ---- */
typedef struct {
    const Document *document;
    uint32_t piece_start;
    Piece piece;
    size_t block, number;      /* Where that piece stands in the list. */
    /* The formats found last, and up to where in the text they hold. */
    uint32_t letters_until, paragraphs_until, letters_from, paragraphs_from;
    uint16_t letter_format, paragraph_format;
    /* The bytes around the last place, where they lie in the store's memory: right as long as `emptied` is store_emptied. */
    const uint8_t *bytes;
    unsigned emptied;
    size_t byte_count;
    uint32_t bytes_from, found_start, found_next; /* The last two are the paragraph found last. */
    uint32_t format_from, format_until; /* Paragraph format range, forgotten by reader_begin. */
    unsigned found_format; /* Format of that whole paragraph, not an individual piece. */
} TextReader;
void reader_begin(TextReader *reader, const Document *document, uint32_t place);
/* The byte at a place, or -1 behind the end or after a disk error. Quick for neighbouring places, either way. */
int text_byte(TextReader *reader, uint32_t place);
/* The same for as many bytes as are at hand, at least one: faster for going through a text. They are good until the
   reader is used again, or anything else is read from a file. Returns NULL behind the end or after a disk error. */
const uint8_t *text_run(TextReader *reader, uint32_t place, unsigned *count);
/* The formats stored for a place; `*until` (may be NULL) is how far the same one is known to go on. */
unsigned letter_format_at(TextReader *reader, uint32_t place, uint32_t *until);
unsigned paragraph_format_at(TextReader *reader, uint32_t place, uint32_t *until);
/* Copies up to `length` bytes that lie side by side; returns how many, 0 at the end. */
size_t text_copy(TextReader *reader, uint32_t place, uint8_t *bytes, size_t length);

/* Where the paragraph around a place starts. */
uint32_t paragraph_start(TextReader *reader, uint32_t place);
/* The same, but looks at most so many bytes back; returns 0xFFFFFFFF if it starts before that. */
uint32_t paragraph_start_near(TextReader *reader, uint32_t place, uint32_t most);
/* Just before the CR or the break, or the end of the text. */
uint32_t paragraph_end(TextReader *reader, uint32_t place);
/* Behind the mark or break: where the next one starts, or the end of the text. */
uint32_t paragraph_next(TextReader *reader, uint32_t place);
unsigned format_of_paragraph(TextReader *reader, uint32_t place); /* The number of the format of the paragraph around a place. */
/* The same, and where a paragraph starts up to which all have it. Seldom reads the text: that would take a disk access for each page. */
unsigned format_of_paragraphs(TextReader *reader, uint32_t place, uint32_t *until);

/* ---- Changing ---- */
typedef struct { uint32_t place, count; } StoredList; /* Pieces or links in the scratch file. */

typedef struct BlockWriter BlockWriter; /* New pages of pieces being filled: see document.c. */
/* Pieces to put into a document: some from memory, then a stored list, then one more. */
typedef struct {
    const Piece *first;
    size_t first_count;
    StoredList list;
    int (*fill)(void *context, BlockWriter *writer); /* If set, gives the pieces with pieces_add() instead of the list. 0 to give up. */
    void *context;
    Piece last;          /* Left out if its length is 0. */
} PieceSource;

/* Puts pieces in the place of the text from `from` to `to`, and keeps the files they come from open as long as the
   document lives. The list only; links and `main_end` stay as they are. Readers must begin again.
   Returns 0, with nothing changed, if there is no room. */
int pieces_put(Document *document, uint32_t from, uint32_t to, const PieceSource *source);
int pieces_add(BlockWriter *writer, const Piece *piece); /* Only for PieceSource.fill. Returns 0 without room. */
int pieces_replace(Document *document, uint32_t from, uint32_t to, const Piece *pieces, size_t count); /* The same from memory. */
/* Calls `take` with each piece between two places, cut to them. Stops when it returns 0, and returns that. */
int pieces_between(const Document *document, uint32_t from, uint32_t to, int (*take)(void *context, const Piece *piece), void *context);

/* 1 if a paragraph starts at a place. Looks only at the bytes before it. */
int starts_paragraph(TextReader *reader, uint32_t place);

int document_has_notes(const Document *document); /* 1 if there are footnotes or annotations. */
int document_add_link(Document *document, Link link); /* Behind those at the same place. 0 without memory. */
size_t first_link_from(const Document *document, uint32_t place); /* The number of the first link at or behind a place. */

/* Files a document's pieces come from keep their format places here, by the file's number. */
void format_places_set(int file, const FormatPlaces *places);
const FormatPlaces *format_places(int file);
/* The number of the format a Word file stores for a place in it, and the stretch it holds for, as places in the
   file. Damage gives default formatting for that stretch, and sets the mark that format_damage() takes away. */
unsigned stored_format(int file, int table, uint32_t place, uint32_t *from, uint32_t *until);

/* Goes through a table in the order of the text, from one stretch with the same format to the next. Far quicker than asking for each place. */
typedef struct {
    int file, table;
    uint32_t from, until;    /* The present stretch, as places in the file. */
    uint32_t limit;          /* A run that goes on behind this is a stretch of its own. */
    uint32_t page;           /* The one in `bytes`. */
    unsigned format, run, count; /* The last two: the next run on that page, and how many it has. */
    uint8_t bytes[128];
} StoredRuns;
void runs_begin(StoredRuns *runs, int file, int table, uint32_t place, uint32_t limit); /* There is no stretch before runs_next(). */
void runs_next(StoredRuns *runs);
int format_damage(void);
#endif
