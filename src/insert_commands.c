/* What the commands of the Insert menu do with the window: they open a box, change the document and show the result. */
#include "file_box.h"
#include "insert_boxes.h"
#include "list_boxes.h"
#include "window_parts.h"
#include <string.h>
#include <time.h>
#include <unistd.h>

/* The annotation box begins with what it had last. */
static AnnotationChoice annotation_choice;

/* Adds a number to a text, with a zero before it if it needs two digits. */
static void append_digits(char *text, size_t room, int number, int needs_two) {
    char digits[8];
    size_t place = sizeof digits - 1;
    digits[place] = 0;
    do { digits[--place] = (char)('0' + number % 10); number /= 10; } while (number);
    if (needs_two && place == sizeof digits - 2) digits[--place] = '0';
    append_text(text, room, digits + place);
}

/* The text an annotation begins with: a comma, the date and the time, as Word 5.5 writes them. But Word shows the year
   2026 as 126. */
static void write_stamp(char *text, size_t room, const AnnotationChoice *choice) {
    const time_t now = time(NULL);
    const struct tm *clock = localtime(&now);
    text[0] = 0;
    if (choice->has_date || choice->has_time) append_text(text, room, *choice->mark ? ", " : " ");
    if (choice->has_date) {
        append_digits(text, room, clock->tm_mon + 1, 0);
        append_text(text, room, "/");
        append_digits(text, room, clock->tm_mday, 0);
        append_text(text, room, "/");
        append_digits(text, room, clock->tm_year + 1900, 0);
    }
    if (choice->has_time) {
        if (choice->has_date) append_text(text, room, ", ");
        append_digits(text, room, clock->tm_hour % 12 ? clock->tm_hour % 12 : 12, 0);
        append_text(text, room, ":");
        append_digits(text, room, clock->tm_min, 1);
        append_text(text, room, clock->tm_hour < 12 ? " AM" : " PM");
    }
    append_text(text, room, " ");
}

/* Shows what an insertion did, or says why it wasn't done. */
static void show_insertion(Window *window, int result, uint32_t old_length) {
    explain(window, result);
    if (result == EDIT_DONE) follow_insertion(window, old_length);
}

/* Goes to a place that may be far away. */
static void go_to(Window *window, uint32_t place) {
    window->cursor = place;
    window->is_selecting = 0;
    window->wanted_column = -1;
    edit_cursor_moved(window->editor);
}

/* Insert > Break. */
static void break_command(Window *window, uint32_t from, uint32_t to) {
    const Backdrop backdrop = window_backdrop(window);
    const uint32_t old_length = window->editor->document.length;
    int kind;
    if (note_around(window->editor, window->cursor)) { show_problem(window, "Break", "A footnote can't hold a break."); return; }
    kind = break_box(&backdrop);
    if (kind >= 0) show_insertion(window, insert_break(window->editor, &window->cursor, from, to, kind), old_length);
}

/* Insert > Footnote and Annotation. In a note's text they go back to its number. */
static void note_command(Window *window, int is_annotation, uint32_t to) {
    const Backdrop backdrop = window_backdrop(window);
    const uint32_t old_length = window->editor->document.length;
    uint32_t place = window->cursor;
    char stamp[48] = " ";
    if (note_around(window->editor, place)) {
        if (note_other_end(window->editor, &place)) go_to(window, place);
        return;
    }
    if (is_annotation) {
        if (!annotation_box(&backdrop, &annotation_choice)) return;
        write_stamp(stamp, sizeof stamp, &annotation_choice);
    }
    /* The number belongs behind the words it explains. */
    show_insertion(window, insert_note(window->editor, &window->cursor, to, is_annotation ? annotation_choice.mark : NULL, stamp), old_length);
}

/* Insert > Bookmark. */
static void bookmark_command(Window *window, uint32_t from, uint32_t to) {
    const Backdrop backdrop = window_backdrop(window);
    int result;
    window->notice[0] = 0;
    result = bookmark_box(&backdrop, window->editor, window->cursor, &from, &to, window->notice, sizeof window->notice);
    if (result < 0) { explain(window, result); return; }
    if (*window->notice) window->message = window->notice;
    if (result != BOOKMARK_GO_TO) return;
    go_to(window, to);
    window->anchor = from;
    window->is_selecting = from < to;
}

/* Says "Inserted NAME" or the like. */
static void show_inserted(Window *window, const char *text, const char *path) {
    window->notice[0] = 0;
    append_text(window->notice, sizeof window->notice, text);
    append_text(window->notice, sizeof window->notice, file_name(path));
    window->message = window->notice;
}

