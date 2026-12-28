/* Word for DOS style sheet files, converted from the C++ style-sheet reader and writer.
   File facts and evidence: docs/reference/word-doc-format/README.md. */
#include "style_parts.h"
#include "word_parts.h"
#include "memory.h"
#include "formats.h"
#include "properties.h"
#include "sections.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __WATCOMC__
#include <direct.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { RECORD_SIZE = 32, MOST_STYLES = 1000, INPUT_BLOCK = 2048, SUMMARY_ROOM = 640, WARNINGS_ROOM = 2048 };
static const char no_memory[] = "There isn't enough memory for the style sheet.";
static const char cannot_write[] = "The file couldn't be written. The disk may be full or protected.";
static const char unknown_style[] = "This style holds something Electric Platen doesn't know yet. It is kept as it is.";

/* The header and summary are rebuilt from values; warnings name each unexplained feature once. */
typedef struct {
    uint8_t header[PAGE_SIZE], summary[SUMMARY_ROOM];
    size_t summary_length;
    int has_notes;                  /* 0 if the two below were left out: see details_shorten(). */
    uint8_t zero_keys[MOST_STYLES]; /* Imported keys with an embedded zero need their second byte retained. */
    char warnings[WARNINGS_ROOM];
} SheetDetails;
enum { SHORT_DETAILS = offsetof(SheetDetails, zero_keys) };

/* Most sheets fit in a block or two. */
typedef struct InputBlock {
    struct InputBlock *next;
    size_t length;
    uint8_t bytes[INPUT_BLOCK];
} InputBlock;
/* A sheet's whole file in memory, and one that is being written. */
typedef struct { InputBlock *first; uint32_t length; } Input;
typedef struct { int file; uint32_t length; const char *problem; } Output;

/* Gives back every block of a whole input file. */
static void input_free(Input *input) {
    InputBlock *block = input->first;
    while (block) { InputBlock *next = block->next; memory_free(block); block = next; }
    input->first = NULL;
}

/* Reads the whole small file without trusting a size from its header. */
static int input_read(Input *input, const char *path, const char **problem) {
    InputBlock **tail = &input->first;
    int file = open(path, O_RDONLY | O_BINARY), fine = 1;
    long length;
    input->first = NULL; input->length = 0;
    if (file < 0) { *problem = "The style sheet couldn't be opened."; return 0; }
    length = lseek(file, 0, SEEK_END);
    if (length < 0 || (long)(uint32_t)length != length || lseek(file, 0, SEEK_SET) < 0) fine = 0;
    while (fine && input->length < (uint32_t)length) {
        InputBlock *block = memory_resize(NULL, sizeof *block);
        size_t wanted = (uint32_t)length - input->length > INPUT_BLOCK ? INPUT_BLOCK : (size_t)((uint32_t)length - input->length);
        if (!block) { *problem = no_memory; fine = 0; break; }
        block->next = NULL;
        block->length = 0;
        *tail = block;
        tail = &block->next;
        while (block->length < wanted) {
            int count = (int)read(file, block->bytes + block->length, (unsigned)(wanted - block->length));
            if (count <= 0) { fine = 0; break; }
            block->length += (size_t)count;
        }
        input->length += (uint32_t)block->length;
    }
    if (close(file)) fine = 0;
    if (!fine) { if (!*problem) *problem = "The style sheet couldn't be read."; input_free(input); }
    return fine;
}

/* Copies a checked range from the input's segments. */
static int input_bytes(const Input *input, uint32_t place, void *destination, size_t length) {
    InputBlock *block = input->first;
    uint8_t *bytes = destination;
    if (place > input->length || (uint32_t)length > input->length - place) return 0;
    while (block && place >= block->length) { place -= (uint32_t)block->length; block = block->next; }
    while (length) {
        size_t count = block->length - (size_t)place;
        if (count > length) count = length;
        memcpy(bytes, block->bytes + (size_t)place, count);
        bytes += count;
        length -= count;
        place = 0;
        block = block->next;
    }
    return 1;
}

/* Records each kind of unexplained content, retaining C++'s wording and order. */
static void note_unknown(StyleSheet *sheet, const char *message) {
    SheetDetails *details = (SheetDetails *)sheet->details;
    size_t used = strlen(details->warnings), length = strlen(message);
    if (strstr(details->warnings, message)) return;
    if (used + length + 2 >= sizeof details->warnings) return; /* All distinct messages together fit. */
    if (used) details->warnings[used++] = '\n';
    memcpy(details->warnings + used, message, length + 1);
    sheet->cannot_save = details->warnings;
}

/* Makes an owned empty sheet with default WordInfo values. */
StyleSheet *style_sheet_empty(const char **problem) {
    StyleSheet *sheet;
    SheetDetails *details;
    *problem = NULL;
    sheet = memory_resize(NULL, sizeof *sheet);
    if (!sheet) { *problem = no_memory; return NULL; }
    memset(sheet, 0, sizeof *sheet); sheet->uses = 1; sheet->code_page = 437;
    details = memory_resize(NULL, sizeof *details);
    if (!details) { memory_free(sheet); *problem = no_memory; return NULL; }
    memset(details, 0, sizeof *details);
    details->has_notes = 1;
    sheet->details = (uint8_t *)details; sheet->details_length = sizeof *details;
    put16(details->header, WORD_IDENTITY); put16(details->header + HEADER_TOOL, WORD_TOOL);
    details->header[HEADER_VERSION] = 7;
    return sheet;
}

