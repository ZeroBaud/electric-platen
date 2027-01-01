/* Plays native output on a deliberately small DMP-133, whose codes are copied by hand, and compares its ink with print_page(). */
#include "fixed_time.h"
#include "../src/code_pages.h"
#include "../src/codepage.h"
#include "../src/edit.h"
#include "../src/memory.h"
#include "../src/printer.h"
#include "../src/print_strokes.h"
#include "../src/properties.h"
#include "../src/store.h"
#include "../src/styles.h"
#include "../src/text_file.h"
#include "../src/word_file.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A second build of the writer takes deliberately unordered, fractional-height runs and can fail its allocations.
   The real layout currently rounds every top to a sixth of an inch, so it cannot supply those cases itself. */
static int fixture_paper(PrintPages *unused, unsigned number, int32_t *width, int32_t *height);
static int fixture_page(PrintPages *unused, unsigned number, const PrintOutput *output);
static int fixture_ok(const PrintPages *unused);
static void *fixture_resize(void *block, size_t size);
#define code_pages_write fixture_write
#define code_pages_quiet fixture_quiet
#define print_paper fixture_paper
#define print_page fixture_page
#define print_failed fixture_ok
#define print_stopped fixture_ok
#define memory_resize fixture_resize
#include "../src/code_pages.c"
#undef code_pages_write
#undef code_pages_quiet
#undef print_paper
#undef print_page
#undef print_failed
#undef print_stopped
#undef memory_resize

enum { BOLD_INK = 1, ITALIC_INK = 2, UNDER_INK = 4, RAISED_INK = 8, LOWERED_INK = 16 };

/* Expected ink is kept for only the current page, in individually small allocations. */
typedef struct Ink {
    struct Ink *next;
    int32_t left, top;
    int byte, font, looks, copies, is_stroke; /* The last is 1 for a frame's corner or side, 2 for a letter of its rules. */
} Ink;

static PrintPages *pages;
static Ink *ink;
static unsigned sheets, wanted_sheets, printed, expected, begin_calls;
static const int step_twips[] = {24, 20, 12, 12, 10}; /* A step of the head in each font, measured on paper. */
static int font, wide, looks, line_height = 24, command, parameter, high_byte;
static int32_t across, down;
static int saw_condensed_bold, saw_strike, saw_raised, saw_mixed, saw_justified, saw_exact;
static int last_font = -1;
static int32_t last_top;
static int stop_after = -1, cancel_page;
static const char *checking;
static const PrinterCodes *expected_codes;
static uint32_t expected_replaced;
static PrintRun fixture_runs[12];
static unsigned fixture_count;
static int allocations_left = -1;
static unsigned fixture_bytes, fixture_returns, fixture_feeds;

/* The direct run fixture has one page, even when that page has no runs. */
static int fixture_paper(PrintPages *unused, unsigned number, int32_t *width, int32_t *height) {
    (void)unused;
    *width = 12240; *height = 15840;
    return number == 0;
}

/* Hands the fixture's runs over backwards, deliberately mixing their horizontal and vertical order. */
static int fixture_page(PrintPages *unused, unsigned number, const PrintOutput *output) {
    unsigned index = fixture_count;
    (void)unused;
    if (number) return 0;
    while (index) output->run(output->context, &fixture_runs[--index]);
    return 1;
}

/* The made-up layout itself never stops or runs short of memory. */
static int fixture_ok(const PrintPages *unused) { (void)unused; return 0; }

/* Fails a chosen allocation in the writer, while retaining the normal memory accounting. */
static void *fixture_resize(void *block, size_t size) {
    if (size && allocations_left == 0) return NULL;
    if (size && allocations_left > 0) --allocations_left;
    return memory_resize(block, size);
}

/* Fails with the document and the exact point at which the emulator disagrees. */
static void require(int condition, const char *message) {
    if (!condition) {
        fprintf(stderr, "%s, page %u at %ld,%ld font %d looks %d: %s\n", checking, sheets + 1,
                (long)across, (long)down, font, looks, message);
        exit(1);
    }
}

/* The physical widths of the DMP-133, including 120/7 condensed characters per inch, copied by hand. */
static int physical_width(void) {
    static const int widths[] = {144, 120, 84, 144, 120};
    return widths[font] * (wide ? 2 : 1);
}

