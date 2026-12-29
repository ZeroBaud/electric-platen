/* What both kinds of Print Preview need: counting the pages, and the rows above and below them. */
#include "preview.h"
#include "layout_view.h"
#include "memory.h"
#include "printer.h"
#include "properties.h"
#include "store.h"
#include "view_settings.h"
#include <string.h>

enum { MOST_PAGES = 60000 };

void preview_count(Preview *preview, unsigned wanted, int may_stop) {
    int32_t width, height;
    while (!preview->is_counted && preview->count <= wanted) {
        if (may_stop && screen_key_waiting()) return;
        if (!print_paper(preview->pages, preview->count, &width, &height)) { preview->is_counted = 1; return; }
        if (preview->count == MOST_PAGES || !memory_grow((void **)&preview->tops, &preview->tops_room, (size_t)preview->count + 2, sizeof *preview->tops)) {
            preview->is_counted = preview->is_cut_short = 1;
            return;
        }
        if (!preview->count) preview->tops[0] = 0;
        preview->tops[preview->count + 1] = preview->tops[preview->count] + (uint32_t)(height / PRINT_ROW);
        ++preview->count;
    }
}

uint32_t preview_count_step(Preview *preview) {
    preview_count(preview, preview->count + COUNT_STEP - 1, 1);
    if (preview->is_counted) return 1;
    while (screen_key_waiting()) { /* Others are thrown away, such as those of End when it is held down. */
        const uint32_t key = screen_key();
        if (key == 27 || key == KEY_RESIZED) return key;
    }
    return 0;
}

void preview_counted_text(const Preview *preview, char *text) {
    *text = 0;
    add_digits(text, preview->count);
    strcat(text, preview->count == 1 ? " page so far" : " pages so far");
}

uint32_t preview_count_all(Preview *preview) {
    enum { HEIGHT = 5, WIDTH = 34 };
    uint32_t result = preview->is_counted;
    char text[PLACE_ROOM];
    int rows, columns, top, left;
    if (result) return result;
    screen_size(&rows, &columns);
    top = (rows - HEIGHT) / 2;
    left = (columns - WIDTH) / 2;
    panel_draw(top, left, HEIGHT, WIDTH, "Counting the pages");
    hint_draw("Esc  Cancel");
    while (!result) {
        preview_counted_text(preview, text);
        screen_write(top + 2, left + 3, text, strlen(text), color_for(COLOR_BOX)); /* It only gets longer. */
        screen_show();
        result = preview_count_step(preview);
    }
    return result;
}

int32_t preview_top(const Preview *preview, unsigned page, int gap) { return (int32_t)(preview->tops[page] + (uint32_t)page * (unsigned)gap); }

unsigned preview_page_at(const Preview *preview, int32_t row, int gap) {
    unsigned first = 0, behind = preview->count;
    while (behind - first > 1) {
        const unsigned middle = first + (behind - first) / 2;
        if (preview_top(preview, middle, gap) <= row) first = middle;
        else behind = middle;
    }
    return first;
}

void preview_place(const Preview *preview, unsigned page, char *text) {
    *text = 0;
    if (!preview->is_counted) {
        strcpy(text, "Counting pages: ");
        add_digits(text, preview->count);
        strcat(text, "    ");
    }
    strcat(text, "Page ");
    add_digits(text, page + 1);
    if (!preview->is_counted) return;
    strcat(text, preview->is_cut_short || print_failed(preview->pages) ? " of at least " : " of "); /* Without memory the rest can't be counted. */
    add_digits(text, preview->count);
}

void preview_bars(const Preview *preview, unsigned page, const char *keys) {
    char place[PLACE_ROOM];
    int height, width, length;
    screen_size(&height, &width);
    preview_place(preview, page, place);
    length = (int)strlen(place);
    screen_fill(0, 0, width, ' ', color_for(COLOR_FRAME));
    clipped_draw(0, 1, "Print Preview: ", width - 8 - length, 0, color_for(COLOR_FRAME));
    clipped_draw(0, 16, file_name(preview->window->path), width - 23 - length, 0, color_for(COLOR_FRAME));
    if (width > length + 7) screen_write(0, width - 6 - length, place, (size_t)length, color_for(COLOR_FRAME));
    screen_write(0, width - 4, " x ", 3, color_for(COLOR_CLOSE_MARK));
    hint_draw(keys);
    screen_cursor(-1, 0);
}

int preview_close_clicked(const Preview *preview) {
    int height, width;
    (void)preview;
    screen_size(&height, &width);
    return mouse_pressed() && mouse_inside(0, width - 4, 1, 3);
}

/* Says that the pages up to the cursor are being worked out, and how many are done. */
static void show_preparing(unsigned pages) {
    char text[64] = "Preparing the pages";
    if (pages) { strcat(text, ": "); add_digits(text, pages); }
    strcat(text, "...    Esc  Cancel");
    hint_draw(text);
    screen_show();
}

/* Finds the page with the cursor. Returns 0 if the user doesn't want to wait for that. Each page's height is noted on the way,
   while the page is still at hand: only a few are kept, and going back for the heights would lay out all of them again. */
static int find_first_page(Preview *preview) {
    unsigned pages = 0;
    while (!print_reaches(preview->pages, preview->window->cursor)) {
        if (screen_key_waiting() && screen_key() == 27) return 0;
        preview_count(preview, preview->count, 0);
        if (++pages % COUNT_STEP == 0) show_preparing(pages);
    }
    preview->first_page = print_page_with(preview->pages, preview->window->cursor);
    preview_count(preview, preview->first_page, 0);
    if (preview->first_page >= preview->count) preview->first_page = preview->count ? preview->count - 1 : 0;
    return preview->count > 0;
}

/* Shows the pages until the user leaves. Returns what to tell them, or NULL. */
static const char *show_pages(Window *window) {
    static const char no_memory[] = "There isn't enough memory for Print Preview.";
    Preview preview;
    const char *reason = NULL, *problem = NULL;
    memset(&preview, 0, sizeof preview);
    preview.window = window;
    preview.pages = print_begin_kept(&window->editor->document, &window->kept_pages);
    if (!preview.pages) return no_memory;
    print_largest_paper(preview.pages, &preview.widest, &preview.highest);
    if (find_first_page(&preview)) {
        /* All pages that were worked out before are counted at once. */
        preview_count(&preview, print_known(preview.pages) - !print_all_known(preview.pages), 0);
        if (!graphic_preview(&preview, &reason)) text_preview(&preview, reason);
    }
    if (print_failed(preview.pages)) problem = no_memory;
    memory_free(preview.tops);
    print_keep(preview.pages, &window->kept_pages);
    print_end(preview.pages);
    return problem;
}

void preview_command(Window *window) {
    const int has_layout = window->layout != NULL;
    const char *problem;
    show_preparing(0);
    if (has_layout) layout_end(window); /* Its sheets need the memory. */
    store_make_room();
    problem = printer_breaks(1);
    if (!problem) problem = show_pages(window);
    printer_breaks(view_settings.printed_breaks);
    store_take_back();
    if (has_layout && !layout_begin(window)) problem = "There isn't enough memory for Layout view.";
    if (problem) window->message = problem;
}
