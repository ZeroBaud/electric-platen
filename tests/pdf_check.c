/* Writes a document as a PDF file, for check.py to read back with other programs. */
#include "../src/formats.h"
#include "../src/memory.h"
#include "../src/pdf_file.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/text_file.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <string.h>

/* Finds a picture in the document's folder. */
static int find_picture(void *context, const char *name, char *path, size_t room) {
    const char *document = context, *slash = strrchr(document, '/');
    const size_t length = slash ? (size_t)(slash - document) + 1 : 0;
    if (length + strlen(name) >= room) return 0;
    memcpy(path, document, length);
    strcpy(path + length, name);
    return 1;
}

/* Arguments: a document, a printer's file name and the PDF file to write. */
int main(int count, char **arguments) {
    PdfWishes wishes = {"check", NULL, find_picture, NULL, NULL};
    const char *problem;
    Document document;
    PrintPages *pages;
    int was_stopped;
    if (count != 4 || !store_open(32) || !formats_open()) return 2;
    if (!document_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    wishes.context = arguments[1];
    problem = printer_begin("ep");
    if (!problem) problem = printer_choose(arguments[2]);
    if (!problem) problem = printer_breaks(1);
    if (problem) { puts(problem); return 1; }
    pages = print_begin(&document);
    if (!pages) return 2;
    problem = pdf_write(pages, arguments[3], &wishes, &was_stopped);
    if (problem) puts(problem);
    print_end(pages);
    document_free(&document);
    printer_breaks(0);
    printer_end();
    formats_close();
    store_close();
    return problem != NULL || memory_in_use() != 0;
}
