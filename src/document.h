#ifndef EP_DOCUMENT_H
#define EP_DOCUMENT_H
/* A document in memory, kept small enough for a DOS PC.
 *
 * Text is UTF-8, so an ordinary letter takes one byte. Positions in a paragraph count bytes.
 * Formatting is Word's own bytes: each different one is kept once, in a table, and used by its
 * number. A paragraph names a format for each stretch of letters, not for each letter.
 * Everything about a paragraph is in one block of memory: the record, its links, its runs, then its
 * text. A block is never changed once it is in the document: an edit makes a new one in its place,
 * and undo keeps the old one. */
#include <stddef.h>
#include <stdint.h>

/* Each different format once. Number 0 is empty: Word's default formatting. */
typedef struct {
    uint8_t *bytes;    /* For each format its length, then its bytes. */
    size_t bytes_used, bytes_room;
    uint32_t *places;  /* Where each format begins in `bytes`. */
    size_t count, places_room;
} FormatTable;

/* Letters side by side with the same formatting. A longer stretch takes several runs. */
typedef struct {
    uint16_t length; /* In bytes of text. */
    uint16_t format; /* Number in Document.letter_formats. */
} LetterRun;

/* A place in a paragraph's text that something else in the document refers to. */
enum { BOOKMARK_START, BOOKMARK_END, NOTE_NUMBER, NOTE_TEXT, SEQUENCE_MARK, SEQUENCE_REFERENCE };
typedef struct {
    uint32_t place;  /* In bytes of text; the end of the text is allowed. */
    uint8_t kind;    /* NOTE_NUMBER is a footnote's number in the main text. NOTE_TEXT stands at place 0
                        of the first paragraph of that footnote. Both are in the same order. */
    uint8_t action;  /* SEQUENCE_MARK: what it does to the numbering. */
    uint16_t name;   /* Number in Document.names of a bookmark or sequence; else 0. */
    uint16_t value;  /* SEQUENCE_MARK: its number. SEQUENCE_REFERENCE: the bookmark's name. */
} Link;

typedef struct {
    uint32_t text_length; /* In bytes. The text isn't closed with a zero. */
    uint16_t link_count;
    uint16_t run_count;
    uint16_t paragraph_format; /* Number in Document.paragraph_formats. */
    uint16_t mark_format;      /* Letter format of the paragraph's end mark; 0 if a break ends it. */
    uint16_t section;          /* 1 + a number in Document.section_formats if a section ends here, else 0. */
} Paragraph;

typedef struct {
    Paragraph **paragraphs; /* Always at least one. */
    size_t paragraph_count, paragraph_room;
    FormatTable letter_formats, paragraph_formats, section_formats;
    uint16_t final_section;  /* The last section's format, as in Paragraph.section; 0 if it has none. */
    int code_page;           /* 437 or 850; 0 in a file means 437 too. */
    const char *cannot_save; /* Why saving would lose something, or NULL. */
    FormatTable names;       /* Of bookmarks and sequences, in the code page's bytes. Number 0 is no name. */
    /* The formats of the empty paragraph that Word writes after the last section's break. */
    uint16_t closing_mark_format, closing_paragraph_format;
    /* What else a Word file says about its document, in Word's own bytes. */
    char style_sheet[66], printer[8];
    uint8_t options[8];      /* Revision marks, widow control, default tab width and so on. */
    uint8_t autosave_flags;
    uint8_t *summary;        /* Title, author and so on; NULL if there is none. */
    uint32_t summary_size;
} Document;

/* A place in the document's text, between two letters. */
typedef struct { size_t paragraph, place; } TextPlace;

/* Letters inside a paragraph with a meaning of their own, as Word stores them. LETTER_BREAK (a page or
   section break) can only be a paragraph's last letter, and then stands in place of its end mark. */
enum { LETTER_TAB = 9, LETTER_NEW_LINE = 11, LETTER_BREAK = 12, LETTER_COLUMN_BREAK = 14, LETTER_SOFT_HYPHEN = 31 };

static inline const Link *paragraph_links(const Paragraph *paragraph) { return (const Link *)(paragraph + 1); }
static inline const LetterRun *paragraph_runs(const Paragraph *paragraph) {
    return (const LetterRun *)(paragraph_links(paragraph) + paragraph->link_count);
}
static inline const char *paragraph_text(const Paragraph *paragraph) {
    return (const char *)(paragraph_runs(paragraph) + paragraph->run_count);
}

void document_begin(Document *document); /* Empty, without any paragraph yet. */
void document_free(Document *document);
/* Makes a paragraph that isn't in the document yet, or NULL when there is no memory.
   `heading` holds everything but the links, the runs and the text. Give it back with memory_free(). */
Paragraph *paragraph_new(const Paragraph *heading, const Link *links, const LetterRun *runs, const char *text);
size_t paragraph_size(const Paragraph *paragraph); /* The bytes its block takes. */
int paragraph_ends_in_break(const Paragraph *paragraph); /* 1 if its last letter is LETTER_BREAK. */
/* Puts `added` new paragraphs in the place of `removed` old ones, from number `first` on. The old ones go
   into the list `old` (room for `removed`), and belong to the caller then. Returns 0 when there is
   no memory; the document is unchanged then. Never needs memory if `added` is at most `removed`. */
int document_replace(Document *document, size_t first, size_t removed, Paragraph **old,
                     size_t added, Paragraph *const *fresh);

/* The number of a format, added if it is new; -1 when there is no memory or no number left. */
int format_number(FormatTable *table, const uint8_t *bytes, size_t length);
/* A format's bytes. Word leaves out bytes at the end that have their default value. */
const uint8_t *format_bytes(const FormatTable *table, unsigned number, size_t *length);

/* The letter at a place in UTF-8 text, and how many bytes it takes (at least 1). */
uint32_t letter_at(const char *text, size_t length, size_t place, size_t *size);
/* Writes one letter as UTF-8 into up to 4 bytes; returns how many. */
size_t put_letter(char *text, uint32_t letter);

/* What a letter's formatting asks of the screen. */
enum { LOOK_BOLD = 1, LOOK_ITALIC = 2, LOOK_UNDERLINE = 4, LOOK_STRIKE = 8, LOOK_HIDDEN = 16, LOOK_CAPITALS_OR_RAISED = 32 };
unsigned letter_look(const Document *document, unsigned letter_format);
#endif
