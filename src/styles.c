/* Looks up styles for the screen and for direct changes. */
#include "styles.h"
#include "memory.h"
#include "sections.h"
#include <string.h>

enum { NAMES_STYLE = 1, DIRECT_LETTERS = 6, DIRECT_PARAGRAPH = 108, LONGEST_FORMAT = 255 };
enum { LETTERS_OF_PARAGRAPH = FORMAT_TABLES }; /* A fourth kind of answer to remember. */

static StyleSheet **sheets;    /* Number 1 is the first. */
static size_t sheet_count, sheet_room;

/* Immutable format/style answers; styles_close forgets them before formats or sheets are replaced. */
typedef struct {
    uint16_t sheet, format; /* What was asked, */
    uint16_t shown;         /* and the format that it shows as. */
    uint8_t kind, is_used;
} Answer;
enum { ANSWERS = 128 };
static Answer answers[ANSWERS];
static unsigned closings; /* How often they were forgotten. */

unsigned styles_closings(void) { return closings; }

unsigned styles_add(StyleSheet *sheet) {
    size_t number;
    if (!sheet) return 0;
    for (number = 0; number < sheet_count; ++number)
        if (sheets[number] == sheet) {
            style_sheet_release(sheet);
            return (unsigned)number + 1;
        }
    if (sheet_count >= 2000 || !memory_grow((void **)&sheets, &sheet_room, sheet_count + 1, sizeof *sheets)) {
        style_sheet_release(sheet);
        return 0;
    }
    sheets[sheet_count++] = sheet;
    return (unsigned)sheet_count;
}

const StyleSheet *styles_sheet(unsigned number) { return number && number <= sheet_count ? sheets[number - 1] : NULL; }

void styles_close(void) {
    while (sheet_count) style_sheet_release(sheets[--sheet_count]);
    memory_free(sheets);
    sheets = NULL;
    sheet_room = 0;
    memset(answers, 0, sizeof answers);
    ++closings;
}

/* Adds the bytes that Word left out at a format's end, with their usual values. */
static size_t fill_up(int table, uint8_t *bytes, size_t length, size_t wanted) {
    for (; length < wanted; ++length) {
        if (table == LETTER_FORMATS) bytes[length] = length == 2 ? 24 : 0;
        else bytes[length] = (uint8_t)paragraph_usual_byte(length);
    }
    return length;
}

/* The style of one kind that a format's first byte names, or NULL. */
static const Style *named_style(const StyleSheet *sheet, int code, int kind) {
    const Style *style = style_find(sheet, code);
    return style && style_kind(code) == kind ? style : NULL;
}

/* Copies a letter style's looks. Only a format of one byte is known to be nothing but a name: longer ones can be fields. */
static size_t letters_by_style(const StyleSheet *sheet, uint8_t *bytes, size_t length) {
    const Style *style = length == 1 && (bytes[0] & NAMES_STYLE) ? named_style(sheet, bytes[0] >> 1, STYLE_OF_LETTERS) : NULL;
    const uint8_t *stored;
    if (!style) return length;
    stored = format_bytes(LETTER_FORMATS, style->letters, &length);
    memcpy(bytes, stored, length);
    if (length) bytes[0] = (uint8_t)(style->code * 2);
    return length;
}

/* The same for a paragraph. One without a format has the style Normal. Headings keep their own outline level. */
static size_t paragraph_by_style(const StyleSheet *sheet, uint8_t *bytes, size_t length) {
    enum { OUTLINE_LEVEL = 3 };
    const int has_level = length > OUTLINE_LEVEL, level = has_level ? bytes[OUTLINE_LEVEL] : 0;
    const Style *style = length && !(bytes[0] & NAMES_STYLE) ? NULL : named_style(sheet, length ? bytes[0] >> 1 : NORMAL_STYLE, STYLE_OF_PARAGRAPHS);
    const uint8_t *stored;
    if (!style) return length;
    stored = format_bytes(PARAGRAPH_FORMATS, style->layout, &length);
    memcpy(bytes, stored, length);
    length = fill_up(PARAGRAPH_FORMATS, bytes, length, has_level ? 4 : 3);
    bytes[0] = (uint8_t)(style->code * 2);
    bytes[2] = style->code;
    if (has_level) bytes[OUTLINE_LEVEL] = (uint8_t)level;
    return length;
}