/* Gives back the room for warnings and odd keys if there are none: undo keeps every version of a sheet. */
static void details_shorten(StyleSheet *sheet) {
    SheetDetails *details = (SheetDetails *)sheet->details;
    int number;
    if (sheet->cannot_save || !details->has_notes) return;
    for (number = 0; number < sheet->count; ++number) if (details->zero_keys[number]) return;
    details->has_notes = 0;
    details = memory_resize(details, SHORT_DETAILS);
    if (!details) { ((SheetDetails *)sheet->details)->has_notes = 1; return; }
    sheet->details = (uint8_t *)details; sheet->details_length = SHORT_DETAILS;
}

/* Reads header values rather than retaining padding and page caches. */
static void read_header(StyleSheet *sheet, const uint8_t *header) {
    SheetDetails *details = (SheetDetails *)sheet->details;
    uint8_t *rebuilt = details->header;
    size_t length = 0;
    unsigned options = number16(header + HEADER_OPTIONS), revision = options >> 1 & 7, place;
    while (length < 66 && header[HEADER_STYLE_SHEET + length]) ++length;
    memcpy(rebuilt + HEADER_STYLE_SHEET, header + HEADER_STYLE_SHEET, length);
    if (length == 66) note_unknown(sheet, "The style sheet name has no terminating zero.");
    length = 0; while (length < 8 && header[HEADER_PRINTER + length]) ++length;
    memcpy(rebuilt + HEADER_PRINTER, header + HEADER_PRINTER, length);
    if (header[HEADER_VERSION] != 0 && header[HEADER_VERSION] != 3 && header[HEADER_VERSION] != 4 && header[HEADER_VERSION] != 7)
        note_unknown(sheet, "The document uses an unexplained Word format version.");
    sheet->code_page = (int)number16(header + HEADER_CODE_PAGE);
    if (sheet->code_page != 0 && sheet->code_page != 437 && sheet->code_page != 850)
        note_unknown(sheet, "The document uses an unsupported code page.");
    for (place = 6; place < 14; place += 2) if (number16(header + place))
        note_unknown(sheet, "The header contains an incremental-save pointer.");
    if (number16(header + HEADER_AUTOSAVE_NAMES)) note_unknown(sheet, "The header contains an autosave filename table.");
    if (number16(header + HEADER_TOOL) != WORD_TOOL) note_unknown(sheet, "The header has an unknown file signature.");
    if (header[HEADER_AUTOSAVE] & 0xFC) note_unknown(sheet, "The header contains unexplained autosave flag bits.");
    rebuilt[HEADER_AUTOSAVE] = header[HEADER_AUTOSAVE] & 1;
    memcpy(rebuilt + HEADER_OPTIONS, header + HEADER_OPTIONS, 8);
    put16(rebuilt + HEADER_OPTIONS, options & 0x1FF);
    if (revision == 4 || revision == 5 || revision == 7) note_unknown(sheet, "Document options use an unexplained revision display code.");
    if (options & 0xFE00) note_unknown(sheet, "Document options contain unexplained reserved bits.");
}

/* Rebuilds the summary in field order, checking every offset and terminating zero first. */
static void read_summary(StyleSheet *sheet, const Input *input, const uint8_t *header) {
    static const unsigned limits[6] = {40, 40, 40, 80, 220, 10};
    SheetDetails *details = (SheetDetails *)sheet->details;
    uint32_t start = (uint32_t)number16(header + HEADER_SUMMARY_PAGE) * PAGE_SIZE;
    uint32_t end = (uint32_t)number16(header + HEADER_PAGE_COUNT) * PAGE_SIZE;
    uint8_t heading[20], byte;
    size_t used = 20;
    unsigned field;
    if (start == end) return;
    if (start > end || start > input->length || input->length - start < 20 || end > input->length) {
        note_unknown(sheet, "Summary information has an invalid size."); return;
    }
    input_bytes(input, start, heading, sizeof heading);
    memset(details->summary, 0, sizeof details->summary);
    details->summary[18] = heading[18]; details->summary[19] = heading[19];
    for (field = 0; field < 9; ++field) {
        uint32_t place = start + number16(heading + field * 2), width = field == 8 ? 4 : field >= 6 ? 8 : 0;
        put16(details->summary + field * 2, (unsigned)used);
        if (place < start + 20 || place > end || width > end - place) {
            note_unknown(sheet, "A summary field has an invalid offset or size."); continue;
        }
        if (width) {
            input_bytes(input, place, details->summary + used, (size_t)width); used += (size_t)width;
        } else {
            uint32_t length = 0;
            while (place + length < end) {
                input_bytes(input, place + length, &byte, 1);
                if (!byte) break;
                if (length < limits[field]) details->summary[used + (size_t)length] = byte;
                ++length;
            }
            if (place + length == end) note_unknown(sheet, "A summary string has no terminator.");
            else if (length > limits[field]) note_unknown(sheet, "A summary string exceeds its documented size.");
            used += (size_t)(length > limits[field] ? limits[field] : length) + 1;
        }
    }
    details->summary_length = used;
}

