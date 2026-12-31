/* Draws pages of a document as the preview does and writes their dots. tests/looks.txt has the sums of those.
   Arguments: a document, a printer's file name, the width in dots, the output and perhaps another folder of fonts. */
#include "fixed_time.h"
#include "../src/formats.h"
#include "../src/page_image.h"
#include "../src/page_list.h"
#include "../src/picture_file.h"
#include "../src/printer.h"
#include "../src/store.h"
#include "../src/memory.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *document_path;
/* How high the printer makes its letters. */
static int size_of(void *context, const PrintLook *look) { (void)context; return printer_letter_size(look->font, look->half_points); }
/* What the drawing asks for: a font's family, a letter's width, and where a picture is. */
static int shape_of(void *context, int font) { (void)context; return printer_font_shape(font); }
static int width_of(void *context, const PrintLook *look, uint16_t letter) {
    (void)context;
    return printer_letter_width(look->font, look->bold, look->italic, look->half_points, letter);
}
static const char *path_of(void *context, const char *name) { return picture_find(name, document_path, context, 260) ? context : NULL; }

int main(int count, char **arguments) {
    enum { MOST_PAGES = 12 };
    const int width = count >= 5 ? atoi(arguments[3]) : 0;
    char path[260];
    const PageImageSources sources = {path, shape_of, width_of, size_of, path_of};
    const char *problem;
    Document document;
    PrintPages *pages;
    PageImage *image;
    FILE *output;
    unsigned page;
    int32_t paper_width, paper_height;
    int result = 0;
    if (width < 1 || !store_open(32) || !formats_open()) return 2;
    document_path = arguments[1];
    if (!word_open(&document, arguments[1], &problem)) { puts(problem); return 1; }
    problem = printer_begin("ep");
    if (!problem) problem = printer_choose(arguments[2]);
    if (!problem) problem = printer_breaks(1);
    if (problem) { puts(problem); return 1; }
    pages = print_begin(&document);
    image = page_image_open(width, (unsigned)width * 37, 20000, count == 6 ? arguments[5] : "fonts", &sources);
    output = fopen(arguments[4], "wb");
    if (!pages || !output) return 2;
    if (!image) result = 1; /* A damaged font may be refused. */
    for (page = 0; image && page < MOST_PAGES && print_paper(pages, page, &paper_width, &paper_height); ++page) {
        const int height = (int)((int64_t)paper_height * width / paper_width);
        PageList list;
        int row;
        memset(&list, 0, sizeof list);
        page_list_record(&list, pages, page, 0, 0);
        for (row = 0; row < height; row += 37) {
            const int rows = height - row < 37 ? height - row : 37;
            page_image_strip(image, row, rows);
            page_list_play(&list, page_image_page(image, 0, 0, width, paper_width, paper_height));
            fwrite(page_image_dots(image), (size_t)width, (size_t)rows, output);
        }
        if (list.has_failed) return 2;
        page_list_free(&list);
    }
    if (image && page_image_failed(image)) { puts("A letter couldn't be drawn."); result = 1; }
    fclose(output);
    page_image_close(image);
    print_end(pages);
    document_free(&document);
    printer_breaks(0);
    printer_end();
    formats_close();
    store_close();
    return memory_in_use() ? 3 : result;
}