/* Word's selected font after resolving its printer stand-in. */
static int wanted_font(int number) {
    if (number >= 0 && number < 8) return number;
    return number >= 8 && number <= 63 ? 3 : 0;
}

/* Spells the ASCII stand-ins independently of the output writer. */
static int ascii_letter(uint16_t letter) {
    static const char accents[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";
    static const char signs[] = " !cL*Y|S\"ca\"--R-o+23'uP.,1o\"????";
    if (letter >= 0xC0 && letter <= 0xFF) return accents[letter - 0xC0];
    if (letter > 0xA0 && letter < 0xC0) return signs[letter - 0xA0];
    if (letter >= 0x2500 && letter < 0x2580) {
        if (letter == 0x2550) return '=';
        if (letter == 0x2500 || letter == 0x2501) return '-';
        return letter == 0x2502 || letter == 0x2503 || letter == 0x2551 ? '|' : '+';
    }
    switch (letter) {
    case 0x131: return 'i'; case 0x192: return 'f'; case 0x2017: return '='; case 0x207F: return 'n';
    case 0x2219: return '.'; case 0x2248: return '~'; case 0x2591: return '.'; case 0x2592: return ':'; case 0x25A0: return '*';
    default: return letter >= 0x2580 && letter < 0x25A0 ? '#' : '?';
    }
}

/* Converts just the printer's documented printable letters; the rest have ASCII stand-ins. */
static int wanted_byte(uint16_t letter) {
    int byte;
    if (letter == 0xA0) return ' ';
    if (letter >= 32 && letter <= 126) return letter;
    byte = expected_codes->code_page ? byte_from_letter(letter, expected_codes->code_page) : -1;
    return byte >= 128 && byte >= expected_codes->first_letter && byte <= expected_codes->last_letter ? byte : ascii_letter(letter);
}

/* Records one expected visible strike. */
static void expect_ink(int32_t left, int32_t top, int byte, int number, int flags, int copies) {
    Ink *item = memory_resize(NULL, sizeof *item);
    require(item != NULL, "no memory for check's expected ink");
    item->left = left; item->top = top; item->byte = byte;
    item->font = number; item->looks = flags; item->copies = copies; item->is_stroke = 0;
    item->next = ink; ink = item;
    expected += (unsigned)copies;
}

/* Records a frame's stroke, unless it is a rule's under a corner or a side; those take the place of a rule's that came first. */
static void expect_stroke(int32_t left, int32_t top, int byte, int is_rule) {
    Ink *item;
    for (item = ink; item; item = item->next)
        if (item->is_stroke && item->left == left && item->top == top && (is_rule || item->is_stroke == 2)) {
            if (!is_rule) { item->byte = byte; item->is_stroke = 1; }
            return;
        }
    expect_ink(left, top, byte, 0, 0, 1);
    ink->is_stroke = is_rule ? 2 : 1;
}

/* Derives expected letters directly from the layout runs, treating stretched rules as continuous printer letters. */
static void expect_run(void *context, const PrintRun *run) {
    int count = run->count, number, flags, selected = wanted_font(run->look.font);
    int32_t left = run->left - expected_codes->left;
    const int border = run->advance && is_stroke(run->letters[0]);
    (void)context;
    if (last_font >= 0 && last_top == run->top && last_font != selected) saw_mixed = 1;
    last_font = selected; last_top = run->top;
    if (run->look.bold && selected == 2) saw_condensed_bold = 1;
    if (run->look.strike) saw_strike = 1;
    if (run->look.baseline > 0) saw_raised = 1;
    if (border) {
        /* On whole Pica letters: halves go left. A rule reaches from behind the letter of one end's corner to that of the other end's. */
        const int32_t right = left + run->width;
        selected = 0;
        if (left >= 0) {
            if (run->count == 1 && run->width <= 144) { left = (left + 71) / 144 * 144; count = 1; }
            else {
                left = left < 72 ? 0 : ((left - 1) / 144 + 1) * 144;
                count = (int)((right - 1) / 144 + 1 - left / 144);
            }
        } else count = 1;
        if (count < 1) count = 1;
    }
    flags = border ? 0 : (run->look.bold && selected != 2 ? BOLD_INK : 0) |
        (run->look.italic ? ITALIC_INK : 0) | (run->look.underlines ? UNDER_INK : 0) |
        (run->look.baseline > 0 ? RAISED_INK : run->look.baseline < 0 ? LOWERED_INK : 0);
    for (number = 0; number < count; ++number) {
        const uint16_t letter = run->letters[border ? (int32_t)number * run->count / count : number];
        const int width = border ? 144 : printer_letter_width(run->look.font, run->look.bold, run->look.italic,
                                                            run->look.half_points, letter);
        if (run->top >= expected_codes->top && left >= 0 &&
            (!expected_codes->line_width || left + width <= expected_codes->line_width)) {
            const int byte = wanted_byte(letter);
            const int original = byte_from_letter(letter, expected_codes->code_page);
            if (letter != ' ' && letter != 0xA0 && (letter < 32 || letter >= 127) &&
                !(letter >= 0x2500 && letter < 0x2580) &&
                (!expected_codes->code_page || original < 128 || original < expected_codes->first_letter ||
                 original > expected_codes->last_letter)) ++expected_replaced;
            if (byte != ' ' && border) expect_stroke(left, run->top - expected_codes->top, byte, count > 1);
            else if (byte != ' ') expect_ink(left, run->top - expected_codes->top, byte, selected, flags,
                                       !border && run->look.bold && selected == 2 ? 2 : 1);
            if (!border && run->look.strike) expect_ink(left, run->top - expected_codes->top, '-', selected, flags, 1);
        } else if (letter != ' ' && letter != 0xA0) ++expected_replaced;
        left += width;
    }
}

/* Compares a printed nonspace with the closest expected strike having the same letter, font and looks. */
static void printed_letter(int byte) {
    Ink *item, *best = NULL;
    int32_t distance = 1000000;
    const int selected = wide ? (font == 0 ? 5 : font == 1 ? 6 : 7) : font;
    require(byte >= 32 && byte != 127 && (byte < 128 || (byte >= 160 && byte <= 254)), "unexpected letter byte");
    if (byte != ' ') {
        for (item = ink; item; item = item->next) {
            int32_t x = labs((long)(item->left - across)), y = labs((long)(item->top - down));
            if (item->copies && item->byte == byte && item->font == selected && item->looks == looks &&
                x <= physical_width() / 2 && y <= 10 &&
                (x + y < distance || (x + y == distance && item->left < best->left))) { best = item; distance = x + y; } /* Of two l's, the first. */
        }
        if (!best) fprintf(stderr, "unexpected byte %d ('%c'), expected %u, already printed %u\n", byte, byte < 127 ? byte : '?', expected, printed);
        require(best != NULL, "extra or misplaced letter, or wrong font/looks (limits: half a letter across, 10 twips down)");
        --best->copies;
        ++printed;
    }
    across += physical_width();
}

/* Ends a sheet and verifies that every expected strike was consumed exactly once. */
static void end_sheet(void) {
    while (ink) {
        Ink *item = ink;
        if (item->copies) fprintf(stderr, "missing byte %d at %ld,%ld font %d looks %d, copies %d\n", item->byte,
                                 (long)item->left, (long)item->top, item->font, item->looks, item->copies);
        require(!item->copies, "missing ink");
        ink = item->next;
        memory_free(item);
    }
    require(!looks && across == 0, "page ended without looks off and CR");
    ++sheets;
    across = down = 0;
}

/* Checks the next page before the writer starts sending it. No page of the job is retained after FF. */
static int begin_page(unsigned number) {
    PrintOutput output = {NULL, expect_run, NULL, NULL, 0, 0};
    int32_t width, height;
    ++begin_calls;
    if (cancel_page && number == (unsigned)cancel_page) return 1;
    require(!ink, "previous page was not finished");
    last_font = -1;
    if (print_paper(pages, number - 1, &width, &height)) {
        ++wanted_sheets;
        require(print_page(pages, number - 1, &output), "cannot obtain expected page");
    }
    return 0;
}

/* Acts on the second byte of an ESC command. Only commands listed in dmp133.epf exist here. */
static void escape_code(int byte) {
    switch (byte) {
    case 21: break;                         /* CR alone. */
    case 72: case 52: case 66: case 83: case 64: case 16: command = byte; parameter = 1; return;
    case 15: require(!looks, "looks left on before wide off"); wide = 0; break;
    case 14: require(!looks, "looks left on before wide on"); wide = 1; break;
    case 19: case 23: case 20: case 18: case 29:
        require(!looks, "looks left on before font select");
        font = byte == 19 ? 0 : byte == 23 ? 1 : byte == 20 ? 2 : byte == 18 ? 3 : 4;
        break;
    case 54: line_height = 24; break;
    case 31: looks |= BOLD_INK; break;
    case 32: looks &= ~BOLD_INK; break;
    case 88: looks &= ~(RAISED_INK | LOWERED_INK); break;
    default: require(0, "unknown ESC command");
    }
    command = 0;
}

/* Executes a parameter of one of the handful of commands the description documents. */
static void command_parameter(int byte) {
    switch (command) {
    case 72: require(byte == 0, "unknown skip-at-fold parameter"); break;
    case 52: require(byte == 66 && !down && !across, "the top of the sheet set elsewhere, or another length"); break;
    case 66: require(byte <= 1, "unknown italic parameter"); looks = (looks & ~ITALIC_INK) | (byte ? ITALIC_INK : 0); break;
    case 83:
        require(byte <= 1, "unknown raised/lowered parameter");
        looks = (looks & ~(RAISED_INK | LOWERED_INK)) | (byte ? LOWERED_INK : RAISED_INK); break;
    case 64: require(byte > 0, "zero line height"); line_height = byte; break;
    case 16:
        require(!wide || font == 0 || font == 1 || font == 3, "absolute place in a font whose steps were not measured");
        require(!looks, "absolute place with looks on");
        if (parameter == 1) { high_byte = byte; parameter = 2; return; }
        across = ((int32_t)high_byte * 256 + byte) * step_twips[font]; break;
    default: require(0, "unexpected command parameter");
    }
    command = parameter = 0;
}

static int is_marked; /* 1 while the writer says that its bytes belong to one code, or 2 in jobs that don't say. */

/* Checks that codes are marked one after the other, and that the printer waits for no more bytes when one is complete. */
static void mark_code(int begins) {
    require(is_marked == !begins, "codes marked wrongly");
    require(!parameter && command != 27, "a code was marked before it was complete");
    is_marked = begins;
}

/* Receives the writer's bytes, preserving font, looks, feed height and the physical head and paper positions. */
static void put(int byte) {
    require(byte >= 0 && byte <= 255, "not a byte");
    if (parameter) { command_parameter(byte); return; }
    if (command == 27) { escape_code(byte); return; }
    switch (byte) {
    case 27: require(is_marked, "a code that isn't marked"); command = 27; break;
    case 15: looks |= UNDER_INK; break;
    case 14: looks &= ~UNDER_INK; break;
    case '\r': require(!looks, "looks on at CR"); across = 0; break;
    case '\n': require(!looks && across == 0, "LF without a preceding CR"); down += line_height * 10L; break;
    case '\f': end_sheet(); break;
    default: require(byte >= 32 && byte != 127, "unknown control byte (including backspace)"); printed_letter(byte); break;
    }
}

/* Counts structural controls, excluding command parameters, before giving the bytes to the same independent emulator. */
static void fixture_put(int byte) {
    is_marked = 2;
    ++fixture_bytes;
    if (!parameter && command != 27) {
        if (byte == '\r') ++fixture_returns;
        if (byte == '\n') ++fixture_feeds;
    }
    put(byte);
}

/* Takes output when a test only needs to know that cancellation sent no bytes. */
static void count_byte(int byte) { (void)byte; ++fixture_bytes; }

/* Cancels after a chosen number of polls, or never when below zero. */
static int must_stop(void) {
    if (stop_after > 0) --stop_after;
    return stop_after == 0;
}

/* Resets the independent printer and counters for another complete job. */
static void reset_printer(void) {
    require(!ink, "check leaked expected ink");
    font = wide = looks = command = parameter = high_byte = 0;
    across = down = 0; line_height = 24;
    sheets = wanted_sheets = printed = expected = begin_calls = 0;
    expected_replaced = 0;
    last_font = -1;
}

/* Reports the paragraph settings that occur in the document, including those supplied by its style sheet. */
static void note_paragraphs(const Document *document) {
    TextReader reader;
    uint32_t place, until;
    reader_begin(&reader, document, 0);
    for (place = 0; place < document->length; place = until > place ? until : place + 1) {
        const unsigned number = paragraph_format_at(&reader, place, &until);
        size_t length;
        const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(document->shown_sheet, number), &length);
        const int spacing = paragraph_property(bytes, length, LINE_SPACING);
        if (paragraph_property(bytes, length, ALIGNMENT) == ALIGN_JUSTIFIED) saw_justified = 1;
        if (spacing >= 0) saw_exact = 1;
    }
}