/* Adds a page number to a damage report without allocating on an error path. */
static const char *page_problem(const char *message, unsigned page) {
    static char text[96];
    strcpy(text, message); style_number_text(text + strlen(text), page); return text;
}

/* Validates complete format pages and gives each record the run covering its first byte. */
static int read_formats(StyleSheet *sheet, const Input *input, unsigned first, unsigned after, uint32_t text_end,
                        int letters, const char **problem) {
    uint8_t page[PAGE_SIZE];
    uint32_t previous = 0;
    unsigned page_number;
    int record = 0, any = 0;
    for (page_number = first; page_number < after; ++page_number) {
        unsigned count, run;
        input_bytes(input, (uint32_t)page_number * PAGE_SIZE, page, sizeof page);
        if (number32(page) != (any ? previous : PAGE_SIZE)) {
            *problem = "Damaged Word file: formatting page starts at an unexpected text position"; return 0;
        }
        count = page[127];
        if (count > 20) { *problem = page_problem("Damaged Word file: formatting page ", page_number); return 0; }
        for (run = 0; run < count; ++run) {
            uint32_t end = number32(page + 4 + run * 6);
            unsigned offset = number16(page + 8 + run * 6);
            size_t length = 0, place = 0;
            if (offset != 0xFFFF) {
                unsigned other;
                int taken = 0;
                if (offset >= 123) { *problem = page_problem("Damaged Word file: formatting entry on page ", page_number); return 0; }
                place = 4 + offset; length = page[place];
                if (length > 126 - place) { *problem = page_problem("Damaged Word file: formatting entry on page ", page_number); return 0; }
                if (length == 102 && place + 109 <= 127) {
                    for (other = 0; other < count; ++other) {
                        uint32_t start = 4UL + number16(page + 8 + other * 6);
                        if (start > place && start < place + 109) taken = 1;
                    }
                    if (!taken) length = 108;
                }
            }
            if (any && end <= previous) { *problem = "Damaged Word file: formatting out of order"; return 0; }
            previous = end; any = 1;
            if (length == 1 && page[place + 1] == 0) length = 0;
            while (record < sheet->count && PAGE_SIZE + (uint32_t)record * RECORD_SIZE < end) {
                Style *style = sheet->styles + record;
                int table = letters ? LETTER_FORMATS : style_kind(style->code) == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS;
                int number = format_number(table, page + place + 1, length);
                if (number < 0) { *problem = no_memory; return 0; }
                if (letters) style->letters = (uint16_t)number; else style->layout = (uint16_t)number;
                ++record;
            }
        }
        if (any && previous >= text_end) break;
    }
    if (record < sheet->count) { *problem = "Damaged Word file: a style has no formatting"; return 0; }
    return 1;
}

/* Reads and validates a sheet before returning its immutable definitions. */
StyleSheet *style_sheet_read(const char *path, const char **problem) {
    Input input;
    StyleSheet *sheet = NULL;
    uint8_t header[PAGE_SIZE], record[RECORD_SIZE];
    uint32_t text_end, count, character_page;
    unsigned paragraph_page, after, identity;
    int number;
    *problem = NULL;
    if (!input_read(&input, path, problem)) return NULL;
    if (!input_bytes(&input, 0, header, sizeof header)) goto not_sheet;
    identity = number16(header);
    if ((identity != WORD_IDENTITY && identity != WORD_IDENTITY_LINKED && identity != 0x6031 && identity != 0xBE00) || number16(header + 2) != 2)
        goto not_sheet;
    sheet = style_sheet_empty(problem);
    if (!sheet) goto failed;
    read_header(sheet, header); read_summary(sheet, &input, header);
    text_end = number32(header + HEADER_TEXT_END);
    if (text_end < PAGE_SIZE || text_end > input.length || (text_end - PAGE_SIZE) % RECORD_SIZE) {
        *problem = "Damaged Word file: style sheet length"; goto failed;
    }
    count = (text_end - PAGE_SIZE) / RECORD_SIZE;
    if (count > MOST_STYLES) { *problem = "The style sheet has more than 1000 records."; goto failed; }
    character_page = (text_end + PAGE_SIZE - 1) / PAGE_SIZE;
    paragraph_page = number16(header + HEADER_PARAGRAPH_PAGE); after = number16(header + HEADER_NOTE_PAGE);
    if (paragraph_page < character_page || after < paragraph_page || (uint32_t)after * PAGE_SIZE > input.length) {
        *problem = "Damaged Word file: style sheet tables"; goto failed;
    }
    if (count) {
        sheet->styles = memory_resize(NULL, (size_t)count * sizeof *sheet->styles);
        if (!sheet->styles) { *problem = no_memory; goto failed; }
        memset(sheet->styles, 0, (size_t)count * sizeof *sheet->styles);
    }
    sheet->count = (int)count;
    for (number = 0; number < sheet->count; ++number) {
        Style *style = sheet->styles + number;
        int length;
        input_bytes(&input, PAGE_SIZE + (uint32_t)number * RECORD_SIZE, record, sizeof record);
        style->code = record[0];
        if (style->code >= STYLE_CODES) note_unknown(sheet, "A style has an unexplained number.");
        if (record[31] != '\n') note_unknown(sheet, "A style's record has an unexplained ending.");
        length = 2; while (length && (record[length] == ' ' || !record[length])) --length;
        memcpy(style->key, record + 1, (size_t)length);
        if (length == 2 && !record[1]) ((SheetDetails *)sheet->details)->zero_keys[number] = record[2];
        length = STYLE_REMARK; while (length && record[2 + length] == ' ') --length;
        memcpy(style->remark, record + 3, (size_t)length); style->remark_length = (uint8_t)length;
    }
    if (!read_formats(sheet, &input, (unsigned)character_page, paragraph_page, text_end, 1, problem) ||
        !read_formats(sheet, &input, paragraph_page, after, text_end, 0, problem)) goto failed;
    details_shorten(sheet);
    input_free(&input); return sheet;
not_sheet:
    *problem = "This is not a Word style sheet.";
failed:
    input_free(&input); style_sheet_release(sheet); return NULL;
}

