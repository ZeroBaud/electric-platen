/* New, Open, Save, Save As and leaving, with their questions, as in the C++ version. */
#include "file_box.h"
#include "folder.h"
#include "memory.h"
#include "style_files.h"
#include "text_file.h"
#include "window_parts.h"
#include "word_file.h"
#include "files.h"

#include <string.h>
#include <unistd.h>

enum { LINE_LETTERS = 64, MOST_LINES = 11 };

/* The name at the end of a path. */
const char *file_name(const char *path) {
    const char *name = path;
    if (!*path) return "(Untitled)";
    for (; *path; ++path) if (*path == '/' || *path == '\\' || *path == ':') name = path + 1;
    return name;
}

/* Copies as much of a text as fits behind what `target` holds. */
void append_text(char *target, size_t room, const char *text) {
    const size_t used = strlen(target), length = strlen(text), free_room = room - 1 - used;
    const size_t count = length < free_room ? length : free_room;
    memcpy(target + used, text, count);
    target[used + count] = 0;
}

/* How much of a text goes on its next line: up to a line end, or else a space if it is too long. */
static size_t line_length(const char *text) {
    size_t length = 0, space;
    while (length <= LINE_LETTERS && text[length] && text[length] != '\n') ++length;
    if (length <= LINE_LETTERS) return length;
    for (space = LINE_LETTERS; space && text[space] != ' '; --space) {}
    return space ? space : LINE_LETTERS;
}

/* Shows a message in a box over the document, broken into lines. Returns the chosen button. */
int show_box(Window *window, const char *title, const char *text, const char *const *buttons, int focus) {
    Backdrop backdrop;
    char room[MOST_LINES][LINE_LETTERS + 1];
    const char *lines[MOST_LINES + 1];
    int count = 0, choice;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    while (*text && count < MOST_LINES) {
        const size_t length = line_length(text);
        memcpy(room[count], text, length);
        room[count][length] = 0;
        lines[count] = room[count];
        ++count;
        text += length;
        if (*text == '\n') ++text;
        else while (*text == ' ') ++text;
    }
    lines[count] = NULL;
    choice = ask(&backdrop, title, lines, buttons, focus);
    redraw_all(window);
    return choice;
}

/* Tells the user something in a box that only has OK. */
void show_problem(Window *window, const char *title, const char *text) {
    static const char *const buttons[] = {"OK", NULL};
    show_box(window, title, text, buttons, 0);
}

void show_limits(Window *window) {
    const Document *document = &window->editor->document;
    if (document->cannot_save) show_problem(window, document->text_form ? "Plain text limitations" : "Word file limitations", document->cannot_save);
}

/* Shows "Saved NAME" or the like in the bottom line. */
static void show_done(Window *window, const char *verb, const char *kind) {
    window->notice[0] = 0;
    append_text(window->notice, sizeof window->notice, verb);
    append_text(window->notice, sizeof window->notice, file_name(window->path));
    append_text(window->notice, sizeof window->notice, kind);
    window->message = window->notice;
}

/* Asks before another file is replaced. */
int may_replace(Window *window, const char *path, const char *title) {
    static const char *const buttons[] = {"&Yes", "&No", NULL};
    char text[PATH_ROOM + 32], present[PATH_ROOM];
    if (access(path, F_OK) != 0) return 1;
    if (*window->path && folder_join("", window->path, present, sizeof present) && same_path(path, present)) return 1;
    text[0] = 0;
    append_text(text, sizeof text, file_name(path));
    append_text(text, sizeof text, " already exists.\nReplace it?");
    return show_box(window, title, text, buttons, 1) == 0;
}

/* Lets the user choose where and as what to save. */
static int choose_target(Window *window, char *path, int *is_text) {
    Backdrop backdrop;
    int done;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    done = file_box(&backdrop, BOX_SAVE_AS, path, is_text);
    redraw_all(window);
    return done && may_replace(window, path, "Save As");
}

/* 1 if saving as text would leave out nothing, or the user agrees to that. */
static int may_lose_formats(Window *window) {
    static const char *const buttons[] = {"&Save", "&Cancel", NULL};
    return show_box(window, "Save", "Plain text loses formatting, sections, notes' links, bookmarks and summary. Save anyway?", buttons, 1) == 0;
}