/* Prints and checks one document, including the exact final printer state and form-feed count. */
static void check_document(const Document *document, const PrinterCodes *codes) {
    TextWishes wishes = {0, 0, 0, 0, 1, 1, begin_page, must_stop, put, mark_code};
    uint32_t replaced;
    reset_printer();
    expected_codes = codes;
    note_paragraphs(document);
    pages = print_begin(document);
    require(pages != NULL, "cannot lay out document");
    is_marked = 0;
    require(code_pages_write(pages, NULL, &wishes, codes, &replaced) == TEXT_WRITTEN, "job failed");
    require(sheets == wanted_sheets && sheets > 0, "wrong form-feed count");
    require(!command && !parameter && !looks && font == 0 && !wide && line_height == 24, "wrong final printer state");
    require(expected == printed && !ink, "wrong number of printed strikes");
    require(replaced == expected_replaced, "wrong stand-in/clipping count");
    print_end(pages);
    printf("%s: %u pages, %u strikes; condensed bold=%d strikeout=%d raised=%d mixed fonts=%d justified=%d exact height=%d\n",
           checking, sheets, printed, saw_condensed_bold, saw_strike, saw_raised, saw_mixed, saw_justified, saw_exact);
}

/* Applies a single letter property to an edit range. */
static void format_letters(Editor *editor, uint32_t from, uint32_t to, int property, int value) {
    int values[LETTER_PROPERTIES], index;
    for (index = 0; index < LETTER_PROPERTIES; ++index) values[index] = MIXED;
    values[property] = value;
    require(edit_format_letters(editor, from, from, to, values) >= 0, "cannot format made-up letters");
}

