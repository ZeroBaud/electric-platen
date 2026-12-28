/* Edit > Search, Find Next and Replace: the box, and what its buttons do. */
#include "window_parts.h"
#include "codepage.h"
#include "dialog.h"
#include "memory.h"
#include "search.h"
#include <string.h>

enum { BOX_WIDTH = 76, FIELD_WIDTH = 48, FIELD_AT = 17 /* Just past "Replace with: ", so that both fields line up. */ };
enum { FIND, REPLACE, REPLACE_ALL, LEAVE = -1 };

struct SearchBox {
    Search search; /* Lasts until the program ends. */
    int replacing, focus, top, left;
    int is_marked;          /* 1 if the next letter replaces the field's text. */
    int caret, first;       /* In the field in use: the cursor, and the first letter in sight. */
};

static const char *const search_labels[] = {"&Text to find", "Match &case", "Whole w&ord", "&Direction"};
static const char *const replace_labels[] = {"&Text to find", "Replace &with", "Match &case", "Whole w&ord"};
static const char *const search_buttons[] = {"&Find Next", "Cancel"};
static const char *const replace_buttons[] = {"&Find Next", "&Replace", "Replace &All", "Cancel"};
enum { PARTS = 4 }; /* Both have as many before the buttons. */

/* How many fields and buttons the box has. */
static int field_count(const SearchBox *box) { return box->replacing ? 2 : 1; }
/* The buttons alone. */
static int button_count(const SearchBox *box) { return box->replacing ? 4 : 2; }
/* The labels of the fields and choices, and of the buttons. */
static const char *const *part_labels(const SearchBox *box) { return box->replacing ? replace_labels : search_labels; }
static const char *const *button_labels(const SearchBox *box) { return box->replacing ? replace_buttons : search_buttons; }

/* The text of a field. */
static SearchText *field_text(SearchBox *box, int field) { return field ? &box->search.replacement : &box->search.wanted; }

/* ---- Drawing ---- */

/* Writes the letters of a field. A long text moves, to keep the cursor in sight. */
static void draw_field(SearchBox *box, int field) {
    const SearchText *text = field_text(box, field);
    const int row = box->top + 2 + field * 3, focused = field == box->focus;
    const Colors colors = color_for(focused && box->is_marked && text->length ? COLOR_BOX_CHOSEN : COLOR_FIELD);
    int first = 0, number;
    if (focused) {
        const int caret = box->is_marked ? text->length : box->caret;
        if (caret >= FIELD_WIDTH) first = caret - FIELD_WIDTH + 1;
        box->first = first;
    }
    screen_fill(row, box->left + FIELD_AT, FIELD_WIDTH, ' ', color_for(COLOR_FIELD));
    for (number = 0; number < FIELD_WIDTH && first + number < text->length; ++number) {
        const uint16_t letter = text->letters[first + number];
        screen_letter(row, box->left + FIELD_AT + number, letter < 32 ? 0x2192 : letter, colors);
    }
}

/* Puts the cursor in the field in use, or hides it. Comes after all drawing, which moves it. */
static void place_cursor(SearchBox *box) {
    if (box->focus >= field_count(box)) { screen_cursor(-1, 0); return; }
    screen_cursor(box->top + 2 + box->focus * 3,
                  box->left + FIELD_AT + (box->is_marked ? field_text(box, box->focus)->length : box->caret) - box->first);
}

/* Draws the parts of the box. */
static void draw_parts(SearchBox *box) {
    const char *const *labels = part_labels(box);
    const int fields = field_count(box), height = fields * 3 + 9;
    int part;
    panel_draw(box->top, box->left, height, BOX_WIDTH, box->replacing ? "Replace" : "Search");
    for (part = 0; part < PARTS; ++part) {
        const int row = box->top + 2 + (part < fields ? part * 3 : fields * 3 + part - fields);
        const int use = part == box->focus ? COLOR_BOX_CHOSEN : COLOR_BOX;
        if (part < fields) {
            const int width = label_draw(row, box->left + 2, labels[part], COLOR_BOX);
            screen_letter(row, box->left + 2 + width, ':', color_for(COLOR_BOX));
            well_draw(row, box->left + FIELD_AT, 1, FIELD_WIDTH, 0, 0);
            control_place(part, row, box->left + FIELD_AT, FIELD_WIDTH);
            draw_field(box, part);
        } else {
            const int is_direction = part == fields + 2, is_on = part == fields ? box->search.match_case : box->search.whole_word;
            int column = box->left + 2;
            if (!is_direction) { screen_write(row, column, is_on ? "[X] " : "[ ] ", 4, color_for(use)); column += 4; }
            column += label_draw(row, column, labels[part], use);
            if (is_direction) screen_write(row, column, box->search.up ? ": Up" : ": Down", box->search.up ? 4 : 6, color_for(use));
            control_place(part, row, box->left + 2, BOX_WIDTH - 4);
        }
    }
    buttons_draw(box->top + height - 3, box->left, BOX_WIDTH, button_labels(box), button_count(box), box->focus - PARTS);
}

