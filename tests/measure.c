/* What it takes to open, look at, edit, undo and save a document: pages read from and written to the disk, and memory.
 * measure FILE OUTPUT PAGES */
#include "../src/edit.h"
#include "../src/memory.h"
#include "../src/store.h"
#include "../src/word_file.h"
#include "../src/text_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static unsigned long reads, writes;
static clock_t begun;

/* Tells what was done since the last time. */
static void tell(const char *what) {
    printf("%-34s %7lu read %6lu written %7ld ms  %6lu bytes in use, at most %lu\n", what, store_reads - reads, store_writes - writes,
           (long)((clock() - begun) * 1000L / CLOCKS_PER_SEC), memory_in_use(), memory_most_used());
    reads = store_reads;
    writes = store_writes;
    begun = clock();
}

/* Reads the text and looks of one screen, as drawing would. */
static void look(const Document *document, uint32_t place) {
    TextReader reader;
    uint32_t end = place + 2000 < document->length ? place + 2000 : document->length;
    reader_begin(&reader, document, place);
    format_of_paragraph(&reader, place);
    for (; place < end; ++place) { text_byte(&reader, place); letter_format_at(&reader, place, NULL); }
}

/* Runs the requested document check and returns failure on an error. */
int main(int count, char **arguments) {
    Document document;
    Editor editor;
    const char *problem = NULL;
    uint32_t cursor;
    int step;
    if (count != 4 || !store_open((size_t)atoi(arguments[3])) || !formats_open()) return 2;
    begun = clock();
    if (!document_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    editor_begin(&editor, &document);
    tell("opened");
    look(&editor.document, 0);
    tell("first screen");
    look(&editor.document, editor.document.length > 2000 ? editor.document.length - 2000 : 0);
    tell("last screen");
    cursor = editor.document.length / 2;
    look(&editor.document, cursor);
    tell("middle screen");
    for (step = 0; step < 100; ++step) edit_letter(&editor, &cursor, 'x');
    tell("100 letters typed there");
    for (step = 0; step < 1000; ++step) {
        cursor = (uint32_t)((step * 7919ul) % editor.document.length);
        edit_cursor_moved(&editor);
        edit_letter(&editor, &cursor, 'y');
    }
    tell("1000 letters in different places");
    if (!word_save(&editor.document, arguments[2], 0, &problem)) puts(problem);
    tell("saved");
    while (edit_undo(&editor, &cursor) == EDIT_DONE) {}
    tell("all undone");
    if (!word_save(&editor.document, arguments[2], 0, &problem)) puts(problem);
    tell("saved again");
    editor_free(&editor);
    step = store_failed();
    formats_close();
    store_close();
    return step || problem || memory_in_use();
}