/* Copies a complete format before anything can intern another one. */
static size_t copy_format(int table, unsigned number, uint8_t *bytes) {
    size_t length;
    const uint8_t *stored = format_bytes(table, number, &length);
    memcpy(bytes, stored, length); return length;
}

/* Builds a direct definition that changes nothing, with its style identity. */
int style_plain(int code, Style *style) {
    uint8_t bytes[108];
    int number;
    size_t length = 0;
    memset(style, 0, sizeof *style); style->code = (uint8_t)code;
    bytes[0] = 0;
    number = format_number(LETTER_FORMATS, bytes, 1);
    if (number < 0) return 0;
    style->letters = (uint16_t)number;
    if (style_kind(code) == STYLE_OF_PARAGRAPHS) {
        memset(bytes, 0, sizeof bytes); bytes[0] = (uint8_t)(code * 2); bytes[2] = (uint8_t)code;
        bytes[10] = 240; bytes[20] = 240;
        memcpy(bytes + 102, "\xB0\xFF\xBA\xFF\xA6\xFF", 6); length = 108;
    } else if (style_kind(code) == STYLE_OF_SECTIONS) {
        section_expand(bytes, bytes, 0); bytes[0] = (uint8_t)(code * 2); length = section_shorten(bytes);
    }
    number = format_number(style_kind(code) == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS, bytes, length);
    if (number < 0) return 0;
    style->layout = (uint16_t)number; return 1;
}

/* Changes a built-in definition using the shared property encoder. */
static int normal_property(Style *style, int letters, int property, int value) {
    uint8_t bytes[255];
    int values[MOST_PROPERTIES], field, number;
    int table = letters ? LETTER_FORMATS : PARAGRAPH_FORMATS;
    size_t length = copy_format(table, letters ? style->letters : style->layout, bytes);
    for (field = 0; field < MOST_PROPERTIES; ++field) values[field] = MIXED;
    values[property] = value;
    length = properties_change(bytes, length, values, letters);
    number = format_number(table, bytes, length);
    if (number < 0) return 0;
    if (letters) style->letters = (uint16_t)number; else style->layout = (uint16_t)number;
    return 1;
}

/* Constructs the same eight built-in definitions as C++ Normal. */
StyleSheet *style_sheet_normal(const char **problem) {
    static const int codes[] = {30, 88, 89, 90, 31, 32, 33, 1};
    static const char *const keys[] = {"N", "H1", "H2", "H3", "T", "Q", "L", "E"};
    static const char *const remarks[] = {"Ordinary text", "Main heading", "Smaller heading", "Smallest heading", "Title", "Quote", "List", "Emphasis"};
    StyleSheet *sheet = style_sheet_empty(problem);
    int number, fine = 1;
    if (!sheet) return NULL;
    sheet->styles = memory_resize(NULL, 8 * sizeof *sheet->styles);
    if (!sheet->styles) fine = 0;
    for (number = 0; fine && number < 8; ++number) {
        Style *style = sheet->styles + number;
        fine = style_plain(codes[number], style);
        strcpy(style->key, keys[number]); style->remark_length = (uint8_t)strlen(remarks[number]);
        memcpy(style->remark, remarks[number], style->remark_length);
        if (!fine) break;
        if (number == 1 || number == 2 || number == 4) fine = normal_property(style, 1, BOLD, 1);
        if (fine && (number == 3 || number == 7)) fine = normal_property(style, 1, ITALIC, 1);
        if (fine && (number == 1 || number == 4)) fine = normal_property(style, 1, SIZE_HALF_POINTS, number == 1 ? 28 : 36);
        if (fine && number >= 1 && number <= 3) fine = normal_property(style, 0, SPACE_BEFORE, 240) && normal_property(style, 0, KEEP_WITH_NEXT, 1);
        if (fine && (number == 1 || number == 4 || number == 5)) fine = normal_property(style, 0, SPACE_AFTER, 240);
        if (fine && number == 4) fine = normal_property(style, 0, ALIGNMENT, ALIGN_CENTER);
        if (fine && number == 5) fine = normal_property(style, 0, INDENT_LEFT, 720) && normal_property(style, 0, INDENT_RIGHT, 720);
        if (fine && number == 6) fine = normal_property(style, 0, INDENT_LEFT, 360) && normal_property(style, 0, INDENT_FIRST, -360);
    }
    if (!fine) { *problem = no_memory; style_sheet_release(sheet); return NULL; }
    sheet->count = 8;
    details_shorten(sheet);
    return sheet;
}

