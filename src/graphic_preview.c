/* Print Preview on a screen that can show dots, converted from ui/graphic_preview.cpp: the pages as they will look on paper. */
#include "preview.h"
#include "graphic_screen.h"
#include "page_image.h"
#include "page_list.h"
#include "picture_file.h"
#include "preferences.h"
#include "printer.h"
#include "settings.h"
#include "view_settings.h"
#include <string.h>

#ifdef __WATCOMC__
#define STRIP_BYTES 12000u
#define LETTER_BYTES 20000ul
#else
#define STRIP_BYTES 1u     /* As few rows as the screen takes at a time. */
#define LETTER_BYTES 1000000ul
#endif
enum { EDGE = 6 };         /* Dots around a page. */
enum { MOST_SHOWN = 8 };   /* Pages. */
enum { LEAVE, GO_ON, BEGIN_ANEW, FAILED };
static const char no_memory[] = "there isn't enough memory for pictures";

/* A page in view. */
typedef struct {
    PageList list;
    int32_t left, top, width, paper_width, paper_height; /* On the screen in dots, and the paper in twips. */
} ShownPage;

typedef struct {
    Preview *preview;
    PageImage *image;
    int width, height, bar; /* The dots for pages, and above and below them for the title and the keys, if the screen has no text. */
    int is_whole;          /* 1 for whole pages, 0 for as wide as there is room for. */
    int32_t scale;         /* The dots for the widest page. */
    int32_t place;         /* Twips from the first page's top to the window's. */
    unsigned page;         /* The one that takes up the middle. */
    unsigned strip_bytes;  /* For the dots of a strip. */
    char path[PATH_ROOM];  /* Of a picture. */
    const char *problem;
} GraphicView;

/* ---- What the drawing asks for ---- */

static int shape_of(void *context, int font) { (void)context; return printer_font_shape(font); }
static int width_of(void *context, const PrintLook *look, uint16_t letter) {
    (void)context;
    return printer_letter_width(look->font, look->bold, look->italic, look->half_points, letter);
}
static const char *path_of(void *context, const char *name) {
    GraphicView *view = context;
    return picture_find(name, view->preview->window->path, view->path, sizeof view->path) ? view->path : NULL;
}

/* ---- Places ---- */

static int32_t dots_of(const GraphicView *view, int32_t twips) { return twips * view->scale / view->preview->widest; } /* Only for places near the screen. */
static int32_t twips_of(const GraphicView *view, int32_t dots) { return dots * view->preview->widest / view->scale; }
static int32_t top_of(const GraphicView *view, unsigned page) {
    return preview_top(view->preview, page, 0) * PRINT_ROW + (int32_t)page * twips_of(view, 2 * EDGE);
}

/* The page at a place. */
static unsigned page_at(const GraphicView *view, int32_t place) {
    unsigned page = preview_page_at(view->preview, place / PRINT_ROW, 0);
    while (page && top_of(view, page) > place) --page;
    return page;
}

/* Works out how large pages are shown: an inch needn't be larger than on paper by far. */
static void choose_scale(GraphicView *view) {
    enum { MOST_DOTS_PER_INCH = 150, TWIPS_PER_INCH = 1440, LEAST = 50 };
    const int32_t largest = view->preview->widest * MOST_DOTS_PER_INCH / TWIPS_PER_INCH;
    view->scale = view->width - 2 * EDGE;
    if (view->scale > largest) view->scale = largest;
    if (view->is_whole) {
        const int32_t fitting = (view->height - 2 * EDGE) * view->preview->widest / view->preview->highest;
        if (view->scale > fitting) view->scale = fitting;
    }
    if (view->scale < LEAST) view->scale = LEAST;
}

/* Keeps the view on the pages, and counts those that are in it. */
static void place_view(GraphicView *view) {
    Preview *preview = view->preview;
    const int32_t room = twips_of(view, view->height);
    int32_t lowest;
    if (view->place < 0) view->place = 0;
    while (!preview->is_counted && top_of(view, preview->count) < view->place + room) preview_count(preview, preview->count, 0);
    lowest = top_of(view, preview->count) - room;
    if (preview->is_counted && view->place > lowest) view->place = lowest > 0 ? lowest : 0;
    view->page = page_at(view, view->place + room / 2);
}

/* ---- Drawing ---- */