/* Exercises fractional feeds with no drift, reversed runs, 200 letters on a line, clipping and safe ASCII stand-ins. */
static void direct_runs(const PrinterCodes *codes) {
    static uint16_t letters[200];
    static const uint16_t rule[] = {0x2500};
    TextWishes wishes = {0, 0, 0, 0, 0, 0, NULL, NULL, fixture_put, NULL};
    uint32_t replaced;
    unsigned index;
    unsigned long before;
    for (index = 0; index < 200; ++index) letters[index] = (uint16_t)('A' + index % 26);
    letters[5] = ' '; letters[6] = 0xA0; letters[7] = 0xE9; letters[8] = 8; letters[9] = 127; letters[10] = 0x2550;
    memset(fixture_runs, 0, sizeof fixture_runs);
    fixture_count = 12;
    for (index = 0; index < 9; ++index) {
        PrintRun *run = &fixture_runs[index];
        run->letters = letters; run->count = 16;
        run->left = index == 5 ? 9001 : index == 0 ? 600 : 743;
        run->top = 113 + (int32_t)index * 257;
        run->look.font = (uint8_t)(index % 8);
        run->look.half_points = 24;
        run->look.bold = 1;
        run->look.italic = run->look.underlines = 1;
        run->look.baseline = index & 1 ? 6 : -6;
        run->width = run->count * printer_letter_width(run->look.font, 1, 1, 24, 'A');
    }
    fixture_runs[2].count = 160;
    fixture_runs[2].left = 720;
    fixture_runs[2].width = 160 * 84L;
    fixture_runs[9] = fixture_runs[2];
    fixture_runs[9].letters = letters + 160;
    fixture_runs[9].count = 40;
    fixture_runs[9].left += fixture_runs[2].width;
    fixture_runs[9].width = 40 * 84;
    fixture_runs[8].letters = rule;
    fixture_runs[8].count = 1;
    fixture_runs[8].width = 2101;
    fixture_runs[8].advance = 2101;
    fixture_runs[10] = fixture_runs[0];
    fixture_runs[10].top = -3;
    fixture_runs[11] = fixture_runs[1];
    fixture_runs[11].left = 4203;
    fixture_runs[11].look.font = 0;
    fixture_runs[11].look.strike = 1;
    reset_printer(); expected_codes = codes;
    fixture_bytes = fixture_returns = fixture_feeds = 0;
    for (index = 0; index < fixture_count; ++index) expect_run(NULL, &fixture_runs[index]);
    require(fixture_write(NULL, NULL, &wishes, codes, &replaced) == TEXT_WRITTEN, "direct runs failed");
    require(sheets == 1 && !ink && expected == printed && replaced == expected_replaced, "direct run counts differ");
    require(font == 0 && !wide && !looks && line_height == 24, "direct runs left printer state on");
    /* Fail both line and run allocations, and a later allocation after some runs were already copied. */
    before = memory_in_use();
    wishes.put = count_byte;
    for (index = 0; index < 4; ++index) {
        allocations_left = (int)index;
        fixture_bytes = 0;
        require(fixture_write(NULL, NULL, &wishes, codes, &replaced) == TEXT_NO_MEMORY, "allocation failure not reported");
        require(!fixture_bytes && memory_in_use() == before, "partial page sent or leaked after allocation failure");
    }
    allocations_left = -1;
    fixture_count = 0;
    wishes.put = fixture_put;
    reset_printer(); fixture_bytes = fixture_returns = fixture_feeds = 0;
    require(fixture_write(NULL, NULL, &wishes, codes, &replaced) == TEXT_WRITTEN, "empty fixture failed");
    require(sheets == 1 && !printed && fixture_returns == 1 && !fixture_feeds && !replaced, "empty page was not just the CR that begins a job, and FF");
    puts("direct runs: fractional 257-twip spacing, 200-letter line, clipping, stand-ins, empty page and allocation failures covered");
}

