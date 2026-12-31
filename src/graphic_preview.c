/* Print Preview on a screen that can show dots: the pages as they will look on paper. */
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
    unsigned number;
    PageList list;         /* What is printed on the rows being drawn. */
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
    int good_from, good_until; /* The rows of the screen that already show the pages below, if it has no text. */
    unsigned seen_pages[MOST_SHOWN]; /* Where the pages were when they were drawn last. */
    int32_t seen_tops[MOST_SHOWN];
    int seen_count;
    unsigned titled_page, titled_count; /* What the title says, */
    int is_titled;         /* if it was drawn. */
    char path[PATH_ROOM];  /* Of a picture. */
    const char *problem;
} GraphicView;

/* ---- What the drawing asks for ---- */

/* The family of a font: with or without serifs, or like a typewriter's. */
static int shape_of(void *context, int font) { (void)context; return printer_font_shape(font); }
/* How wide the printer makes a letter. */
static int width_of(void *context, const PrintLook *look, uint16_t letter) {
    (void)context;
    return printer_letter_width(look->font, look->bold, look->italic, look->half_points, letter);
}
/* How high the printer makes its letters. */
static int size_of(void *context, const PrintLook *look) { (void)context; return printer_letter_size(look->font, look->half_points); }
/* The full path of a picture that the document names, or NULL if there is no such file. */
static const char *path_of(void *context, const char *name) {
    GraphicView *view = context;
    return picture_find(name, view->preview->window->path, view->path, sizeof view->path) ? view->path : NULL;
}

/* ---- Places ---- */

/* From twips on the paper to dots on the screen, and back. */
static int32_t dots_of(const GraphicView *view, int32_t twips) {
#ifdef _WIN32
    /* Large monitor dimensions, including during resize, can overflow a 32-bit product. */
    return (int32_t)((int64_t)twips * view->scale / view->preview->widest);
#else
    return twips * view->scale / view->preview->widest;
#endif
} /* Only for places near the screen. */
/* Keep the inverse conversion safe on a large Windows monitor too. */
static int32_t twips_of(const GraphicView *view, int32_t dots) {
#ifdef _WIN32
    /* Even 22-inch paper may overflow when multiplied by a large window's dots. */
    return (int32_t)((int64_t)dots * view->preview->widest / view->scale);
#else
    return dots * view->preview->widest / view->scale;
#endif
}
/* Where a page begins, in twips from the top of the first, with the gaps between the sheets. */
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
#ifdef _WIN32
    /* Follow monitor scaling so pages remain readable on a fine monitor. */
    const int32_t largest = (int32_t)((int64_t)view->preview->widest * screen_picture_dpi() / TWIPS_PER_INCH);
#else
    const int32_t largest = view->preview->widest * MOST_DOTS_PER_INCH / TWIPS_PER_INCH;
