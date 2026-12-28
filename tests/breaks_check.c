/* Exercise width loading and list where the lines of a document start in Draft view. tests/looks.txt has the sums of these lists. */
#include "fixed_time.h"
#include "../src/lines.h"
#include "../src/edit.h"
#include "../src/properties.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/memory.h"
#include "../src/word_file.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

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
    if (count == 1) check_lines();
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