/* Checks the documented fallbacks without fine placement, fine feeds or selected look codes, against hand-computed places. */
static void missing_codes(const PrinterCodes *codes) {
    static const uint16_t letter[] = {'A'};
    PrinterCodes limited = *codes;
    TextWishes wishes = {0, 0, 0, 0, 0, 0, NULL, NULL, fixture_put, NULL};
    uint32_t replaced;
    int underlined;
    limited.place.count = limited.line_height.count = 0;
    limited.look_begins[LOOK_BOLD_CODE].count = limited.look_begins[LOOK_ITALIC_CODE].count = 0;
    limited.look_begins[LOOK_RAISED_CODE].count = limited.look_begins[LOOK_LOWERED_CODE].count = 0;
    fixture_count = 1;
    memset(fixture_runs, 0, sizeof fixture_runs);
    fixture_runs[0].letters = letter; fixture_runs[0].count = 1;
    fixture_runs[0].left = 900; fixture_runs[0].top = 357; fixture_runs[0].width = 144;
    fixture_runs[0].look.half_points = 24;
    fixture_runs[0].look.bold = fixture_runs[0].look.italic = 1;
    fixture_runs[0].look.baseline = 6;
    for (underlined = 1; underlined >= 0; --underlined) {
        if (!underlined) limited.look_begins[LOOK_UNDERLINE_CODE].count = 0;
        reset_printer(); expected_codes = &limited;
        /* 180 twips right rounds to one Pica space; 357 down rounds to one sixth. Italic falls back to underline if available. */
        expect_ink(144, 240, 'A', 0, underlined ? UNDER_INK : 0, 1);
        require(fixture_write(NULL, NULL, &wishes, &limited, &replaced) == TEXT_WRITTEN && !ink && !replaced,
                "missing-code fallback failed");
        require(sheets == 1 && font == 0 && !wide && !looks, "missing-code fallback left printer state on");
    }
    expected_codes = codes;
    puts("missing codes: nearest spaces/sixths, italic underline and omitted looks covered");
}