/* Lists what is printed on the visible parts of the pages. Returns how many there are. */
static int list_pages(GraphicView *view, ShownPage *shown) {
    enum { HIGHEST_LETTER = 1280, LOWEST_LETTER = 640 }; /* Twips that a large letter reaches above and below its line. */
    Preview *preview = view->preview;
    const int32_t room = twips_of(view, view->height);
    unsigned page = page_at(view, view->place);
    int count = 0;
    for (; page < preview->count && count < MOST_SHOWN && top_of(view, page) < view->place + room; ++page, ++count) {
        const int32_t from = view->place - top_of(view, page) - LOWEST_LETTER - PRINT_ROW, until = view->place + room - top_of(view, page) + HIGHEST_LETTER;
        ShownPage *next = &shown[count];
        memset(next, 0, sizeof *next);
        if (!print_paper(preview->pages, page, &next->paper_width, &next->paper_height)) break;
        page_list_record(&next->list, preview->pages, page, from > 0 ? from : 0, until);
        if (next->list.has_failed) view->problem = no_memory;
        next->width = dots_of(view, next->paper_width);
        next->left = (view->width - next->width) / 2;
        next->top = view->bar + EDGE + dots_of(view, top_of(view, page) - view->place);
    }
    return count;
}

static const char *keys_of(const GraphicView *view) {
    return view->is_whole ? "PgUp/PgDn, arrows  Move    Home/End  First/last page    W  Page width    Esc  Close" :
                            "PgUp/PgDn, arrows  Move    Home/End  First/last page    W  Whole page    Esc  Close";
}

/* Draws the title and the keys as a part of the picture. */
static void draw_bars(const GraphicView *view) {
    enum { GRAY = 13, SIZE = 12, FOOT = 5, MARGIN = 8 };
    const int32_t bottom = view->bar + view->height;
    char text[96] = "Print Preview: ", place[PLACE_ROOM];
    page_image_bar(view->image, 0, view->bar, GRAY);
    page_image_bar(view->image, bottom, bottom + view->bar, GRAY);
    append_text(text, sizeof text, file_name(view->preview->window->path));
    preview_place(view->preview, view->page, place);
    page_image_write(view->image, text, MARGIN, view->bar - FOOT, SIZE, 1);
    page_image_write(view->image, place, view->width - MARGIN - (int)strlen(place) * SIZE * 3 / 5, view->bar - FOOT, SIZE, 0);
    page_image_write(view->image, keys_of(view), MARGIN, bottom + view->bar - FOOT, SIZE, 0);
}

/* Draws and shows strips between two rows. Stops when a key is pressed, unless they are few. */
static void draw_strips(GraphicView *view, const ShownPage *shown, int count, int from, int until) {
    const int step = graphic_step(), most = page_image_rows(view->image) / step * step;
    int row, number;
    for (row = from; row < until && !view->problem; row += most) {
        const int rows = until - row < most ? until - row : most;
        if (count && row > from && screen_key_waiting()) return; /* The next picture is wanted sooner. */
        page_image_strip(view->image, row, rows);
        for (number = 0; number < count; ++number) {
            const ShownPage *page = &shown[number];
            page_list_play(&page->list, page_image_page(view->image, page->left, page->top, (int)page->width, page->paper_width, page->paper_height));
        }
        if (view->bar) draw_bars(view);
        if (page_image_has_colors(view->image)) graphic_use_colors();
        if (page_image_failed(view->image)) view->problem = no_memory;
        else if (!graphic_show(row, rows, page_image_dots(view->image))) view->problem = "the screen didn't take the picture";
    }
}

/* Draws all that is in view. */
static void draw_view(GraphicView *view) {
    ShownPage *shown = memory_resize(NULL, MOST_SHOWN * sizeof *shown);
    int count, number;
    if (!shown) { view->problem = no_memory; return; }
    count = list_pages(view, shown);
    draw_strips(view, shown, count, 0, view->height + 2 * view->bar);
    for (number = 0; number < count; ++number) page_list_free(&shown[number].list);
    memory_free(shown);
}

/* Shows the page's number, which changes when all are counted. */
static void show_place(GraphicView *view) {
    if (view->bar) { draw_strips(view, NULL, 0, 0, view->bar); return; }
    preview_bars(view->preview, view->page, keys_of(view));
    screen_show();
}

