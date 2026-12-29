/* File > Save as PDF: writes the pages to a PDF file, whichever printer is chosen. */
#include "pdf_command.h"
#include "layout_view.h"
#include "pdf_file.h"
#include "picture_file.h"
#include "printer.h"
#include "store.h"
#include "view_settings.h"
#include <string.h>

/* Finds a linked picture. */
static int find_picture(void *context, const char *name, char *path, size_t room) {
    const Window *window = context;
    return picture_find(name, window->path, path, room);
}

/* Shows how far it is, and sees whether the user gave up. */
static int must_stop(void *context, unsigned page) {
    char text[64] = "Writing page ";
    (void)context;
    add_digits(text, page);
    strcat(text, "...    Esc  Cancel");
    hint_draw(text);
    screen_show();
    return screen_key_waiting() && screen_key() == 27;
}

/* Writes the file with the fonts of the PDF printer. Returns what went wrong, or NULL. */
static const char *write_file(Window *window, const char *path, int *was_stopped) {
    PdfWishes wishes;
    PrintPages *pages;
    const char *problem = printer_breaks(1);
    if (problem) return problem;
    pages = print_begin(&window->editor->document);
    if (!pages) return "There isn't enough memory for that.";
    wishes.title = file_name(window->path);
    wishes.context = window;
    wishes.find_picture = find_picture;
    wishes.must_stop = must_stop;
    problem = pdf_write(pages, path, &wishes, was_stopped);
    print_end(pages);
    return problem;
}

/* Proposes the document's name with another ending. */
static void propose_name(const Window *window, char *path) {
    char *name, *ending;
    strcpy(path, window->path);
    if (!*path) return;
    name = path + (file_name(path) - path);
    ending = strrchr(name, '.');
    if (ending && ending != name) *ending = 0;
    if (strlen(path) + 5 < PATH_ROOM) strcat(path, ".PDF");
    else *path = 0;
}

/* Lets the user choose the file. */
static int choose_file(Window *window, char *path) {
    Backdrop backdrop = window_backdrop(window);
    int is_text = 0, done;
    propose_name(window, path);
    done = file_box(&backdrop, BOX_SAVE_PDF, path, &is_text);
    redraw_all(window);
    return done && may_replace(window, path, "Save as PDF");
}

void pdf_command(Window *window) {
    char *path = memory_resize(NULL, PATH_ROOM), before[PRINTER_NAME_ROOM];
    const int has_layout = window->layout != NULL;
    const char *problem = NULL;
    int was_stopped = 0;
    if (!path) { window->message = "There isn't enough memory for that."; return; }
    if (choose_file(window, path)) {
        if (has_layout) layout_end(window); /* Its sheets need the memory. */
        store_make_room();
        strcpy(before, printer_file());
        printer_breaks(0);
        problem = printer_choose("pdf.epf");
        if (!problem) problem = write_file(window, path, &was_stopped);
        printer_breaks(0);
        if (*before) printer_choose(before);
        printer_breaks(view_settings.printed_breaks);
        store_take_back();
        if (has_layout && !layout_begin(window)) window->message = "There isn't enough memory for Layout view.";
        redraw_all(window);
        if (problem) show_problem(window, "Save as PDF", problem);
        else {
            window->notice[0] = 0;
            append_text(window->notice, sizeof window->notice, was_stopped ? "No PDF file was written" : "Saved ");
            if (!was_stopped) append_text(window->notice, sizeof window->notice, file_name(path));
            window->message = window->notice;
        }
    }
    memory_free(path);
}
