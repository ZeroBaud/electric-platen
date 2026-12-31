#ifndef EP_PAGE_IMAGE_H
#define EP_PAGE_IMAGE_H
/* Draws printed pages as dots, a strip at a time, because a whole picture needs more memory than a small PC has. */
#include "print_pages.h"

enum { PAGE_GRAYS = 16, PAGE_COLORS = 232, PAGE_BLACK = 0, PAGE_WHITE = 15 }; /* The first 16 colors go from black to white. */
typedef struct PageImage PageImage;
/* Where the letters' shapes and widths and the pictures come from. Any of the functions may be NULL. */
typedef struct {
    void *context;
    int (*shape)(void *context, int font);  /* SHAPE_MONO and the others of printer.h. */
    int (*letter_width)(void *context, const PrintLook *look, uint16_t letter); /* In twips. */
    int (*letter_size)(void *context, const PrintLook *look); /* In half points; NULL for that of the document. */
    const char *(*picture_path)(void *context, const char *name); /* The file of a linked picture, or NULL. */
} PageImageSources;

uint32_t page_color(int number);            /* As red, green and blue in 24 bits. */
uint8_t nearest_page_color(uint32_t color);
/* For pictures of a width in dots. A strip takes up to `budget` bytes, or fewer if there is less memory; about `kept_bytes`
   go to letters that were drawn before. NULL without memory or fonts. */
PageImage *page_image_open(int width, unsigned budget, unsigned long kept_bytes, const char *font_folder, const PageImageSources *sources);
void page_image_close(PageImage *image);
int page_image_give_back(void); /* For memory_short: drops the letters kept for speed, and the open picture. Not private, because DOS may have to load it first. */
int page_image_rows(const PageImage *image); /* The most a strip can have. */
/* Begins a strip of the picture. Then every page in it is placed, and what is printed there handed to the output returned. */
void page_image_strip(PageImage *image, int32_t row, int rows);
const PrintOutput *page_image_page(PageImage *image, int32_t left, int32_t top, int width, int32_t paper_width, int32_t paper_height);
void page_image_bar(PageImage *image, int32_t top, int32_t bottom, uint8_t color); /* Across the whole picture. */
void page_image_write(PageImage *image, const char *text, int left, int32_t baseline, int size, int is_bold);
const uint8_t *page_image_dots(const PageImage *image);
uint8_t *page_image_room(PageImage *image); /* The memory for a strip's dots, to use for something else between two strips. */
void page_image_quick(PageImage *image); /* Letters begin at whole dots, and pictures are grainy: both take much less time. */
int page_image_has_colors(const PageImage *image); /* 1 if a picture had more than grays. */
int page_image_failed(const PageImage *image); /* 1 if a letter couldn't be drawn. */
#endif