/* The same for a section. */
static size_t section_by_style(const StyleSheet *sheet, uint8_t *bytes, size_t length) {
    const Style *style = length && (bytes[0] & NAMES_STYLE) ? named_style(sheet, bytes[0] >> 1, STYLE_OF_SECTIONS) : NULL;
    uint8_t section[SECTION_SIZE];
    const uint8_t *stored;
    size_t stored_length;
    if (!style) return length;
    stored = format_bytes(SECTION_FORMATS, style->layout, &stored_length);
    if (stored_length > SECTION_SIZE || (stored_length && (stored[0] & NAMES_STYLE))) return length;
    section_expand(section, stored, stored_length);
    section[0] = (uint8_t)(style->code * 2);
    memcpy(bytes, section, SECTION_SIZE);
    return SECTION_SIZE;
}

/* Finds the style behind a paragraph's format, whether it names it or was changed directly later. */
static unsigned find_paragraph_letters(const StyleSheet *sheet, const uint8_t *bytes, size_t length) {
    const Style *style = named_style(sheet, length ? bytes[0] >> 1 : NORMAL_STYLE, STYLE_OF_PARAGRAPHS);
    return style ? style->letters : 0;
}

/* Works out an answer that isn't remembered. */
static unsigned find_shown(int kind, const StyleSheet *sheet, unsigned format) {
    const int table = kind == LETTERS_OF_PARAGRAPH ? (int)PARAGRAPH_FORMATS : kind;
    uint8_t bytes[LONGEST_FORMAT];
    size_t length;
    const uint8_t *stored = format_bytes(table, format, &length);
    int number;
    if (kind == LETTERS_OF_PARAGRAPH) return find_paragraph_letters(sheet, stored, length);
    memcpy(bytes, stored, length);
    length = kind == LETTER_FORMATS ? letters_by_style(sheet, bytes, length) :
             kind == PARAGRAPH_FORMATS ? paragraph_by_style(sheet, bytes, length) : section_by_style(sheet, bytes, length);
    number = format_number(table, bytes, length);
    return number < 0 ? format : (unsigned)number;
}

/* Looks an answer up, or works it out and remembers it. */
static unsigned shown_format(int kind, unsigned sheet, unsigned format) {
    const StyleSheet *styles = styles_sheet(sheet);
    Answer *answer = &answers[(format * 4 + (unsigned)kind + sheet * 7) % ANSWERS];
    if (!styles) return kind == LETTERS_OF_PARAGRAPH ? 0 : format;
    if (!answer->is_used || answer->kind != kind || answer->sheet != sheet || answer->format != format) {
        answer->shown = (uint16_t)find_shown(kind, styles, format);
        answer->kind = (uint8_t)kind;
        answer->sheet = (uint16_t)sheet;
        answer->format = (uint16_t)format;
        answer->is_used = 1;
    }
    return answer->shown;
}

unsigned letters_of_paragraph(unsigned sheet, unsigned paragraph_format) { return shown_format(LETTERS_OF_PARAGRAPH, sheet, paragraph_format); }

unsigned shown_letters(unsigned sheet, unsigned format, unsigned paragraph_format) {
    if (!sheet) return format;
    return format ? shown_format(LETTER_FORMATS, sheet, format) : letters_of_paragraph(sheet, paragraph_format);
}

unsigned shown_paragraph(unsigned sheet, unsigned format) { return shown_format(PARAGRAPH_FORMATS, sheet, format); }
unsigned shown_section(unsigned sheet, unsigned format) { return shown_format(SECTION_FORMATS, sheet, format); }

size_t styles_make_direct(int table, unsigned sheet, unsigned letters, uint8_t *bytes, size_t length) {
    const StyleSheet *styles = styles_sheet(sheet);
    uint8_t old[LONGEST_FORMAT];
    const size_t old_length = length;
    if (!styles) return length;
    memcpy(old, bytes, length);
    if (table == PARAGRAPH_FORMATS) length = paragraph_by_style(styles, bytes, length);
    else if (length) length = letters_by_style(styles, bytes, length);
    else {
        const uint8_t *stored = format_bytes(LETTER_FORMATS, letters, &length);
        memcpy(bytes, stored, length);
    }
    if (length == old_length && !memcmp(old, bytes, length)) return length;
    length = fill_up(table, bytes, length, table == PARAGRAPH_FORMATS ? DIRECT_PARAGRAPH : DIRECT_LETTERS);
    if (table == LETTER_FORMATS && old_length) bytes[0] = (uint8_t)(old[0] & ~NAMES_STYLE);
    return length;
}