/* Checks both kinds of cancellation before a single byte can leave the writer. */
static void cancellations(const Document *document, const PrinterCodes *codes) {
    TextWishes wishes = {0, 0, 0, 0, 0, 0, begin_page, NULL, count_byte, NULL};
    uint32_t replaced;
    pages = print_begin(document);
    require(pages != NULL, "cannot lay out cancellation check");
    fixture_bytes = 0; cancel_page = 1;
    require(code_pages_write(pages, NULL, &wishes, codes, &replaced) == TEXT_STOPPED && !fixture_bytes, "begin_page cancellation failed");
    cancel_page = 0;
    wishes.begin_page = NULL; wishes.must_stop = must_stop;
    stop_after = 1;
    require(code_pages_write(pages, NULL, &wishes, codes, &replaced) == TEXT_STOPPED && !fixture_bytes, "must_stop cancellation failed");
    stop_after = -1;
    print_end(pages);
}

/* Supplies missing coverage with actual edits: mixed fonts, condensed bold, strikeout, raised letters and justified exact-height lines. */
static void made_up(const PrinterCodes *codes) {
    static const char words[] = "Mixed fonts and raised letters, with condensed bold and strikeout. Justified words fill each line at an exact height. ";
    Editor editor;
    Document document;
    uint32_t cursor = 0;
    int index, values[PARAGRAPH_PROPERTIES];
    require(document_begin(&document), "cannot begin made-up document");
    editor_begin(&editor, &document);
    for (index = 0; index < 10 * (int)(sizeof words - 1); ++index)
        require(edit_letter(&editor, &cursor, (unsigned char)words[index % (sizeof words - 1)]) == EDIT_DONE, "cannot type made-up words");
    for (index = 0; index < PARAGRAPH_PROPERTIES; ++index) values[index] = MIXED;
    values[ALIGNMENT] = ALIGN_JUSTIFIED;
    values[LINE_SPACING] = 257; /* A non-sixth, non-integral number of 144ths; many rows expose cumulative rounding. */
    require(edit_format_paragraphs(&editor, 0, 0, cursor, values) >= 0, "cannot set justified exact-height paragraph");
    format_letters(&editor, 0, cursor, FONT_NUMBER, 0);
    format_letters(&editor, 0, 20, FONT_NUMBER, 2);
    format_letters(&editor, 0, 20, BOLD, 1);
    format_letters(&editor, 5, 12, STRIKE, 1);
    format_letters(&editor, 15, 18, RAISED_HALF_POINTS, 6);
    format_letters(&editor, 20, 30, FONT_NUMBER, 1);
    format_letters(&editor, 22, 27, ITALIC, 1);
    format_letters(&editor, 30, 35, FONT_NUMBER, 5);
    format_letters(&editor, 30, 35, DOUBLE_UNDERLINE, 1);
    format_letters(&editor, 35, 40, RAISED_HALF_POINTS, -6);
    check_document(&editor.document, codes);
    require(saw_condensed_bold && saw_strike && saw_raised && saw_mixed && saw_justified && saw_exact, "missing made-up coverage");
    cancellations(&editor.document, codes);
    direct_runs(codes);
    missing_codes(codes);
    editor_free(&editor);
}

/* Loads one document with DMP-133 widths, or constructs the extra coverage, and leaves all memory accounted for. */
int main(int count, char **arguments) {
    Document document;
    PrinterCodes codes;
    const char *problem;
    if (count != 2) return 2;
    checking = arguments[1];
    require(store_open(32) && formats_open(), "cannot start check");
    require(!printer_begin("ep") && !printer_choose("dmp133.epf") && !printer_breaks(1), "cannot load DMP-133 widths");
    require(!printer_codes_read(&codes), "cannot read DMP-133 codes");
    if (!strcmp(checking, "--made-up")) made_up(&codes);
    else {
        require(document_open(&document, checking, &problem), "cannot open document");
        check_document(&document, &codes);
        document_free(&document);
    }
    printer_codes_free(&codes);
    printer_breaks(0);
    printer_end();
    formats_close();
    store_close();
    require(!memory_in_use(), "memory left after check");
    return 0;
}
