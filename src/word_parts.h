#ifndef EP_WORD_PARTS_H
#define EP_WORD_PARTS_H
/* What the files that read and write Word documents share. Not for the rest of the program. */
#include "document.h"

/* A Word file is made of 128-byte pages: a header page, the text, letter formats, paragraph formats,
   then a few tables. The header gives the page where each of them starts. */
enum { PAGE_SIZE = 128, WINDOW_SIZE = 2048 };
#define NO_SECTION_FORMAT 0xFFFFFFFFu

/* Places in the header page. The name in the format documents stands beside each. */
enum {
    HEADER_IDENTITY = 0,         /* wIdent */
    HEADER_FILE_TYPE = 2,        /* dty: 0 is a document */
    HEADER_TOOL = 4,             /* wTool */
    HEADER_PIECES = 6,           /* Four numbers that only files saved in pieces have */
    HEADER_TEXT_END = 14,        /* fcMac */
    HEADER_PARAGRAPH_PAGE = 18,  /* pnPara */
    HEADER_NOTE_PAGE = 20,       /* pnFntb */
    HEADER_BOOKMARK_PAGE = 22,   /* pnBkmk */
    HEADER_SECTION_PAGE = 24,    /* pnSetb */
    HEADER_AFTER_SECTIONS = 26,  /* pnBftb */
    HEADER_SUMMARY_PAGE = 28,    /* pnSumd */
    HEADER_STYLE_SHEET = 30,     /* szSsht */
    HEADER_WRITE_PAGES = 96,     /* pnMac in a Write file, 0 in Word's */
    HEADER_PRINTER = 98,         /* rgchPrtNm */
    HEADER_PAGE_COUNT = 106,     /* pnMac */
    HEADER_OPTIONS = 108,        /* dop */
    HEADER_VERSION = 116,
    HEADER_AUTOSAVE = 117,       /* Bit 1: saved in pieces */
    HEADER_BOOKMARKS_END = 120,
    HEADER_AUTOSAVE_NAMES = 122,
    HEADER_CODE_PAGE = 126
};
enum { WORD_IDENTITY = 0xBE31, WORD_IDENTITY_LINKED = 0xBE32, WORD_TOOL = 0xAB00 };

/* The summary starts with the places of nine values, counted from its own start; the ninth is the
   length of the text. Two more bytes hold the centuries of the dates. */
enum { SUMMARY_VALUES = 9, SUMMARY_HEADING = 20 };

/* Word gives 102 as the length of a positioned paragraph's format, but stores 108 bytes. */
enum { POSITIONED_LENGTH = 102, POSITIONED_SIZE = 108 };

/* A view of a few KB of an open file that moves along with the reading. */
typedef struct {
    int file;         /* The system's number for the open file. */
    uint32_t start;   /* Place in the file of the first byte. */
    size_t length;    /* How many bytes are valid. */
    int failed;       /* 1 after a read that didn't work. */
    uint8_t bytes[WINDOW_SIZE];
} Window;

static inline unsigned number16(const uint8_t *bytes) { return bytes[0] | (unsigned)bytes[1] << 8; }
static inline uint32_t number32(const uint8_t *bytes) { return number16(bytes) | (uint32_t)number16(bytes + 2) << 16; }
static inline void put16(uint8_t *bytes, unsigned value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}
static inline void put32(uint8_t *bytes, uint32_t value) {
    put16(bytes, (unsigned)(value & 0xFFFF));
    put16(bytes + 2, (unsigned)(value >> 16));
}

/* Word counts letters where we count bytes of UTF-8. */
static inline uint32_t letters_in(const char *text, size_t length) {
    uint32_t letters = 0;
    size_t place;
    for (place = 0; place < length; ++place) letters += ((uint8_t)text[place] & 0xC0) != 0x80;
    return letters;
}
static inline int has_link(const Paragraph *paragraph, unsigned kind) {
    const Link *link = paragraph_links(paragraph);
    unsigned number;
    for (number = 0; number < paragraph->link_count; ++number)
        if (link[number].kind == kind) return 1;
    return 0;
}

/* `length` bytes (at most WINDOW_SIZE) of the file from `place`, or NULL if they can't be read. */
const uint8_t *window_bytes(Window *window, uint32_t place, size_t length);

/* Reads footnote links, bookmarks and sequences into a document whose text was just read, with every
   paragraph still as stored. Returns why some of them were lost, or NULL. */
const char *word_read_links(Document *document, Window *window, const uint8_t *header, uint32_t file_size);
#endif
