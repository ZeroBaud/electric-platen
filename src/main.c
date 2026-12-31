/* Electric Platen: edit the Word document or plain text named on the command line. */
#include "edit.h"
#include "files.h"
#include "memory.h"
#include "screen.h"
#include "store.h"
#include "window.h"
#include "file_box.h"
#include "text_file.h"
#include "printer.h"
#include "settings.h"
#include "view_settings.h"
#include "color_model.h"
#include "start_screen.h"
#include "style_files.h"
#ifdef _WIN32
#include "font_lists.h"
#endif
#ifdef __WATCOMC__
#include "dos16.h"
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* How many pages of files stay in memory: 16 KB on DOS. */
#ifdef __WATCOMC__
enum { PAGES_IN_MEMORY = 32 };
#else
enum { PAGES_IN_MEMORY = 256 };
#endif

/* Opens the document, or makes a new one if there is no such file. Returns what went wrong, or NULL. */
static const char *open_document(Document *document, const char *path) {
    const char *problem = NULL;
    if (strlen(path) >= PATH_ROOM) return "This name is too long.";
    if (!*path) return document_new(document, path) ? NULL : "There isn't enough memory for Electric Platen.";
    if (access(path, F_OK) == 0) return document_open(document, path, &problem) ? NULL : problem;
    if (errno != ENOENT) return "This file can't be opened.";
    return document_new(document, path) ? NULL : "There isn't enough memory for Electric Platen.";
}

#ifdef _WIN32
static const char letter_size_name[] = "letter_size";

/* The size that was chosen with Ctrl+wheel, in percent, or 0 for automatic: also if the line makes no sense. */
static int read_letter_size(void) {
    char value[16];
    const char *digit;
    int percent = 0;
    if (!settings_read(letter_size_name, value, sizeof value)) return 0;
    for (digit = value; *digit; ++digit) {
        if (*digit < '0' || *digit > '9' || percent > 999) return 0;
        percent = percent * 10 + (*digit - '0');
    }
    return percent;
}

/* Keeps it for the next time. 0 if that failed. */
static int write_letter_size(int percent) {
    char value[16] = "";
    if (percent) append_number(value, percent);
    return settings_write(letter_size_name, percent ? value : "automatic");
}
#endif

/* Edits one document. Returns what went wrong before that, or NULL. */
static const char *run(const char *program, const char *path) {
    Document document;
    Editor editor;
    const char *problem, *message;
#ifdef _WIN32
    int letter_size;
#endif
    if (!store_open(PAGES_IN_MEMORY) || !formats_open()) return "There isn't enough memory for Electric Platen.";
    problem = open_document(&document, path);
    if (problem) return problem;
    editor_begin(&editor, &document);
    settings_begin(program);
    settings_hold();
    view_load();
    color_load();
    message = printer_begin(program);
    { const char *width_problem = printer_breaks(view_settings.printed_breaks);
      if (width_problem) message = width_problem; }
#ifdef _WIN32
    letter_size = read_letter_size();
#endif
    settings_release();
    problem = styles_load(&editor, path);
    if (problem) message = problem;
    problem = NULL;
#ifdef _WIN32
    screen_set_letter_size(letter_size);
#endif
    if (screen_open()) {
        const int shows_start = !*path && view_settings.splash_screen;
        screen_use_mouse(view_settings.mouse);
        if (shows_start) start_screen_show();
        window_run(&editor, path, message);
#ifdef _WIN32
        if (screen_letter_size() != letter_size && !write_letter_size(screen_letter_size())) problem = settings_failure();
#endif
        screen_close();
    } else problem = "Electric Platen can't use this screen.";
    editor_free(&editor);
    return problem;
}

/* Open Watcom's license asks for this in the program itself. NOTICE has the rest. */
#ifdef __WATCOMC__
static const char credits[] = "Electric Platen. Original author: ZeroBaud. GNU GPL version 3 or later.\n"
    "Contains parts of the Open Watcom run-time library, under the Sybase Open\n"
    "Watcom Public License 1.0. Their source code is available under that license\n"
    "at https://github.com/open-watcom/open-watcom-v2\n\n";
#endif

/* Reads the command line, sets everything up, and lets the user edit until the end. */
int main(int argument_count, char **arguments) {
#ifdef _WIN32
    /* What main() gets has lost the letters that the system's code page hasn't got. */
    int owned_count = 0;
    char **owned_arguments = NULL;
    if (!windows_arguments(&owned_count, &owned_arguments)) {
        windows_arguments_free(owned_count, owned_arguments);
        windows_problem("Can't read the command line.");
        return 1;
    }
    argument_count = owned_count;
    arguments = owned_arguments;
#endif
    const char *problem = "Give the name of one document, or none.";
#ifdef __WATCOMC__
    /* On an older PC nothing else may run: all other files are compiled for a 386. */
    if (!dos_has_386() || !dos_has_vga()) {
        fputs("Electric Platen needs a 386 with VGA. For older PCs there is\nElectric-Platen-XT: https://github.com/ZeroBaud/electric-platen-xt\n", stderr);
        return 1;
    }
    dos_begin();
#endif
#ifdef __WATCOMC__
    if (argument_count > 2) fputs(credits, stderr); /* The About box will show it too. */
#endif
    if (argument_count <= 2) problem = run(argument_count ? arguments[0] : "", argument_count == 2 ? arguments[1] : "");
    printer_end();
    settings_end();
    clipping_free();
    styles_close();
    formats_close();
    store_close();
#ifdef _WIN32
    windows_arguments_free(owned_count, owned_arguments);
    if (problem) windows_problem(problem);
    return problem ? 1 : 0;
#else
    if (!problem) return 0;
    fputs(problem, stderr);
    fputs("\n", stderr);
    return 1;
#endif
}