/* Recognizes the built-in sheet's file name in DOS or host paths. */
int is_normal_sheet_name(const char *path) {
    const char *name = path;
    for (; *path; ++path) if (*path == '/' || *path == '\\' || *path == ':') name = path + 1;
    return style_same_key(name, "normal.sty");
}

/* Appends text within the fixed description interface. */
static void append_text(char *text, const char *more) {
    size_t used = strlen(text), length = strlen(more);
    if (length > STYLE_TEXT_ROOM - 1 - used) length = STYLE_TEXT_ROOM - 1 - used;
    memcpy(text + used, more, length); text[used + length] = 0;
}

/* Adds another comma-separated part of a description. */
static void describe_part(char *text, const char *part) {
    size_t length = strlen(text);
    if (length && text[length - 1] != ' ') append_text(text, ", ");
    append_text(text, part);
}

/* Writes a decimal fraction rounded to four places, dropping trailing zeros. */
static void fraction_text(char *text, long value, long scale, const char *unit) {
    long rest;
    if (value < 0) { *text++ = '-'; value = -value; }
    style_number_text(text, value / scale); text += strlen(text); rest = value % scale;
    if (rest) *text++ = '.';
    while (rest) { scale /= 10; *text++ = (char)('0' + rest / scale); rest %= scale; }
    strcpy(text, unit);
}

/* Formats a full unsigned Word measurement even with 16-bit int. */
static void distance_text(char *text, long twips, int inches) {
    long absolute = twips < 0 ? -twips : twips;
    long scaled = inches ? (absolute * 10000 + 720) / 1440 : absolute * 5;
    fraction_text(text, twips < 0 ? -scaled : scaled, inches ? 10000 : 100, inches ? "\"" : " pt");
}

/* Reads a paragraph measurement for descriptions, where omitted bytes mean zero in C++. */
static long description_word(const uint8_t *bytes, size_t length, size_t place) {
    return (place < length ? bytes[place] : 0) | (long)(place + 1 < length ? bytes[place + 1] : 0) << 8;
}

/* Adds the letter properties in the same order as the C++ description. */
static void describe_letters(const Style *style, char *text) {
    static const int fields[] = {BOLD, ITALIC, UNDERLINE, DOUBLE_UNDERLINE, STRIKE, CAPITALS, SMALL_CAPITALS, HIDDEN};
    static const char *const labels[] = {"bold", "italic", "underlined", "double underlined", "strikethrough", "capitals", "small capitals", "hidden"};
    uint8_t bytes[255];
    size_t length = copy_format(LETTER_FORMATS, style->letters, bytes);
    int size = letter_property(bytes, length, SIZE_HALF_POINTS), font = letter_property(bytes, length, FONT_NUMBER), field;
    char part[32];
    fraction_text(part, (long)size * 5, 10, " pt"); describe_part(text, part);
    if (font) { strcpy(part, "font "); style_number_text(part + 5, font); describe_part(text, part); }
    for (field = 0; field < 8; ++field) if (letter_property(bytes, length, fields[field])) describe_part(text, labels[field]);
}

/* Adds the paragraph's visible properties and checks the tab description's preconditions. */
static int describe_paragraph(const uint8_t *bytes, size_t length, char *text) {
    static const char *const alignments[] = {"left aligned", "centered", "right aligned", "justified"};
    static const unsigned places[] = {6, 4, 8, 12, 14, 10};
    static const char *const prefixes[] = {"left indent ", "right indent ", "first line ", "", "", "line spacing "};
    unsigned field, stops = 0;
    char part[64], number[24];
    describe_part(text, alignments[length > 1 ? bytes[1] & 3 : 0]);
    for (field = 0; field < 6; ++field) {
        long value = description_word(bytes, length, places[field]);
        if (field == 2 && value >= 32768L) value -= 65536L;
        if (field == 5 && value == 65456L) { describe_part(text, "automatic line spacing"); continue; }
        if (!value || (field == 5 && value == 240)) continue;
        strcpy(part, prefixes[field]); distance_text(number, value, field < 3); strcat(part, number);
        if (field == 3) strcat(part, " before");
        if (field == 4) strcat(part, " after");
        describe_part(text, part);
    }
    for (field = 0; field < 20; ++field) {
        unsigned other;
        long position = description_word(bytes, length, 22 + field * 4);
        if (!position) break;
        if (field == 19) return 0;
        for (other = 0; other < field; ++other) if (description_word(bytes, length, 22 + other * 4) == position) return 0;
        ++stops;
    }
    if (stops) { style_number_text(part, stops); strcat(part, stops == 1 ? " tab stop" : " tab stops"); describe_part(text, part); }
    if (length > 16 && (bytes[16] & 0x30)) describe_part(text, "border");
    if (length > 18 && (bytes[18] & 127)) { style_number_text(part, bytes[18] & 127); strcat(part, "% shading"); describe_part(text, part); }
    return 1;
}