/* Draws and shows the box that says how many pages are counted, over the middle of a picture without rows of text. */
static void show_counting(GraphicView *view) {
    enum { WIDTH = 304, HEIGHT = 88, TITLE = 24, SIZE = 14, INSIDE = 16, EDGES = 2 };
    const int left = (view->width - WIDTH) / 16 * 8, top = view->bar + (view->height - HEIGHT) / 2, until = top + HEIGHT;
    const int step = page_image_rows(view->image);
    char text[PLACE_ROOM];
    int row;
    preview_counted_text(view->preview, text);
    for (row = top; row < until && !view->problem; row += step) {
        const int rows = until - row < step ? until - row : step;
        const PrintOutput *output;
        PrintShade shade;
        page_image_strip(view->image, row, rows);
        /* A page as large as the screen, so that its twips are dots. */
        output = page_image_page(view->image, 0, 0, view->width, view->width, view->height + 2 * view->bar);
        shade.left = left; shade.width = WIDTH; shade.top = top; shade.height = HEIGHT; shade.percent = 100;
        output->shade(output->context, &shade);
        shade.left += EDGES; shade.width -= 2 * EDGES; shade.top += EDGES; shade.height = TITLE - 2 * EDGES; shade.percent = 25;
        output->shade(output->context, &shade);
        shade.top = top + TITLE; shade.height = HEIGHT - TITLE - EDGES; shade.percent = 0;
        output->shade(output->context, &shade);
        page_image_write(view->image, "Counting the pages", left + INSIDE, top + TITLE - 8, SIZE, 1);
        page_image_write(view->image, text, left + INSIDE, top + TITLE + 24, SIZE, 0);
        page_image_write(view->image, "Esc  Cancel", left + INSIDE, top + TITLE + 50, SIZE, 0);
        if (page_image_failed(view->image)) view->problem = no_memory;
        else if (!graphic_show_part(row, rows, left, WIDTH, page_image_dots(view->image))) view->problem = "the screen didn't take the picture";
    }
}

/* Counts all pages, with a box that says how far it is. Returns what preview_count_step() does. */
static uint32_t count_all(GraphicView *view) {
    uint32_t result = view->preview->is_counted;
    int height, width, row;
    if (result) return result;
    if (view->bar) {
        while (!result && !view->problem) {
            show_counting(view); /* If that fails, the pages are drawn again, or shown as text. */
            result = preview_count_step(view->preview);
        }
        return result;
    }
    result = preview_count_all(view->preview);
    screen_size(&height, &width);
    for (row = 1; row < height - 1; ++row) screen_fill(row, 0, width, ' ', color_for(COLOR_PAGE));
    graphic_forget(); /* The box took away a part of the picture. */
    return result;
}

/* ---- Keys ---- */

/* Goes on by a window's height, or if whole pages are shown by a page. */
static void turn(GraphicView *view, int by) {
    unsigned page = view->page;
    if (!view->is_whole) { view->place += by * twips_of(view, view->height * 9L / 10); return; }
    if (by > 0) preview_count(view->preview, page + 1, 0);
    if (by < 0 && page) --page;
    if (by > 0 && page + 1 < view->preview->count) ++page;
    view->place = top_of(view, page);
}

/* Does what a key or the mouse asks. */
static int use_key(GraphicView *view, uint32_t key) {
    const int32_t line = twips_of(view, view->height / 12);
    if (key == 27 || (key == KEY_MOUSE && preview_close_clicked(view->preview))) return LEAVE;
    if (key == KEY_RESIZED) return BEGIN_ANEW;
    if (key == KEY_MOUSE) view->place += mouse_wheel() / 3 * line;
    if (key == KEY_UP) view->place -= line;
    if (key == KEY_DOWN) view->place += line;
    if (key == KEY_PAGE_UP) turn(view, -1);
    if (key == KEY_PAGE_DOWN || key == ' ') turn(view, 1);
    if (key == KEY_HOME) view->place = 0;
    if (key == KEY_END) {
        const uint32_t counted = count_all(view);
        if (counted == KEY_RESIZED) return BEGIN_ANEW;
        if (counted == 1) view->place = top_of(view, view->preview->count - 1);
    }
    if (key == 'w' || key == 'W') {
        view->is_whole = !view->is_whole;
        choose_scale(view);
        view->place = top_of(view, view->page); /* The page looked at, from its top. */
    }
    return GO_ON;
}

/* Prepares the letters and the room for a strip. Returns 0 if there isn't enough memory, or no letters. */
static int open_image(GraphicView *view) {
    PageImageSources sources;
    char fonts[PATH_ROOM];
    sources.context = view;
    sources.shape = shape_of;
    sources.letter_width = width_of;
    sources.picture_path = path_of;
    printer_font_folder(fonts, sizeof fonts);
    page_image_close(view->image);
    view->image = page_image_open(view->width, view->strip_bytes, LETTER_BYTES, fonts, &sources);
    if (view->image && preview_is_quick()) page_image_quick(view->image);
    return view->image && page_image_rows(view->image) >= graphic_step();
}

/* When memory ran out: goes on with half as much for a strip, which is only slower. Returns 0 if that can't be done. */
static int save_memory(GraphicView *view) {
    if (view->problem != no_memory || view->strip_bytes / 2 < (unsigned)view->width * (unsigned)graphic_step()) return 0;
    view->strip_bytes /= 2;
    if (!open_image(view)) return 0;
    view->problem = NULL;
    return 1;
}

