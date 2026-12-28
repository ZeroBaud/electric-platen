/* Lists what is printed on each page of a document. tests/looks.txt has the sums of these lists. */
#include "fixed_time.h"
#include "../src/formats.h"
#include "../src/print_pages.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/text_file.h"
#include "../src/word_file.h"
#include <stdio.h>

static unsigned page_number;

/* Lists some letters. */
static void list_run(void *context, const PrintRun *run) {
    int number;
    (void)context;
    printf("%u run %ld %ld %ld %d %d%d%d%d%d %d %d [", page_number, (long)run->top, (long)run->left, (long)run->width, run->advance, run->look.bold,
        run->look.italic, run->look.strike, run->look.underlines, run->look.baseline, run->look.font, run->look.half_points);
    for (number = 0; number < run->count; ++number) {
        const unsigned letter = run->letters[number];
        if (letter < 0x80) putchar((int)letter);
        else if (letter < 0x800) { putchar((int)(0xC0 | letter >> 6)); putchar((int)(0x80 | (letter & 63))); }
        else { putchar((int)(0xE0 | letter >> 12)); putchar((int)(0x80 | (letter >> 6 & 63))); putchar((int)(0x80 | (letter & 63))); }
    }
    puts("]");
}

/* Lists a gray area. */
static void list_shade(void *context, const PrintShade *shade) {
    (void)context;
    printf("%u shade %ld %ld %ld %ld %u\n", page_number, (long)shade->left, (long)shade->top, (long)shade->width, (long)shade->height, shade->percent);
}

/* Lists a row of a picture. */
static void list_picture(void *context, const PrintPicture *picture) {
    (void)context;
    printf("%u picture %ld %ld %ld %d/%d %s\n", page_number, (long)picture->left, (long)picture->top, (long)picture->width, picture->part, picture->parts, picture->name);
}

/* Arguments: a document and a printer's file name. */
int main(int count, char **arguments) {
    const PrintOutput output = {NULL, list_run, list_shade, list_picture, 0, 0x7FFFFFFFL};
    const char *problem;
    Document document;
    PrintPages *pages;
    int32_t width, height;
    if (count != 3 || !store_open(32) || !formats_open()) return 2;
    if (!document_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    problem = printer_begin("ep");
    if (!problem) problem = printer_choose(arguments[2]);
    if (!problem) problem = printer_breaks(1);
    if (problem) { puts(problem); return 1; }
    pages = print_begin(&document);
    if (!pages) return 2;
    for (; print_paper(pages, page_number, &width, &height); ++page_number) {
        printf("%u paper %ld %ld\n", page_number, (long)width, (long)height);
        print_page(pages, page_number, &output);
    }
    if (print_failed(pages)) puts("There isn't enough memory.");
    print_end(pages);
    document_free(&document);
    printer_breaks(0);
    printer_end();
    formats_close();
    store_close();
    return 0;
}