#endif
    view->scale = view->width - 2 * EDGE;
    if (view->scale > largest) view->scale = largest;
    if (view->is_whole) {
#ifdef _WIN32
        /* A resized window can temporarily have many more dots than the paper. */
        const int32_t fitting = (int32_t)((int64_t)(view->height - 2 * EDGE) * view->preview->widest / view->preview->highest);
#else
        const int32_t fitting = (view->height - 2 * EDGE) * view->preview->widest / view->preview->highest;
#endif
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

/* Finds the pages in view and their places on the screen. Returns how many there are. */
static int place_pages(GraphicView *view, ShownPage *shown) {
    Preview *preview = view->preview;
    const int32_t room = twips_of(view, view->height);
    unsigned page = page_at(view, view->place);
    int count = 0;
    for (; page < preview->count && count < MOST_SHOWN && top_of(view, page) < view->place + room; ++page, ++count) {
        ShownPage *next = &shown[count];
        memset(next, 0, sizeof *next);
        next->number = page;
        if (!print_paper(preview->pages, page, &next->paper_width, &next->paper_height)) break;
        next->width = dots_of(view, next->paper_width);
        next->left = (view->width - next->width) / 2;
        /* The distance between two pages is always the same, so that all can be moved together. */
        if (count) next->top = next[-1].top + dots_of(view, top_of(view, page) - top_of(view, page - 1));
        else {
            next->top = dots_of(view, top_of(view, page) - view->place);
            if (view->bar) next->top &= ~(int32_t)3; /* Mixed colors repeat every four rows. */
            next->top += view->bar + EDGE;
        }
    }
    return count;
}

/* Lists what is printed on the pages between two rows of the screen. */
static void list_pages(GraphicView *view, ShownPage *shown, int count, int from, int until) {
    enum { HIGHEST_LETTER = 1280, LOWEST_LETTER = 640 }; /* Twips that a large letter reaches above and below its line. */
    int number;
    for (number = 0; number < count; ++number) {
        ShownPage *page = &shown[number];
        const int32_t first = twips_of(view, from - page->top) - LOWEST_LETTER - PRINT_ROW, last = twips_of(view, until - page->top) + HIGHEST_LETTER;
        if (last <= 0 || first >= page->paper_height) continue;
        page_list_record(&page->list, view->preview->pages, page->number, first > 0 ? first : 0, last);
        if (page->list.has_failed) view->problem = no_memory;
    }
}

/* The line that explains the keys. */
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

/* Draws and shows a strip. */
static void draw_strip(GraphicView *view, const ShownPage *shown, int count, int row, int rows) {
    int number;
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

/* Draws the pages between two rows, beginning at the rows that are good already. Stops when a key is pressed, if it may. */
static void draw_rows(GraphicView *view, ShownPage *shown, int count, int from, int until, int is_upward, int may_stop) {
    const int step = graphic_step(), most = page_image_rows(view->image) / step * step;
    int done = 0, number;
    list_pages(view, shown, count, from, until);
    while (done < until - from && !view->problem) {
        const int rows = until - from - done < most ? until - from - done : most;
        const int row = is_upward ? until - done - rows : from + done;
        if (done && may_stop && screen_key_waiting()) break; /* The next picture is wanted sooner. */
        draw_strip(view, shown, count, row, rows);
        if (view->problem) break;
        done += rows;
        if (view->bar && is_upward) view->good_from = row;
        if (view->bar && !is_upward) view->good_until = row + rows;
    }
    for (number = 0; number < count; ++number) page_list_free(&shown[number].list);
}

/* The screen has to be drawn as a whole. */
static void forget_picture(GraphicView *view) { view->good_from = view->good_until = view->seen_count = view->is_titled = 0; }

/* Moves what stays in view to its new place, and notes which rows are good then. */
static void keep_picture(GraphicView *view, const ShownPage *shown, int count) {
    const int first = view->bar, last = view->bar + view->height;
    int32_t shift = 0;
    int number, seen, is_found = 0;
    for (number = 0; number < count; ++number)
        for (seen = 0; seen < view->seen_count; ++seen)
            if (view->seen_pages[seen] == shown[number].number) { shift = view->seen_tops[seen] - shown[number].top; is_found = 1; }
    if (is_found && shift && shift < view->height && shift > -view->height) {
        const int from = view->good_from - (int)shift > first ? view->good_from - (int)shift : first;
        const int until = view->good_until - (int)shift < last ? view->good_until - (int)shift : last;
        is_found = from < until && graphic_move(from + (int)shift, from, until - from, page_image_room(view->image), page_image_rows(view->image));
        view->good_from = from;
        view->good_until = until;
    } else if (shift) is_found = 0;
    if (!is_found || view->good_from >= view->good_until) view->good_from = view->good_until = first;
    for (number = 0; number < count; ++number) { view->seen_pages[number] = shown[number].number; view->seen_tops[number] = shown[number].top; }
    view->seen_count = count;
}

/* Draws the title or the keys, which may take more than one strip. */
static void draw_bar(GraphicView *view, int from) {
    const int until = from + view->bar, most = page_image_rows(view->image);
    int row;
    for (row = from; row < until && !view->problem; row += most) draw_strip(view, NULL, 0, row, until - row < most ? until - row : most);
}

/* Draws the title, if it is part of the picture and says something else now; the first time also the keys. */
static void draw_title(GraphicView *view) {
    const unsigned counted = view->preview->is_counted ? (unsigned)-1 : view->preview->count;
    const int bottom = view->bar + view->height;
    if (view->is_titled && view->titled_page == view->page && view->titled_count == counted) return;
    draw_bar(view, 0);
    if (!view->is_titled) draw_bar(view, bottom);
    view->is_titled = !view->problem;
    view->titled_page = view->page;
    view->titled_count = counted;
}

/* Draws all that is in view and isn't on the screen yet. */
static void draw_view(GraphicView *view) {
    const int first = view->bar, last = view->bar + view->height;
    ShownPage *shown = memory_resize(NULL, MOST_SHOWN * sizeof *shown);
    int count, may_stop = 1;
    if (!shown) { view->problem = no_memory; return; }
    count = place_pages(view, shown);
    if (view->bar) {
        keep_picture(view, shown, count);
        draw_title(view);
        /* A few rows are always finished: else none would be left to move while a key is held down. */
        may_stop = view->height - (view->good_until - view->good_from) > view->height / 4;
        if (view->good_from > first && !view->problem) draw_rows(view, shown, count, first, view->good_from, 1, may_stop);
        if (view->good_until < last && !view->problem) draw_rows(view, shown, count, view->good_until, last, 0, may_stop);
    } else {
#ifdef _WIN32
        /* Finish the whole picture; waiting keys are consumed together before the next drawing. */
        draw_rows(view, shown, count, first, last, 0, 0);
#else
        draw_rows(view, shown, count, first, last, 0, 1);
#endif
    }
    memory_free(shown);
}

/* Shows the page's number, which changes when all are counted. */
static void show_place(GraphicView *view) {
    if (view->bar) { draw_title(view); return; }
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
        shade.left = left;
        shade.width = WIDTH;
        shade.top = top;
        shade.height = HEIGHT;
        shade.percent = 100;
        output->shade(output->context, &shade);
        shade.left += EDGES;
        shade.width -= 2 * EDGES;
        shade.top += EDGES;
        shade.height = TITLE - 2 * EDGES;
        shade.percent = 25;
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
        forget_picture(view); /* The box took away a part of it. */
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
        forget_picture(view);
        view->place = top_of(view, view->page); /* The page looked at, from its top. */
    }
    return GO_ON;
}

/* Prepares the letters and the room for a strip, and leaves so many bytes free. Returns 0 if there isn't enough memory, or no letters. */
static int open_image_beside(GraphicView *view, unsigned bytes_left) {
    PageImageSources sources;
    void *for_layout;
    char fonts[PATH_ROOM];
    sources.context = view;
    sources.shape = shape_of;
    sources.letter_size = size_of;
    sources.letter_width = width_of;
    sources.picture_path = path_of;
    printer_font_folder(fonts, sizeof fonts);
    page_image_close(view->image);
    /* A strip takes what it can get. Laying out the pages must still have room to grow afterwards, or counting them would stop early. */
    for_layout = memory_resize(NULL, bytes_left);
    view->image = page_image_open(view->width, view->strip_bytes, LETTER_BYTES, fonts, &sources);
    memory_free(for_layout);
    if (view->image && preview_is_quick()) page_image_quick(view->image);
    return view->image && page_image_rows(view->image) >= graphic_step();
}

/* The same, with much room for the layout if there is that much, or else with as little as it can do with: a PC with little free memory needs that. */
static int open_image(GraphicView *view) {
    enum { MUCH = 16000, LITTLE = 8000 };
    return open_image_beside(view, MUCH) || open_image_beside(view, LITTLE);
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
    forget_picture(view);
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