/* Writes the document under a name, as text or as a Word file. */
static int save_as(Window *window, const char *path, int is_text) {
    Document *document = &window->editor->document;
    const uint8_t old_form = document->text_form;
    const char *problem = NULL;
    char old_sheet[sizeof document->style_sheet];
    if (is_text && !old_form) {
        if (!may_lose_formats(window)) {
            show_problem(window, "Save", "Save cancelled; no file was written.");
            return 0;
        }
        document->text_form = usual_text_form() | TEXT_FROM_WORD;
    }
    if (!is_text) document->text_form = 0;
    strcpy(old_sheet, document->style_sheet);
    if (!is_text) styles_document_moved(window->editor, window->path, path);
    if (!word_save(document, path, 1, &problem)) {
        document->text_form = old_form;
        if (!is_text) {
            styles_document_moved(window->editor, path, window->path);
            strcpy(document->style_sheet, old_sheet);
        }
        show_problem(window, "Save", problem);
        return 0;
    }
    if (path != window->path) strcpy(window->path, path);
    edit_saved(window->editor);
    window->shown_unsaved = -1;
    if (old_form && !is_text) window->needs_layout = 1; /* Plain text had a width of its own. */
    show_done(window, "Saved ", is_text ? " (text)" : " (Word document)");
    return 1;
}

int save_command(Window *window, int asks_name) {
    static const char *const buttons[] = {"&Plain text", "&Cancel", NULL};
    const Document *document = &window->editor->document;
    int is_text = document->text_form != 0, done = 0;
    char *path = memory_resize(NULL, PATH_ROOM);
    if (!path) { window->message = "There isn't enough memory for that."; return 0; }
    strcpy(path, window->path);
    if ((!asks_name && *path) || choose_target(window, path, &is_text)) {
        done = 1;
        if (!is_text && !document->text_form && document->cannot_save) {
            done = show_box(window, "Save", "This document contains content we cannot save in Word format.\nSave as plain text instead?", buttons, 1) == 0;
            is_text = 1;
            if (done) done = choose_target(window, path, &is_text);
        }
        if (done) done = save_as(window, path, is_text);
    }
    memory_free(path);
    return done;
}

int may_close(Window *window) {
    static const char *const buttons[] = {"&Save", "&Don't save", "Cancel", NULL};
    char text[PATH_ROOM + 32];
    int choice;
    if (!may_leave_styles(window)) return 0;
    if (!edit_unsaved(window->editor)) return 1;
    text[0] = 0;
    append_text(text, sizeof text, "Save changes to ");
    append_text(text, sizeof text, file_name(window->path));
    append_text(text, sizeof text, "?");
    choice = show_box(window, "Electric Platen", text, buttons, 0);
    if (choice == 1 || (choice == 0 && save_command(window, 0))) return 1;
    style_files_reconsider(window->editor); /* Nothing was closed, so nothing was given up. */
    return 0;
}

/* Puts another document in the place of the present one. Returns what is wrong with its style sheet, or NULL. */
static const char *take_document(Window *window, const Document *document, const char *path) {
    const char *problem;
    editor_free(window->editor);
    editor_begin(window->editor, document);
    strcpy(window->path, path);
    problem = styles_load(window->editor, path);
    show_from_start(window);
    return problem;
}

void new_command(Window *window) {
    Document document;
    if (!may_close(window)) return;
    if (document_new(&document, "")) take_document(window, &document, "");
    else window->message = "There isn't enough memory for that.";
}

void open_command(Window *window) {
    Backdrop backdrop;
    Document document;
    const char *problem = NULL, *sheet_problem;
    char *path;
    int is_text = 0, chosen;
    if (!may_close(window)) return;
    path = memory_resize(NULL, PATH_ROOM);
    if (!path) { window->message = "There isn't enough memory for that."; return; }
    path[0] = 0;
    backdrop.draw = redraw_all;
    backdrop.context = window;
    chosen = file_box(&backdrop, BOX_OPEN, path, &is_text);
    redraw_all(window);
    if (chosen) {
        if (document_open(&document, path, &problem)) {
            sheet_problem = take_document(window, &document, path);
            show_limits(window);
            show_done(window, "Opened ", "");
            if (sheet_problem) window->message = sheet_problem;
        } else if (access(path, F_OK) != 0) {
            char text[PATH_ROOM + 16] = "Can't open ";
            append_text(text, sizeof text, path);
            show_problem(window, "Open", text);
        } else show_problem(window, "Open", problem);
    }
    memory_free(path);
}