/* Shows pages until the user leaves or the screen changes. */
static int show_pages(GraphicView *view) {
    int result = GO_ON;
    choose_scale(view);
    view->place = top_of(view, view->preview->first_page);
    while (result == GO_ON) {
        place_view(view);
        if (!view->bar) show_place(view);
        if (!screen_key_waiting()) draw_view(view);
        if (view->problem && save_memory(view)) continue;
        if (view->problem) return FAILED;
        while (!view->preview->is_counted && !screen_key_waiting()) {
            preview_count(view->preview, view->preview->count + COUNT_STEP - 1, 1);
            show_place(view);
            if (view->problem && !save_memory(view)) return FAILED;
        }
        result = use_key(view, screen_key());
    }
    view->preview->first_page = view->page;
    return result;
}

/* Prepares the screen and the letters. Returns 0 if that can't be done. */
static int open_view(GraphicView *view, const char *mode) {
    int height, width, row;
    if (!graphic_open(mode, &view->problem)) return 0;
    screen_use_mouse(graphic_covers_text() ? 0 : view_settings.mouse);
    view->bar = graphic_covers_text() ? 18 : 0; /* Without rows of text around the pages, the title and the keys are part of the picture. */
    view->width = graphic_width();
    view->height = graphic_height() - 2 * view->bar;
    if (!view->bar) {
        screen_size(&height, &width);
        for (row = 1; row < height - 1; ++row) screen_fill(row, 0, width, ' ', color_for(COLOR_PAGE));
        screen_refresh_colors(); /* All of it is sent again. */
    }
    view->strip_bytes = (unsigned)view->width * (unsigned)graphic_step();
    if (view->strip_bytes < STRIP_BYTES) view->strip_bytes = STRIP_BYTES;
    if (open_image(view)) return 1;
    view->problem = "no fonts folder, or not enough memory";
    return 0;
}

int graphic_preview(Preview *preview, const char **reason) {
    char mode[24] = "";
    int result;
    GraphicView *view = memory_resize(NULL, sizeof *view);
    if (!view) { *reason = no_memory; return 0; }
    settings_read("preview_screen", mode, sizeof mode);
    memset(view, 0, sizeof *view);
    view->preview = preview;
    do {
        result = open_view(view, mode) ? show_pages(view) : FAILED;
        page_image_close(view->image);
        view->image = NULL;
        graphic_close();
        screen_refresh_colors();
        screen_use_mouse(view_settings.mouse);
    } while (result == BEGIN_ANEW);
    *reason = view->problem;
    memory_free(view);
    return result == LEAVE;
}

/* ---- Trying a screen ---- */

/* Draws some rows of the test picture: a frame along all edges, sixteen grays and what to do. */
static int test_strips(PageImage *image, int from, int until, const char *mode, int seconds) {
    const int width = graphic_width(), height = graphic_height();
    int row, number;
    for (row = from; row < until; row += page_image_rows(image)) {
        const int rows = until - row < page_image_rows(image) ? until - row : page_image_rows(image);
        const PrintOutput *output;
        PrintShade shade;
        char text[40] = "Going back by itself in ";
        page_image_strip(image, row, rows);
        output = page_image_page(image, 2, 2, width - 4, width - 4, height - 4);
        shade.top = height / 2;
        shade.height = height / 4;
        shade.width = (width - 4) / 16;
        for (number = 0; number < 16; ++number) {
            shade.left = number * shade.width;
            shade.percent = (unsigned)number * 100 / 15;
            output->shade(output->context, &shade);
        }
        page_image_write(image, mode, 24, 60, 28, 1);
        page_image_write(image, "Can you read this, with a line along all four edges?", 24, 100, 16, 0);
        page_image_write(image, "Press Enter to use this screen, or any other key to go back.", 24, 125, 16, 0);
        add_digits(text, (unsigned)seconds);
        page_image_write(image, text, 24, 150, 16, 0);
        if (page_image_failed(image) || !graphic_show(row, rows, page_image_dots(image))) return 0;
    }
    return 1;
}

int graphic_try(const char *mode) {
    enum { SECONDS = 10, TENTHS = 10, COUNT_FROM = 135, COUNT_UNTIL = 160 };
    const char *reason;
    char fonts[PATH_ROOM];
    PageImage *image;
    int seconds, is_fine, is_kept = 0;
    screen_use_mouse(0);
    if (graphic_open(mode, &reason)) {
        printer_font_folder(fonts, sizeof fonts);
        image = page_image_open(graphic_width(), 12000, 12000, fonts, NULL);
        is_fine = image && test_strips(image, 0, graphic_height(), mode, SECONDS);
        for (seconds = SECONDS; is_fine && seconds; --seconds) {
            if (seconds < SECONDS) is_fine = test_strips(image, COUNT_FROM, COUNT_UNTIL, mode, seconds);
            if (screen_key_within(TENTHS)) { is_kept = screen_key() == 13; break; }
        }
        page_image_close(image);
        graphic_close();
        screen_refresh_colors();
    }
    screen_use_mouse(view_settings.mouse);
    return is_kept;
}