/* How wide the text is around the cursor, in twips. */
static int32_t width_at_cursor(Window *window) {
    enum { TWIPS_PER_COLUMN = 144 };
    const TextLine line = line_from(&window->breaker, line_containing(&window->breaker, window->cursor));
    const int columns = line.right_edge - line.left_edge;
    return (int32_t)(columns > 0 ? columns : 1) * TWIPS_PER_COLUMN;
}

/* Insert > File and Picture: both begin with choosing a file. */
static void file_command(Window *window, int is_picture, uint32_t from, uint32_t to) {
    const Backdrop backdrop = window_backdrop(window);
    const uint32_t old_length = window->editor->document.length;
    const char *problem = NULL;
    char *path = memory_resize(NULL, PATH_ROOM);
    int is_text = 0, result, chosen;
    if (!path) { explain(window, EDIT_NO_ROOM); return; }
    path[0] = 0;
    chosen = file_box(&backdrop, is_picture ? BOX_INSERT_PICTURE : BOX_INSERT_FILE, path, &is_text);
    redraw_all(window);
    if (chosen) {
        result = is_picture ? picture_box(&backdrop, window->editor, &window->cursor, from, to, path, window->path, width_at_cursor(window)) :
            insert_file(window->editor, &window->cursor, from, to, path, &problem);
        redraw_all(window);
        if (result != EDIT_DONE && access(path, F_OK) != 0) {
            char text[PATH_ROOM + 16] = "Can't open ";
            append_text(text, sizeof text, path);
            show_problem(window, is_picture ? "Insert Picture" : "Insert File", text);
        } else if (problem && result != EDIT_DONE) show_problem(window, "Insert File", problem);
        else show_insertion(window, result, old_length);
        if (result == EDIT_DONE) show_inserted(window, is_picture ? "Inserted a link to " : "Inserted ", path);
        if (result == EDIT_DONE && problem) window->message = problem;
    }
    memory_free(path);
}

/* Insert > Index Entry. The selection stays on the same words. */
static void index_entry_command(Window *window, uint32_t from, uint32_t to) {
    const Backdrop backdrop = window_backdrop(window);
    const uint32_t old_length = window->editor->document.length, anchor = window->anchor;
    const int was_selecting = window->is_selecting;
    uint32_t moved = 0;
    const int result = index_entry_box(&backdrop, window->editor, &window->cursor, from, to, &moved);
    show_insertion(window, result, old_length);
    if (result != EDIT_DONE || !was_selecting) return;
    window->anchor = anchor + moved;
    window->is_selecting = 1;
}

/* Insert > Index and Table of Contents. */
static void list_command(Window *window, int kind) {
    const Backdrop backdrop = window_backdrop(window);
    const uint32_t old_length = window->editor->document.length;
    ListLook look;
    if (!list_box(&backdrop, window->editor, kind, &look)) return;
    redraw_all(window);
    paint_message(window, "Working out the pages..."); /* A long document takes a while. */
    screen_show();
    show_insertion(window, make_list(window->editor, &window->cursor, kind, &look), old_length);
}

void insert_command(Window *window, int command) {
    const Backdrop backdrop = window_backdrop(window);
    uint32_t from, to;
    selection_range(window, &from, &to);
    switch (command) {
    case COMMAND_BREAK: break_command(window, from, to); break;
    case COMMAND_FOOTNOTE: note_command(window, 0, to); break;
    case COMMAND_ANNOTATION: note_command(window, 1, to); break;
    case COMMAND_INSERT_FILE: file_command(window, 0, from, to); break;
    case COMMAND_PICTURE: file_command(window, 1, from, to); break;
    case COMMAND_INDEX_ENTRY: index_entry_command(window, from, to); break;
    case COMMAND_INDEX: list_command(window, LIST_INDEX); break;
    case COMMAND_CONTENTS: list_command(window, LIST_CONTENTS); break;
    case COMMAND_HEADING: {
        const uint32_t old_length = window->editor->document.length;
        show_insertion(window, heading_box(&backdrop, window->editor, &window->cursor, from, to), old_length);
        break;
    }
    case COMMAND_BOOKMARK: bookmark_command(window, from, to); break;
    case COMMAND_PAGE_NUMBERS: explain(window, page_numbers_box(&backdrop, window->editor, window->cursor, from, to)); break;
    }
    redraw_all(window);
}
