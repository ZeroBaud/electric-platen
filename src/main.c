/* Electric Platen: edit the Word document or plain text named on the command line. */
#include "edit.h"
#include "memory.h"
#include "screen.h"
#include "store.h"
#include "window.h"
#include "file_box.h"
#include "text_file.h"
#include "printer.h"
#include "settings.h"
#include "start_screen.h"
#include "style_files.h"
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

/* 1 if a setting that is on by default was switched off. */
static int is_switched_off(const char *name) {
    char value[8];
    return settings_read(name, value, sizeof value) && (!strcmp(value, "off") || !strcmp(value, "false") || !strcmp(value, "0"));
}

/* Edits one document. Returns what went wrong before that, or NULL. */
static const char *run(const char *program, const char *path) {
    Document document;
    Editor editor;
    const char *problem, *message;
    if (!store_open(PAGES_IN_MEMORY) || !formats_open()) return "There isn't enough memory for Electric Platen.";
    problem = open_document(&document, path);
    if (problem) return problem;
    editor_begin(&editor, &document);
    settings_begin(program);
    message = printer_begin(program);
    problem = styles_load(&editor, path);
    if (problem) message = problem;
    problem = NULL;
    if (screen_open()) {
        const int shows_start = !*path && !is_switched_off("splash_screen");
        screen_use_mouse(!is_switched_off("mouse"));
        if (shows_start) start_screen_show();
        window_run(&editor, path, message);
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

int main(int argument_count, char **arguments) {
    const char *problem = "Give the name of one document, or none.";
#ifdef __WATCOMC__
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
    if (!problem) return 0;
    fputs(problem, stderr);
    fputs("\n", stderr);
    return 1;
}