/* Describes effective formatting using the same texts and integer measurements as C++. */
void style_description(const Style *style, char text[STYLE_TEXT_ROOM]) {
    uint8_t bytes[255], section[SECTION_SIZE];
    int kind = style_kind(style->code);
    size_t length = copy_format(kind == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS, style->layout, bytes);
    if (kind == STYLE_OF_SECTIONS) {
        char part[96], number[24];
        section_expand(section, bytes, length);
        if (length > 34 || (section[33] & 0xE0) || (section[0] & 1) || (section[1] & 7) > 4 ||
            (section[1] >> 3 & 7) > 4 || (section[1] >> 6) > 2) { strcpy(text, unknown_style); return; }
        strcpy(text, "Section: "); style_number_text(part, section[17]);
        strcat(part, section[17] == 1 ? " column " : " columns ");
        distance_text(number, number16(section + 14), 1);
        strcat(part, number);
        strcat(part, " wide");
        describe_part(text, part);
        strcpy(part, "page ");
        distance_text(number, number16(section + 4), 1);
        strcat(part, number);
        strcat(part, " by ");
        distance_text(number, number16(section + 2), 1); strcat(part, number); describe_part(text, part);
    } else {
        size_t letter_length;
        const uint8_t *letters = format_bytes(LETTER_FORMATS, style->letters, &letter_length);
        if ((letter_length && (letters[0] & 1)) || (kind == STYLE_OF_PARAGRAPHS && length && (bytes[0] & 1))) {
            strcpy(text, unknown_style); return;
        }
        strcpy(text, kind == STYLE_OF_PARAGRAPHS ? "Paragraph: " : "Character: "); describe_letters(style, text);
        if (kind == STYLE_OF_PARAGRAPHS && !describe_paragraph(bytes, length, text)) { strcpy(text, unknown_style); return; }
    }
    append_text(text, ".");
}

/* Writes completely, or counts bytes during validation before any file is touched. */
static void output_bytes(Output *output, const void *data, size_t length) {
    const uint8_t *bytes = data;
    if (output->problem) return;
    output->length += (uint32_t)length;
    if (output->file < 0) return;
    while (length) {
        int count = (int)write(output->file, bytes, (unsigned)length);
        if (count <= 0) { output->problem = cannot_write; return; }
        bytes += count; length -= (size_t)count;
    }
}

/* Pads to a Word page with its standard filler. */
static void output_padding(Output *output) {
    uint8_t bytes[PAGE_SIZE];
    size_t count = (size_t)((PAGE_SIZE - output->length % PAGE_SIZE) % PAGE_SIZE);
    memset(bytes, 0xDC, sizeof bytes); output_bytes(output, bytes, count);
}

/* Copies a format and supplies the standard position tail and the nonempty-sheet sentinel. */
static size_t sheet_stored_format(int table, unsigned number, uint8_t *bytes) {
    static const uint8_t position[] = {0xB0, 0xFF, 0xBA, 0xFF, 0xA6, 0xFF};
    size_t length = copy_format(table, number, bytes);
    if (!length) { bytes[0] = 0; return 1; }
    if (length >= 102 && length < 108) { memcpy(bytes + length, position + length - 102, 108 - length); length = 108; }
    return length;
}

/* Packs formats from the bottom and six-byte runs from the top, exactly as C++. */
static void output_formats(Output *output, const StyleSheet *sheet, int letters) {
    uint8_t page[PAGE_SIZE], bytes[255], offsets[20], lengths[20];
    uint32_t text_start = PAGE_SIZE;
    int number = 0;
    do {
        unsigned run_count = 0, stored_count = 0, formats_start = 127, next_run = 4;
        memset(page, 0xDC, sizeof page); put32(page, text_start);
        while (number < sheet->count) {
            const Style *style = sheet->styles + number;
            int table = letters ? LETTER_FORMATS : style_kind(style->code) == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS;
            size_t length = sheet_stored_format(table, letters ? style->letters : style->layout, bytes);
            unsigned stored, offset;
            for (stored = 0; stored < stored_count; ++stored)
                if (lengths[stored] == length && !memcmp(page + offsets[stored] + 1, bytes, length)) break;
            if (next_run + 6 + (stored == stored_count ? length + 1 : 0) > formats_start) break;
            if (stored == stored_count) {
                formats_start -= (unsigned)length + 1;
                offsets[stored_count] = (uint8_t)formats_start; lengths[stored_count++] = (uint8_t)length;
                page[formats_start] = (uint8_t)(length == 108 ? 102 : length); memcpy(page + formats_start + 1, bytes, length);
            }
            offset = offsets[stored] - 4;
            text_start = PAGE_SIZE + (uint32_t)(number + 1) * RECORD_SIZE;
            put32(page + next_run, text_start); put16(page + next_run + 4, offset);
            next_run += 6; ++run_count; ++number;
        }
        if (!run_count && number < sheet->count) { output->problem = "Formatting too large to save"; return; }
        page[127] = (uint8_t)run_count; output_bytes(output, page, sizeof page);
    } while (number < sheet->count && !output->problem);
}

/* Explains why saving an imported feature would lose information, as in C++. */
static const char *saving_problem(const char *warning) {
    static char text[256];
    size_t used, length = strcspn(warning, "\n");
    strcpy(text, "This style sheet holds something Electric Platen doesn't know, so saving would lose it: ");
    used = strlen(text);
    if (length > sizeof text - used - 1) length = sizeof text - used - 1;
    memcpy(text + used, warning, length); text[used + length] = 0; return text;
}

