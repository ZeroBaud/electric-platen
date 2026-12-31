#ifndef EP_PRINTER_CODES_H
#define EP_PRINTER_CODES_H
/* The codes that print with the chosen printer's own fonts. printers/README.md explains the rows of a description they come from.
   They are read when a job begins and given back at its end, as nothing else needs them. */
#include <stdint.h>

enum { LOOK_BOLD_CODE, LOOK_ITALIC_CODE, LOOK_UNDERLINE_CODE, LOOK_RAISED_CODE, LOOK_LOWERED_CODE, LOOK_CODES };
enum { MOST_CODE_BYTES = 12, CODE_LOW = 256, CODE_HIGH = 257 }; /* The last two stand for the bytes of a number. */

/* Some bytes to send. Without any the printer hasn't got that code. */
typedef struct {
    uint16_t bytes[MOST_CODE_BYTES]; /* 0 to 255, CODE_LOW or CODE_HIGH. */
    uint8_t count;
} PrinterCode;

typedef struct {
    PrinterCode begin, finish;
    PrinterCode look_begins[LOOK_CODES], look_ends[LOOK_CODES];
    PrinterCode place, line_height;
    uint16_t place_unit, line_unit;       /* Steps to an inch. */
    uint8_t place_font;                   /* The font that must be on to move the head, unless the one that is on has a place_unit of its own. */
    uint8_t first_letter, last_letter;    /* The bytes above 127 that the printer prints; both 0 if it takes only plain ASCII, */
    uint16_t code_page;                   /* and their code page. */
    int32_t left, top;                    /* Where the printer begins on the paper, in twips, */
    int32_t line_width;                   /* and how long a line can be from there, or 0 if that isn't known. */
    int fonts;
    struct PrinterFontCode {
        uint8_t number, prints_twice;
        uint16_t place_unit;              /* Steps to an inch of `place` while this font is on, or 0 if that isn't known. */
        PrinterCode select;
    } *font_codes;                        /* `fonts` of them. */
} PrinterCodes;

/* 1 if the chosen printer has codes, 0 if not, or -1 without the memory or the file to find out. Reads its description only once after it was chosen. */
int printer_has_codes(void);
/* Reads the codes of the chosen printer. Returns what is wrong, or NULL; only then they are to be freed. */
const char *printer_codes_read(PrinterCodes *codes);
void printer_codes_free(PrinterCodes *codes);
/* The select row for one of Word's font numbers, or for that of its stand-in. Never NULL for codes that were read. */
const struct PrinterFontCode *printer_font_code(const PrinterCodes *codes, int number);
#endif