/* Draws the document again, and finds a place for the box opposite the cursor, so that what was found stays in sight. */
static void place_box(Window *window, SearchBox *box) {
    const int height = field_count(box) * 3 + 9;
    redraw_all(window);
    box->top = window->text_top + window->cursor_row > window->height / 2 ? 2 : window->height - height - 2;
    box->left = (window->width - BOX_WIDTH) / 2;
}

/* ---- Keys ---- */

/* Removes letters from a text. */
static void remove_letters(SearchText *text, int place, int count) {
    memmove(text->letters + place, text->letters + place + count, (size_t)(text->length - place - count) * sizeof *text->letters);
    text->length -= count;
}

/* Changes the field in use. */
static void use_field_key(SearchBox *box, uint32_t key, int code_page) {
    SearchText *text = field_text(box, box->focus);
    if (key == 1) { box->is_marked = 1; return; } /* Ctrl+A */
    if (box->is_marked) box->caret = text->length;
    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_HOME || key == KEY_END) {
        if (key == KEY_LEFT && box->caret) --box->caret;
        if (key == KEY_RIGHT && box->caret < text->length) ++box->caret;
        if (key == KEY_HOME) box->caret = 0;
        if (key == KEY_END) box->caret = text->length;
    } else if (key == KEY_DELETE || key == 8 || key == 127) {
        if (box->is_marked) box->caret = text->length = 0;
        else if (key == KEY_DELETE) { if (box->caret < text->length) remove_letters(text, box->caret, 1); }
        else if (box->caret) remove_letters(text, --box->caret, 1);
    } else if (key >= 32 && key < 0x10000 && byte_from_letter(key, code_page) >= 0) {
        if (box->is_marked) box->caret = text->length = 0;
        if (text->length < LONGEST_SEARCH) {
            memmove(text->letters + box->caret + 1, text->letters + box->caret, (size_t)(text->length - box->caret) * sizeof *text->letters);
            text->letters[box->caret++] = (uint16_t)key;
            ++text->length;
        }
    } else return;
    box->is_marked = 0;
}

/* Changes the check box or the direction in use. */
static void use_switch(SearchBox *box) {
    const int number = box->focus - field_count(box);
    int *value = number == 0 ? &box->search.match_case : number == 1 ? &box->search.whole_word : &box->search.up;
    *value = !*value;
}

/* Moves the focus to the part with a shortcut letter. Returns 1 if that part does something at once. */
static int use_shortcut(SearchBox *box, uint32_t key) {
    int number;
    key = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
    for (number = 0; number < PARTS + button_count(box); ++number) {
        const char *label = number < PARTS ? part_labels(box)[number] : button_labels(box)[number - PARTS];
        if (label_letter(label) != key) continue;
        box->focus = number;
        return number >= field_count(box);
    }
    return 0;
}

/* A click on a part of the box. */
static int use_click(SearchBox *box, int control) {
    const int first = box->focus == control ? box->first : 0;
    box->focus = control >= CONTROL_BUTTON ? PARTS + control - CONTROL_BUTTON : control;
    if (box->focus >= field_count(box)) return 1;
    box->caret = first + mouse.column - box->left - FIELD_AT;
    if (box->caret > field_text(box, control)->length) box->caret = field_text(box, control)->length;
    box->is_marked = 0;
    return 0;
}