/* Serializes header, records, format pages and a canonical summary. */
static void output_sheet(Output *output, const StyleSheet *sheet) {
    const SheetDetails *details = (const SheetDetails *)sheet->details;
    uint8_t header[PAGE_SIZE], record[RECORD_SIZE];
    uint32_t text_length;
    unsigned paragraph_page, summary_page, page_count;
    int number;
    if (sheet->cannot_save) { output->problem = saving_problem(sheet->cannot_save); return; }
    if (sheet->count < 0 || sheet->count > MOST_STYLES) { output->problem = "The style sheet has more than 1000 records."; return; }
    text_length = (uint32_t)sheet->count * RECORD_SIZE;
    memset(header, 0, sizeof header);
    if (details) memcpy(header, details->header, sizeof header);
    put16(header, WORD_IDENTITY); put16(header + HEADER_TOOL, WORD_TOOL); header[HEADER_VERSION] = 7;
    put16(header + HEADER_FILE_TYPE, 2); put16(header + HEADER_CODE_PAGE, (unsigned)sheet->code_page);
    put32(header + HEADER_TEXT_END, PAGE_SIZE + text_length);
    output_bytes(output, header, sizeof header);
    for (number = 0; number < sheet->count; ++number) {
        const Style *style = sheet->styles + number;
        size_t stored_key_length = style_key_length(style);
        if (details && details->has_notes && !style->key[0] && details->zero_keys[number] && style->key[1] == (char)details->zero_keys[number]) stored_key_length = 2;
        if (style->code >= STYLE_CODES || stored_key_length > STYLE_KEY || style->remark_length > STYLE_REMARK) {
            output->problem = "A style's key or remark is too long to save"; return;
        }
        memset(record, ' ', sizeof record); record[0] = style->code; record[31] = '\n';
        memcpy(record + 1, style->key, stored_key_length); memcpy(record + 3, style->remark, style->remark_length);
        output_bytes(output, record, sizeof record);
    }
    output_padding(output); output_formats(output, sheet, 1);
    paragraph_page = (unsigned)(output->length / PAGE_SIZE); output_formats(output, sheet, 0);
    summary_page = (unsigned)(output->length / PAGE_SIZE);
    if (details && details->summary_length) {
        unsigned length_at = number16(details->summary + 16);
        uint8_t length[4];
        put32(length, text_length);
        output_bytes(output, details->summary, length_at); output_bytes(output, length, 4);
        output_bytes(output, details->summary + length_at + 4, details->summary_length - length_at - 4);
        output_padding(output);
    }
    if (output->length / PAGE_SIZE > 65535UL) { output->problem = "The style sheet is too large to save."; return; }
    page_count = (unsigned)(output->length / PAGE_SIZE);
    put16(header + HEADER_PARAGRAPH_PAGE, paragraph_page);
    for (number = HEADER_NOTE_PAGE; number <= HEADER_SUMMARY_PAGE; number += 2) put16(header + number, summary_page);
    put16(header + HEADER_PAGE_COUNT, page_count);
    if (output->file >= 0 && !output->problem) {
        uint32_t length = output->length;
        if (lseek(output->file, 0, SEEK_SET) < 0) output->problem = cannot_write;
        else output_bytes(output, header, sizeof header);
        output->length = length;
    }
}

/* Copies a sheet for an accepted addition, replacement or deletion. */
StyleSheet *style_sheet_change(const StyleSheet *sheet, const Style *style, int code, const char **problem) {
    StyleSheet *changed;
    const Style *existing;
    int number, target, count;
    Output output;
    char name[STYLE_NAME_ROOM];
    *problem = NULL;
    if (!sheet) { *problem = "Attach a style sheet first."; return NULL; }
    if (style) code = style->code;
    existing = style_find(sheet, code); style_name(code, name);
    if (style) {
        size_t length = style_key_length(style);
        if (code < 0 || code >= STYLE_CODES || (!existing && !*name)) { *problem = "Choose a known Word style name."; return NULL; }
        if (length > STYLE_KEY || style->remark_length > STYLE_REMARK) { *problem = "Keys have at most two characters; remarks have at most 28."; return NULL; }
        for (number = 0; number < (int)length; ++number) if ((unsigned char)style->key[number] < 33 || (unsigned char)style->key[number] > 126) {
            *problem = "Use printable keys without spaces."; return NULL;
        }
        if (length && (!existing || !style_same_key(existing->key, style->key)))
            if ((*problem = style_key_problem(sheet, style)) != NULL) return NULL;
    } else if (!existing) { *problem = "Choose a style to delete."; return NULL; }
    count = sheet->count + (style ? !existing : -1);
    if (count > MOST_STYLES) { *problem = "The style sheet has more than 1000 records."; return NULL; }
    changed = style_sheet_empty(problem);
    if (!changed) return NULL;
    changed->code_page = sheet->code_page;
    if (sheet->details) {
        memcpy(changed->details, sheet->details, sheet->details_length);
        ((SheetDetails *)changed->details)->has_notes = 1; /* It has the room for now. */
    }
    if (sheet->cannot_save) changed->cannot_save = ((SheetDetails *)changed->details)->warnings;
    if (count) {
        changed->styles = memory_resize(NULL, (size_t)count * sizeof *changed->styles);
        if (!changed->styles) { *problem = no_memory; goto failed; }
    }
    for (number = 0, target = 0; number < sheet->count; ++number) {
        if (sheet->styles + number == existing) {
            if (style) { ((SheetDetails *)changed->details)->zero_keys[target] = 0; changed->styles[target++] = *style; }
        } else {
            ((SheetDetails *)changed->details)->zero_keys[target] = sheet->details && ((const SheetDetails *)sheet->details)->has_notes ? ((const SheetDetails *)sheet->details)->zero_keys[number] : 0;
            changed->styles[target++] = sheet->styles[number];
        }
    }
    if (style && !existing) { ((SheetDetails *)changed->details)->zero_keys[target] = 0; changed->styles[target++] = *style; }
    changed->count = target;
    output.file = -1;
    output.length = 0;
    output.problem = NULL;
    output_sheet(&output, changed);
    if (output.problem) { *problem = output.problem; goto failed; }
    details_shorten(changed);
    return changed;
failed:
    /* A failure message must not point into the sheet that is about to be freed. */
    if (*problem == changed->cannot_save) *problem = sheet->cannot_save;
    style_sheet_release(changed); return NULL;
}

