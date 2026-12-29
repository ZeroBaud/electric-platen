/* Exercise width loading and list where the lines of a document start in Draft view. tests/looks.txt has the sums of these lists. */
#include "fixed_time.h"
#include "../src/lines.h"
#include "../src/paper_lines.h"
#include "../src/edit.h"
#include "../src/properties.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/memory.h"
#include "../src/word_file.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A small font fits twice as many fixed letters, and Layout can retain screen breaks. */
static void check_lines(void) {
    Document document;
    Editor editor;
    LineBreaker breaker;
    TextLine line;
    uint32_t cursor = 0;
    int number, values[MOST_PROPERTIES];
    assert(store_open(32) && formats_open() && document_begin(&document));
    editor_begin(&editor, &document);
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[SIZE_HALF_POINTS] = 12;
    assert(edit_format_letters(&editor, 0, 0, 0, values) >= 0);
    for (number = 0; number < 150; ++number) assert(edit_letter(&editor, &cursor, 'a') == EDIT_DONE);
    lines_begin(&breaker, &editor.document);
    line = line_from(&breaker, 0);
    assert(line.next == 120);
    breaker.uses_screen_breaks = 1;
    line = line_from(&breaker, 0);
    assert(line.next == 60);
    editor_free(&editor);
    formats_close();
    store_close();
}

/* Checks every cached ASCII width against the original paper calculation. */
static void check_ready_widths(void) {
    static const int sizes[] = {1, 17, 24, 39, 144};
    Document document;
    LineBreaker breaker;
    unsigned font, size, flags, letter;
    assert(store_open(32) && formats_open() && document_begin(&document));
    lines_begin(&breaker, &document);
    for (font = 0; font < (unsigned)printer_font_count(); ++font)
        for (size = 0; size < sizeof sizes / sizeof sizes[0]; ++size)
            for (flags = 0; flags < 16; ++flags) {
                const uint16_t *table;
                const char *name;
                PaperLook *look = &breaker.look;
                look->from = 0; look->until = 1;
                look->font = printer_font(font, &name);
                look->half_points = sizes[size];
                look->bold = flags & 1; look->italic = (flags >> 1) & 1;
                look->capitals = (flags >> 2) & 1; look->small_capitals = (flags >> 3) & 1;
                table = printer_ready_widths(look->font, look->half_points, look->bold, look->italic, look->capitals, look->small_capitals);
                assert(table);
                for (letter = 32; letter <= 126; ++letter)
                    assert(table[letter - 32] == paper_letter_width(&breaker, 0, letter));
            }
    document_free(&document);
    formats_close(); store_close();
}

/* New bytes must survive when the store gives back memory, with and without a scratch file, and changes made meanwhile too. */
static void check_lending(void) {
    enum { PAGES = 32 };
    static uint8_t bytes[STORE_PAGE];
    unsigned many, page, round;
    for (many = 3; many <= 90; many += 29) {
        uint32_t start;
        const unsigned long before = memory_in_use();
        assert(store_open(PAGES));
        start = store_reserve((uint32_t)many * STORE_PAGE);
        assert(start != NO_ROOM);
        for (round = 0; round < 3; ++round) {
            const unsigned long full = memory_in_use();
            for (page = 0; page < many; ++page) {
                memset(bytes, (int)(page + round * 7 + 1), sizeof bytes);
                assert(store_write(start + (uint32_t)page * STORE_PAGE, bytes, sizeof bytes));
                if (page == many / 2) store_lend(100);
            }
            assert(memory_in_use() + 20 * STORE_PAGE < full);
            if (round) store_take_back();
            for (page = 0; page < many; ++page) {
                assert(store_read(SCRATCH, start + (uint32_t)page * STORE_PAGE, bytes, sizeof bytes));
                assert(bytes[0] == (uint8_t)(page + round * 7 + 1) && bytes[STORE_PAGE - 1] == bytes[0]);
            }
            store_take_back();
        }
        assert(!store_failed());
        store_close();
        assert(memory_in_use() == before);
    }
}

/* Check width values and ownership, then optionally list a document's lines. */
int main(int count, char **arguments) {
    unsigned long before;
    const char *problem;
    Document document;
    LineBreaker breaker;
    uint32_t start = 0, paragraph_start = 0;
    unsigned paragraph = 0;
    assert(!printer_begin("ep"));
    assert(!printer_choose("pdf.epf"));
    before = memory_in_use();
    assert(printer_is_measured());
    assert(!printer_breaks(1));
    assert(memory_in_use() - before <= 6144);
    assert(printer_letter_width(0, 0, 0, 24, 'A') == 144);
    assert(printer_letter_width(8, 0, 0, 24, 'A') == 160);
    assert(printer_letter_width(9, 0, 0, 24, 'A') == 160);
    if (count == 1) { check_lending(); check_ready_widths(); check_lines(); }
    if (getenv("EP_SCREEN_BREAKS")) assert(!printer_breaks(0));
    if (count > 1) {
        assert(store_open(32) && formats_open());
        if (!word_open(&document, arguments[1], &problem)) { puts(problem); return 2; }
        lines_begin(&breaker, &document);
        for (;;) {
            TextLine line = line_from(&breaker, start);
            printf("%u %lu\n", paragraph, (unsigned long)(start - paragraph_start));
            if (line.final) break;
            assert(line.next > start);
            start = line.next;
            if (line.last) { ++paragraph; paragraph_start = start; }
        }
        document_free(&document);
        formats_close();
        store_close();
    }
    assert(!printer_breaks(0));
    assert(memory_in_use() == before);
    printer_end();
    assert(!memory_in_use());
    if (count == 1) puts("same");
    return 0;
}
