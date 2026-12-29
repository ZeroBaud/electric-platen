/* Edit > Go To lives in its own DOS overlay; only its invocation stays resident. */
#include "go_to.h"
#include "layout_view.h"
#include <string.h>

static const char *const kinds[] = {"Page", "Section", "Footnote", "Annotation", "Bookmark", NULL};
static int last_kind;             /* Remember the choice, without retaining the box's memory. */

/* Accept decimal numbers without overflowing a 16-bit int or a 32-bit text count. */
static uint32_t read_number(const char *text) {
    uint32_t number = 0;
    if (!*text) return 0;
    for (; *text; ++text) {
        unsigned digit;
        if (*text < '0' || *text > '9') return 0;
        digit = (unsigned)(*text - '0');
        if (number > (0xFFFFFFFFUL - digit) / 10) return 0;
        number = number * 10 + digit;
    }
    return number;
}

/* Copy bookmark names into temporary memory so a form can use its ordinary choice list. */
static int load_bookmarks(GoToDraft *draft) {
    uint32_t room;
    char *name;
    int number;
    draft->bookmark_count = bookmark_list(draft->window->editor, &draft->bookmarks);
    if (draft->bookmark_count < 0) return 0;
    room = ((uint32_t)draft->bookmark_count + 1) * sizeof *draft->names +
           (uint32_t)draft->bookmark_count * (LONGEST_BOOKMARK_NAME + 1);
    if (room > 60000UL) return 0;
    draft->names = memory_resize(NULL, (size_t)room);
    if (!draft->names) return 0;
    name = (char *)(draft->names + draft->bookmark_count + 1);
    for (number = 0; number < draft->bookmark_count; ++number) {
        size_t length;
        const uint8_t *bytes = format_bytes(NAMES, draft->bookmarks[number].name, &length);
        if (length > LONGEST_BOOKMARK_NAME) length = LONGEST_BOOKMARK_NAME;
        draft->names[number] = name;
        memcpy(name, bytes, length);
        name[length] = 0;
        name += length + 1;
    }
    draft->names[draft->bookmark_count] = NULL;
    return 1;
}

/* Change the second field and its cheap range together when the kind changes. Public for box.c. */
void go_to_changed(void *context, BoxField *fields, int field) {
    GoToDraft *draft = context;
    Window *window = draft->window;
    uint32_t largest = 0;
    int kind;
    if (field != 0) return;
    for (kind = 0; kinds[kind] && strcmp(fields[0].value, kinds[kind]); ++kind) {}
    draft->kind = last_kind = kind;
    fields[1].label = kind == GO_BOOKMARK ? "&Bookmark:" : "&Number:";
    fields[1].kind = kind == GO_BOOKMARK ? FIELD_CHOICE : FIELD_TEXT;
    fields[1].choices = kind == GO_BOOKMARK ? (const char *const *)draft->names : NULL;
    fields[1].drops_list = kind == GO_BOOKMARK;
    fields[1].text_limit = kind == GO_BOOKMARK ? LONGEST_BOOKMARK_NAME : 10;
    strcpy(fields[1].value, kind == GO_BOOKMARK ? (draft->bookmark_count ? draft->names[0] : "") : "");
    draft->range[0] = 0;
    if (kind == GO_SECTION) largest = (uint32_t)window->editor->document.section_ends + 1;
    if (kind == GO_PAGE && !window->layout && window->pages.is_settled) largest = window->pages.total;
    /* With ordinary numbering the settled sheet count is also the largest displayed number. */
    if (kind == GO_PAGE && window->layout && !window->editor->document.section_ends &&
        !window->editor->document.final_section) {
        Sheets *sheets = layout_sheets(window);
        if (sheets_all_certain(sheets)) largest = sheets_known(sheets);
    }
    if (largest && largest <= 65535UL) {
        strcpy(draft->range, "1 to ");
        add_digits(draft->range, (unsigned)largest);
    }
    if (kind == GO_BOOKMARK && !draft->bookmark_count) strcpy(draft->range, "There are no bookmarks.");
}

/* Move without making an undo record, ending an existing selection. */
static void move_to(Window *window, uint32_t place) {
    window->cursor = place;
    window->anchor = place;
    window->is_selecting = 0;
    window->is_scrolled = 0;
    window->wanted_column = -1;
    edit_cursor_moved(window->editor);
}

/* Both bookmark commands select the same range and let the window reveal its end. */
void go_to_bookmark(Window *window, uint32_t from, uint32_t to) {
    move_to(window, to);
    window->anchor = from;
    window->is_selecting = from < to;
}

/* Validate inside the box, counting only after OK and leaving the cursor unchanged on Esc. Public for box.c. */
const char *go_to_accept(void *context, BoxField *fields) {
    GoToDraft *draft = context;
    Window *window = draft->window;
    int found, bookmark;
    if (draft->kind == GO_BOOKMARK) {
        for (bookmark = 0; bookmark < draft->bookmark_count; ++bookmark)
            if (same_bookmark(draft->bookmarks[bookmark].name, fields[1].value)) {
                go_to_bookmark(window, draft->bookmarks[bookmark].from, draft->bookmarks[bookmark].to);
                return NULL;
            }
        return "There are no bookmarks.";
    }
    draft->wanted = read_number(fields[1].value);
    if (!draft->wanted) return "Enter a number greater than zero.";
    found = go_to_destination(draft);
    if (found < 0) return "Stopped. The cursor stayed in place.";
    if (!found) return "That number was not found.";
    move_to(window, draft->place);
    if (draft->kind == GO_PAGE) {
        if (window->layout) window->first_row = draft->layout_top;
        /* Keep the first line at the top instead of revealing its preceding space or paper edge. */
        window->is_scrolled = 1;
        window->first_column = 0;
    }
    return NULL;
}

/* Allocate all dialog work only while the command is open. */
void go_to_command(Window *window) {
    const Backdrop backdrop = window_backdrop(window);
    GoToDraft *draft = memory_resize(NULL, sizeof *draft);
    if (!draft) { explain(window, EDIT_NO_ROOM); return; }
    memset(draft, 0, sizeof *draft);
    draft->window = window;
    if (!load_bookmarks(draft)) explain(window, EDIT_NO_ROOM);
    else {
        draft->fields[0].label = "&Go to:";
        draft->fields[0].kind = FIELD_CHOICE;
        draft->fields[0].choices = kinds;
        draft->fields[0].drops_list = 1;
        strcpy(draft->fields[0].value, kinds[last_kind]);
        draft->extras.context = draft;
        draft->extras.changed = go_to_changed;
        draft->extras.accept = go_to_accept;
        go_to_changed(draft, draft->fields, 0);
        box_form(&backdrop, "Go To", draft->fields, 2, draft->range, &draft->extras);
    }
    memory_free(draft->names);
    memory_free(draft->bookmarks);
    memory_free(draft);
}