/* Replaces the ending, considering DOS folder separators as well as host ones. */
static void path_ending(char *path, const char *ending) {
    char *place, *dot = NULL, *name = path;
    for (place = path; *place; ++place) {
        if (*place == '/' || *place == '\\' || *place == ':') { dot = NULL; name = place + 1; }
        else if (*place == '.' && place != name) dot = place;
    }
    strcpy(dot ? dot : place, ending);
}

/* Makes missing parent directories, as the C++ sheet writer does. */
static void parent_folders(char *path) {
    char *place;
    for (place = path + 1; *place; ++place) if (*place == '/' || *place == '\\') {
        char separator = *place;
        *place = 0;
#if defined(__WATCOMC__) || defined(_WIN32)
        mkdir(path);
#else
        mkdir(path, 0777);
#endif
        *place = separator;
    }
}

/* Copies the old file to its backup without holding it in memory. */
static int backup_file(const char *path, const char *backup) {
    uint8_t bytes[256];
    int source = open(path, O_RDONLY | O_BINARY), destination, fine = 1, count;
    if (source < 0) return errno == ENOENT;
    destination = open(backup, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
    if (destination < 0) { close(source); return 0; }
    while ((count = (int)read(source, bytes, sizeof bytes)) > 0) {
        Output output;
        output.file = destination; output.length = 0; output.problem = NULL;
        output_bytes(&output, bytes, (size_t)count);
        if (output.problem) { fine = 0; break; }
    }
    if (count < 0) fine = 0;
    if (close(source)) fine = 0;
    if (close(destination)) fine = 0;
    return fine;
}

/* Validates first, writes a complete temporary file, backs up the old one, then installs the new one. */
int style_sheet_write(const StyleSheet *sheet, const char *path, const char **problem) {
    Output output;
    char *temporary = NULL, *backup = NULL;
    size_t length = strlen(path);
    int attempt, fine = 0;
    *problem = NULL;
    if (!length) { *problem = cannot_write; return 0; }
    output.file = -1; output.length = 0; output.problem = NULL;
    output_sheet(&output, sheet);
    if (output.problem) { *problem = output.problem; return 0; }
    if (length > (size_t)-1 - 8) { *problem = no_memory; return 0; }
    temporary = memory_resize(NULL, length + 8); backup = memory_resize(NULL, length + 8);
    if (!temporary || !backup) { *problem = no_memory; goto finished; }
    strcpy(temporary, path); parent_folders(temporary);
    strcpy(backup, path); path_ending(backup, ".BAK");
    if (style_same_key(backup, path)) path_ending(backup, ".BK1");
    for (attempt = 0; attempt < 10; ++attempt) {
        strcpy(temporary, path); path_ending(temporary, ".EP0"); temporary[strlen(temporary) - 1] = (char)('0' + attempt);
        if (style_same_key(temporary, path) || style_same_key(temporary, backup)) continue;
        output.file = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, 0666);
        if (output.file >= 0 || errno != EEXIST) break;
    }
    if (output.file < 0) { *problem = cannot_write; goto finished; }
    output.length = 0; output.problem = NULL; output_sheet(&output, sheet);
#ifndef __WATCOMC__
    if (!output.problem && fsync(output.file)) output.problem = cannot_write;
#endif
    if (close(output.file)) output.problem = cannot_write;
    if (output.problem) *problem = output.problem;
    else if (!backup_file(path, backup)) *problem = cannot_write;
    else {
#ifdef __WATCOMC__
        /* DOS cannot rename onto an existing file. Keep it under a name for rollback. */
        struct stat status;
        int existed = stat(path, &status) == 0;
        if (existed && (remove(backup) || rename(path, backup))) *problem = cannot_write;
        else if (rename(temporary, path)) {
            if (existed) rename(backup, path);
            *problem = cannot_write;
        } else fine = 1;
#else
        if (rename(temporary, path)) *problem = cannot_write; else fine = 1;
#endif
    }
    if (!fine) remove(temporary);
finished:
    memory_free(temporary); memory_free(backup); return fine;
}
