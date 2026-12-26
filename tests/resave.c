/* Opens and saves one file, reporting errors and checking that all memory is released. */
#include "../src/word_file.h"
#include "../src/text_file.h"
#include "../src/store.h"
#include "../src/memory.h"
#include <stdio.h>

/* Runs a single conversion with a small shared disk cache. */
int main(int argc, char **argv) {
    Document document;
    const char *problem = NULL;
    int result = 1;
    if (argc != 3) { fputs("usage: resave IN OUT\n", stderr); return 2; }
    if (!store_open(8) || !formats_open()) problem = "There isn't enough memory to open this document.";
    else if (document_open(&document, argv[1], &problem)) {
        if (word_save(&document, argv[2], 0, &problem)) result = 0;
        document_free(&document);
    }
    if (problem) puts(problem);
    formats_close();
    store_close();
    if (memory_in_use()) { fprintf(stderr, "Memory left over: %lu\n", memory_in_use()); return 3; }
    return result;
}
