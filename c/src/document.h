#ifndef EP_DOCUMENT_H
#define EP_DOCUMENT_H
/* A document in memory, kept small enough for a DOS PC.
 *
 * Text is UTF-8, so an ordinary letter takes one byte. Positions in a paragraph count bytes.
 * Formatting is Word's own bytes: each different one is kept once, in a table, and used by its
 * number. A paragraph names a format for each stretch of letters, not for each letter.
 * Everything about a paragraph is in one block of memory: the record, its runs, then its text. */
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

typedef struct {
    uint32_t text_length; /* In bytes. The text isn't closed with a zero. */
    uint16_t run_count;
    uint16_t paragraph_format; /* Number in Document.paragraph_formats. */
    uint16_t mark_format;      /* Letter format of the paragraph's end mark. */
    uint16_t section;          /* 1 + a number in Document.section_formats if a section ends here, else 0. */
} Paragraph;

typedef struct {
    Paragraph **paragraphs; /* Always at least one. */
    size_t paragraph_count, paragraph_room;
    FormatTable letter_formats, paragraph_formats, section_formats;
    uint16_t final_section;  /* The last section's format, as in Paragraph.section; 0 if it has none. */
    int code_page;
    const char *cannot_save; /* Why saving would lose something, or NULL. */
} Document;

/* Letters inside a paragraph with a meaning of their own, as Word stores them. */
enum { LETTER_TAB = 9, LETTER_NEW_LINE = 11, LETTER_BREAK = 12, LETTER_COLUMN_BREAK = 14, LETTER_SOFT_HYPHEN = 31 };

static inline const LetterRun *paragraph_runs(const Paragraph *paragraph) { return (const LetterRun *)(paragraph + 1); }
static inline const char *paragraph_text(const Paragraph *paragraph) {
    return (const char *)(paragraph_runs(paragraph) + paragraph->run_count);
}

void document_begin(Document *document); /* Empty, without any paragraph yet. */
void document_free(Document *document);
/* Adds a paragraph at the end; returns 0 when there is no memory. `heading` holds everything but the two lists. */
int document_add(Document *document, const Paragraph *heading, const LetterRun *runs, const char *text);

/* The number of a format, added if it is new; -1 when there is no memory or no number left. */
int format_number(FormatTable *table, const uint8_t *bytes, size_t length);
/* A format's bytes. Word leaves out bytes at the end that have their default value. */
const uint8_t *format_bytes(const FormatTable *table, unsigned number, size_t *length);

/* The letter at a place in UTF-8 text, and how many bytes it takes (at least 1). */
uint32_t letter_at(const char *text, size_t length, size_t place, size_t *size);
/* Writes one letter as UTF-8 into up to 4 bytes; returns how many. */
size_t put_letter(char *text, uint32_t letter);

/* What a letter's formatting asks of the screen. */
enum { LOOK_BOLD = 1, LOOK_ITALIC = 2, LOOK_UNDERLINE = 4, LOOK_STRIKE = 8, LOOK_HIDDEN = 16 };
unsigned letter_look(const Document *document, unsigned letter_format);
#endif
