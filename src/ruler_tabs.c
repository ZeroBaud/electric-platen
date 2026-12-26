/* Format > Tabs on Ruler: a marker on the ruler that the arrow keys move, to set and remove tab stops. */
#include "window_parts.h"
#include "dialog.h"
#include "paragraph_boxes.h"
#include "properties.h"
#include "styles.h"
#include <string.h>

enum { TWIPS_PER_CELL = 144, MOST_EDITS = 60 };

/* What was done on the ruler and isn't in the document yet. */
typedef struct {
    FormatChange *edits;
    int count, marker;        /* The marker's column of the page. */
    unsigned format;          /* The paragraph's, with the edits. */
    const char *problem;      /* Shown instead of the keys until the next key, or NULL. */
} RulerDraft;

/* The nearest column to a stop, as the ruler draws it. */
static int cell_of(int twips) { return (int)(((long)twips + TWIPS_PER_CELL / 2) / TWIPS_PER_CELL); }

/* Finds the stop whose mark shows at a column: of several there, the last. Returns its place, or 0. */
static int stop_at(unsigned format, int cell) {
    TabStop stops[MOST_TAB_STOPS];
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, format, &length);
    int number, found = 0;
    const int count = tab_stops(bytes, length, stops);
    for (number = 0; number < count; ++number)
        if (cell_of(stops[number].place) == cell && stops[number].place > found) found = stops[number].place;
    return found;
}

/* The column of the next stop to the right (step 1) or left (-1), or -1. */
static int next_stop(unsigned format, int cell, int step) {
    TabStop stops[MOST_TAB_STOPS];
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, format, &length);
    int number, nearest = -1;
    const int count = tab_stops(bytes, length, stops);
    for (number = 0; number < count; ++number) {
        const int candidate = cell_of(stops[number].place);
        if ((candidate - cell) * step > 0 && (nearest < 0 || (nearest - candidate) * step > 0)) nearest = candidate;
    }
    return nearest;
}

/* Adds an edit, of a stop that stood at `before` or 0, if the paragraph can take it, and else says why not. */
static void add_edit(RulerDraft *draft, int action, int place, int kind, int before) {
    FormatChange *edit = draft->edits + draft->count;
    int value, change, format, problem = 0;
    if (draft->count == MOST_EDITS) { draft->problem = "Press Enter first: too many changes at once."; return; }
    edit->kind = CHANGE_TAB;
    for (value = 0; value < MOST_PROPERTIES; ++value) edit->values[value] = MIXED;
    edit->values[TAB_ACTION] = action;
    edit->values[TAB_PLACE] = place;
    if (action == TAB_SET) edit->values[TAB_KIND] = kind;
    if (before) edit->values[TAB_BEFORE] = before;
    change = change_number(PARAGRAPH_FORMATS, 0, edit);
    format = change < 0 ? change : format_changed(PARAGRAPH_FORMATS, draft->format, (unsigned)change, &problem);
    if (format < 0) problem = EDIT_NO_ROOM;
    if (problem) { draft->problem = problem_text(problem); return; }
    draft->format = (unsigned)format;
    ++draft->count;
}

/* Draws the ruler with its marker, and the keys in the bottom row. */
static void draw_marker(Window *window, RulerDraft *draft, int *first, int *last) {
    const int columns = window->rows[window->cursor_row].line.page_width, first_shown = window->first_column - window->line_left;
    int column;
    window->ruler_preview = (int)draft->format + 1;
    paint_ruler(window);
    hint_draw(draft->problem ? draft->problem : "\xE2\x86\x90\xE2\x86\x92 Tab  Move    L C R D  Set stop    Del  Remove    Enter  OK    Esc  Cancel");
    /* The marker can go as far as the ruler shows. */
    *first = first_shown > 1 ? first_shown : 1;
    *last = first_shown + window->text_width - 1;
    if (*last > columns - 1) *last = columns - 1;
    if (*last < *first) *last = *first;
    if (draft->marker > *last) draft->marker = *last;
    if (draft->marker < *first) draft->marker = *first;
    column = window->text_left + draft->marker - first_shown;
    screen_recolor(window->ruler_row, column, 1, (Colors)(color_reversed(color_for(COLOR_BOX_CHOSEN)) | LOOK_BOLD << LOOK_SHIFT));
    screen_cursor(window->ruler_row, column);
    screen_show();
    window->shown_ruler_format = -1; /* Next time it is drawn without this marker. */
}

/* Does what a key asks, except leaving. */
static void ruler_key(RulerDraft *draft, uint32_t key, int first, int last) {
    static const char letters[] = "lcrd"; /* In the order of Word's codes. */
    const int here = stop_at(draft->format, draft->marker);
    int kind;
    if (key == 9 || key == KEY_SHIFT + 9) {
        const int stop = next_stop(draft->format, draft->marker, key == 9 ? 1 : -1);
        if (stop >= 0) draft->marker = stop;
    } else if (key == KEY_LEFT) --draft->marker;
    else if (key == KEY_RIGHT) ++draft->marker;
    else if (key == KEY_HOME) draft->marker = first;
    else if (key == KEY_END) draft->marker = last;
    else if (key == KEY_DELETE || key == 8 || key == 127) {
        if (here) add_edit(draft, TAB_CLEAR, here, 0, 0);
    } else for (kind = 0; kind < 4; ++kind)
        if (small_letter(key) == (uint32_t)letters[kind]) add_edit(draft, TAB_SET, here ? here : draft->marker * TWIPS_PER_CELL, kind, 0);
}