/* Runs the box until a button is pressed: FIND, REPLACE, REPLACE_ALL or LEAVE. */
static int run_box(Window *window, SearchBox *box) {
    const int stops = PARTS + button_count(box), fields = field_count(box);
    int is_typing = 0; /* 1 if the last key changed only a field, so the rest can stay. */
    place_box(window, box);
    for (;;) {
        uint32_t key;
        int action, control, acts = 0;
        if (is_typing) draw_field(box, box->focus); else draw_parts(box);
        is_typing = 0;
        place_cursor(box);
        screen_show();
        key = control_key(&control);
        if (key == KEY_RESIZED) { place_box(window, box); continue; }
        action = dialog_action(key, box->focus < fields, box->focus >= PARTS);
        if (key == KEY_MOUSE) acts = use_click(box, control);
        else if (action == ACTION_CANCEL) return LEAVE;
        else if (action == ACTION_NEXT || action == ACTION_PREVIOUS) {
            box->focus = (box->focus + (action == ACTION_NEXT ? 1 : stops - 1)) % stops;
            box->is_marked = 1;
        } else if (action == ACTION_SHORTCUT) acts = use_shortcut(box, key);
        else if (action == ACTION_ACCEPT) {
            const int button = box->focus >= PARTS ? box->focus - PARTS : FIND;
            return button == button_count(box) - 1 ? LEAVE : button;
        } else if (box->focus < fields) { use_field_key(box, key, window->editor->document.code_page); is_typing = 1; }
        else if (box->focus < PARTS) acts = key == ' ' || key == KEY_LEFT || key == KEY_RIGHT;
        else if (key == KEY_LEFT || key == KEY_RIGHT)
            box->focus = PARTS + (box->focus - PARTS + (key == KEY_LEFT ? button_count(box) - 1 : 1)) % button_count(box);
        if (acts && box->focus < PARTS) use_switch(box);
        else if (acts) return box->focus - PARTS == button_count(box) - 1 ? LEAVE : box->focus - PARTS;
    }
}

/* ---- Commands ---- */

/* Selects the next match, or says that there is none. */
static void find_next(Window *window, Search *search) {
    const uint32_t start = search->up && window->is_selecting && window->anchor < window->cursor ? window->anchor : window->cursor;
    uint32_t found;
    int wrapped;
    window->message = NULL;
    edit_cursor_moved(window->editor);
    if (!search_find(search, &window->editor->document, start, &found, &wrapped)) { window->message = "Text not found"; return; }
    window->anchor = found;
    window->cursor = found + (uint32_t)search->wanted.length;
    window->is_selecting = 1;
    window->wanted_column = -1;
    if (wrapped) window->message = "Search continued from the other end";
}

/* Writes how many matches were replaced. */
static void tell_count(Window *window, long count) {
    char digits[12];
    int length = 0, used = 0;
    const int is_one = count == 1;
    do { digits[length++] = (char)('0' + count % 10); count /= 10; } while (count);
    while (length) window->notice[used++] = digits[--length];
    strcpy(window->notice + used, is_one ? " replacement" : " replacements");
    window->message = window->notice;
}

/* Does what the Replace box's buttons ask. */
static void replace(Window *window, Search *search, int button) {
    const uint32_t old_length = window->editor->document.length;
    uint32_t from = window->anchor, to = window->cursor;
    long result;
    if (from > to) { from = window->cursor; to = window->anchor; }
    if (button == REPLACE_ALL) result = search_replace_all(search, window->editor, &window->cursor);
    else result = window->is_selecting ? search_replace(search, window->editor, &window->cursor, from, to) : EDIT_NOTHING;
    if (result > 0) follow_insertion(window, old_length);
    if (result < 0) explain(window, (int)result);
    else if (button == REPLACE_ALL) tell_count(window, result);
    else find_next(window, search);
}

int search_is_ready(const Window *window) { return window->search && window->search->search.wanted.length > 0; }

void search_command(Window *window, int command) {
    SearchBox *box = window->search;
    int button;
    if (!box) {
        box = window->search = memory_resize(NULL, sizeof *box);
        if (!box) { explain(window, EDIT_NO_ROOM); return; }
        memset(box, 0, sizeof *box);
    }
    if (command == COMMAND_FIND_NEXT) { find_next(window, &box->search); return; }
    if (window->is_selecting) {
        const int is_back = window->cursor < window->anchor;
        search_take(&box->search, &window->editor->document, is_back ? window->cursor : window->anchor, is_back ? window->anchor : window->cursor);
    }
    box->replacing = command == COMMAND_REPLACE;
    if (box->replacing) box->search.up = 0; /* This box has no direction to choose. */
    box->focus = 0;
    box->is_marked = 1;
    while ((button = run_box(window, box)) != LEAVE) {
        if (button == FIND) find_next(window, &box->search); else replace(window, &box->search, button);
        if (!box->replacing) break;
    }
}
