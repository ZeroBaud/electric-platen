/* Writes a document as plain text for a printer, for check.py to compare with the list of what print_check prints. */
#include "fixed_time.h"
#include "../src/formats.h"
#include "../src/memory.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/text_file.h"
#include "../src/text_pages.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <stdlib.h>

static int steps_left = -1; /* Until the user gives up; below 0 they never do. */

/* Gives up when it is time. */
static int must_stop(void) {
    if (steps_left > 0) --steps_left;
    return steps_left == 0;
}

/* Arguments: a document, the file to write, the first and last page, the place whose page is wanted or -1, 1 for the PC's letters or 2 for those with backspaces,
   and after how many steps to give up, or -1. Prints the result and how many letters have stand-ins. */
int main(int count, char **arguments) {
    TextWishes wishes = {0, 0, 0, 0, 0, 0, NULL, must_stop, NULL, NULL};
    const char *problem;
    Document document;
    PrintPages *pages;
    uint32_t replaced;
    int result;
    if (count != 8 || !store_open(32) || !formats_open()) return 2;
    if (!document_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    printer_begin("ep");
    printer_use_plain();
    wishes.first = (unsigned)atoi(arguments[3]);
    wishes.last = (unsigned)atoi(arguments[4]);
    wishes.is_one_place = atol(arguments[5]) >= 0;
    wishes.place = wishes.is_one_place ? (uint32_t)atol(arguments[5]) : 0;
    wishes.has_pc_letters = atoi(arguments[6]) != 0;
    wishes.has_backspaces = atoi(arguments[6]) == 2;
    steps_left = atoi(arguments[7]);
    pages = print_begin(&document);
    if (!pages) return 2;
    result = text_pages_write(pages, arguments[2], &wishes, &replaced);
    print_end(pages);
    printf("%d %lu\n", result, (unsigned long)replaced);
    document_free(&document);
    printer_end();
    formats_close();
    store_close();
    return memory_in_use() != 0;
}