/* Notes what dragging from one column to another does: sets or moves a stop, or removes one that is off the ruler. */
static void drag_stop(RulerDraft *draft, int from, int to, int is_off) {
    const int grabbed = stop_at(draft->format, from);
    if (is_off) { if (grabbed) add_edit(draft, TAB_CLEAR, grabbed, 0, 0); return; }
    if ((grabbed && from == to) || stop_at(draft->format, to)) return; /* One of the two would be lost. */
    add_edit(draft, TAB_SET, to * TWIPS_PER_CELL, grabbed ? MIXED : 0, grabbed);
}

/* Shows what the ruler would be while the mouse holds a stop, and changes the paragraphs when it lets go. */
int ruler_mouse(Window *window, int *command) {
    FormatChange edit;
    RulerDraft draft;
    uint32_t from, to;
    int result, grabbed, cell = mouse.column - window->text_left + window->first_column - window->line_left;
    const int columns = window->rows[window->cursor_row].line.page_width;
    if (!window->has_ruler) return 0;
    if (mouse.kind == MOUSE_PRESS) {
        window->ruler_grab = 0;
        if (mouse.row != window->ruler_row) return 0;
        if (cell < 0 || cell >= columns) return 1;
        if (mouse.double_click) *command = COMMAND_TABS; /* The first click may just have set a stop; the box shows it. */
        else window->ruler_grab = cell;
        return 1;
    }
    if (!window->ruler_grab) return 0;
    if (cell > columns - 1) cell = columns - 1;
    if (cell < 1) cell = 1;
    draft.edits = &edit;
    draft.count = 0;
    draft.problem = NULL;
    draft.format = shown_paragraph(window->editor->document.shown_sheet, window->rows[window->cursor_row].line.format);
    grabbed = stop_at(draft.format, window->ruler_grab);
    /* A row above or below still counts as the ruler, as a hand is not that steady. */
    drag_stop(&draft, window->ruler_grab, cell, mouse.row > window->ruler_row + 1 || mouse.row < window->ruler_row - 1);
    window->ruler_preview = mouse.kind == MOUSE_MOVE && draft.count ? (int)draft.format + 1 : 0;
    if (mouse.kind == MOUSE_MOVE) return 1;
    window->ruler_grab = 0;
    if (draft.problem) window->message = draft.problem;
    if (!draft.count) return 1;
    selection_range(window, &from, &to);
    result = edit_change_paragraphs(window->editor, window->cursor, from, to, &edit, 1);
    if (result < 0) { window->message = problem_text(result); return 1; }
    if (edit.values[TAB_ACTION] == TAB_CLEAR) window->message = " Tab stop removed";
    else {
        strcpy(window->notice, grabbed ? " Tab stop moved to " : " Tab stop set at ");
        inches_write(window->notice + strlen(window->notice), edit.values[TAB_PLACE]);
        window->message = window->notice;
    }
    refresh_styles(window);
    return 1;
}

/* Waits for keys until Enter (returns 1) or Escape (0). */
static int run_ruler(Window *window, RulerDraft *draft) {
    for (;;) {
        int first, last;
        uint32_t key;
        draw_marker(window, draft, &first, &last);
        key = screen_key();
        draft->problem = NULL;
        if (key == KEY_RESIZED) redraw_all(window);
        else if (key == KEY_MOUSE) { if (mouse_pressed() && mouse.row == window->ruler_row) draft->marker = mouse.column - window->text_left + window->first_column - window->line_left; }
        else if (key == 27) return 0;
        else if (key == 13) return 1;
        else ruler_key(draft, key, first, last);
    }
}

void set_ruler_tabs(Window *window, uint32_t from, uint32_t to) {
    const int was_shown = window->has_ruler;
    RulerDraft draft;
    int result;
    draft.edits = memory_resize(NULL, MOST_EDITS * sizeof *draft.edits);
    if (!draft.edits) { window->message = problem_text(EDIT_NO_ROOM); return; }
    window->has_ruler = 1; /* Shown while it is in use, whatever View says. */
    redraw_all(window);
    draft.count = draft.marker = 0;
    draft.format = shown_paragraph(window->editor->document.shown_sheet, window->rows[window->cursor_row].line.format);
    draft.problem = NULL;
    if (run_ruler(window, &draft) && draft.count) {
        result = edit_change_paragraphs(window->editor, window->cursor, from, to, draft.edits, draft.count);
        window->message = result == EDIT_STYLED ? "Paragraph uses an external style; its tab stops cannot yet be edited" :
            result < 0 ? problem_text(result) : " Tab stops changed";
    }
    window->ruler_preview = 0;
    window->has_ruler = was_shown;
    memory_free(draft.edits);
}
