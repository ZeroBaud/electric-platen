/* Lists and definition boxes stage changes independently of the sheet history. */
#include "style_boxes.h"
#include "style_forms.h"
#include "box.h"
#include "font_lists.h"
#include "memory.h"
#include "style_files.h"
#include "utf8.h"
#include <string.h>

/* Show a failure without needing another allocation. */
static void style_problem(const Backdrop *backdrop, const char *title, const char *problem) {
    const char *lines[2];
    static const char *const buttons[] = { "OK", NULL };
    lines[0] = problem; lines[1] = NULL;
    ask(backdrop, title, lines, buttons, 0);
}

/* Fill a list row with its name, key and decoded remark. */
static void style_row(const StyleSheet *sheet, const Style *style, char *text) {
    char name[STYLE_NAME_ROOM];
    style_name(style->code, name);
    strcpy(text, name);
    strcat(text, " (");
    strcat(text, style->key);
    strcat(text, ") ");
    style_remark(sheet, style, text + strlen(text), 97);
}

/* Cut a list row at the last visible letter without adding an ellipsis. */
static void style_list_text(int row, int column, const char *text, int width, Colors colors) {
    size_t place = 0, size, length = strlen(text);
    while (place < length && width-- > 0) {
        uint32_t letter = letter_at(text, length, place, &size);
        screen_letter(row, column++, letter, colors);
        place += size;
    }
}

/* Draw the list and wrap the description at spaces exactly as the reference does. */
static int draw_style_list(const char *title, const StyleSheet *sheet, int selected, int focus, int *first, char *text) {
    static const char *const buttons[] = { "&OK", "&Cancel" };
    int rows, columns, width, height, top, left, visible, row;
    const char *start;
    screen_size(&rows, &columns);
    width = columns - 2 < 76 ? columns - 2 : 76;
    height = rows - 2 < 22 ? rows - 2 : 22;
    top = (rows - height) / 2; left = (columns - width) / 2; visible = height - 10;
    if (*first < selected - visible + 1) *first = selected - visible + 1;
    if (*first > selected) *first = selected;
    panel_draw(top, left, height, width, title);
    screen_write(top + 1, left + 3, "Name (key) and remark", 21, color_for(COLOR_BOX));
    for (row = 0; row < visible; ++row) {
        Colors colors = color_for(*first + row == selected && focus == 0 ? COLOR_BOX_CHOSEN : COLOR_FIELD);
        if (*first + row >= sheet->count) break;
        screen_fill(top + 2 + row, left + 2, width - 4, ' ', colors);
        style_row(sheet, &sheet->styles[*first + row], text);
        style_list_text(top + 2 + row, left + 3, text, width - 6, colors);
    }
    style_description(&sheet->styles[selected], text); start = text;
    for (row = 0; row < 4 && *start; ++row) {
        size_t length = strlen(start), used;
        if (length > (size_t)(width - 6)) {
            length = (size_t)(width - 6);
            while (length && start[length] != ' ') --length;
            if (!length) length = (size_t)(width - 6);
        }
        screen_write(top + height - 7 + row, left + 3, start, length, color_for(COLOR_BOX));
        used = length + (start[length] != 0); start += used;
    }
    buttons_draw(top + height - 2, left, width, buttons, 2, focus - 1);
    hint_draw("Up/Down  Style    Type its key    Tab  Next    Enter  OK    Esc  Cancel");
    screen_cursor(-1, 0); screen_show();
    return visible;
}

/* Follow the mouse in the list; the geometry is that of draw_style_list(). Returns the button clicked from 1, 0 if
   something else changed, or -1. */
static int style_list_mouse(int count, int visible, int first, int *selected, int *focus) {
    int rows, columns, width, top, hit;
    screen_size(&rows, &columns);
    width = columns - 2 < 76 ? columns - 2 : 76;
    top = (rows - visible - 10) / 2;
    hit = first + mouse.row - top - 2;
    if (mouse_wheel()) {
        *selected += mouse_wheel();
        if (*selected >= count) *selected = count - 1;
        if (*selected < 0) *selected = 0;
        return 0;
    }
    if (mouse_pressed() && mouse_inside(top + 2, (columns - width) / 2 + 2, visible, width - 4) && hit < count) {
        *selected = hit; *focus = 0;
        return 0;
    }
    hit = mouse_clicked(control_under_mouse());
    return hit < 0 ? -1 : hit - CONTROL_BUTTON + 1;
}

/* Choose a style with navigation or its one or two letter key. */
int style_list_box(const Backdrop *backdrop, const char *title, const StyleSheet *sheet, int code) {
    char *text;
    char typed[3] = { 0, 0, 0 };
    int selected = 0, first = 0, focus = 0, number, result = -1;
    if (!sheet || !sheet->count) {
        style_problem(backdrop, title, "The sheet has no styles. Use Record Style to add one."); return -1;
    }
    text = memory_resize(NULL, STYLE_TEXT_ROOM);
    if (!text) { style_problem(backdrop, title, "There isn't enough memory or disk space for this."); return -1; }
    for (number = 0; number < sheet->count; ++number) if (sheet->styles[number].code == code) selected = number;
    backdrop->draw(backdrop->context);
    for (;;) {
        int visible = draw_style_list(title, sheet, selected, focus, &first, text), action, clicked = -1;
        uint32_t key;
        do key = screen_key();
        while (key == KEY_MOUSE && (clicked = style_list_mouse(sheet->count, visible, first, &selected, &focus)) < 0);
        if (key == KEY_MOUSE && !clicked) { *typed = 0; continue; }
        if (key == KEY_MOUSE) { focus = clicked; key = 13; }
        action = dialog_action(key, focus == 0, focus > 0);
        if (key == KEY_RESIZED) { backdrop->draw(backdrop->context); continue; }
        if (action == ACTION_CANCEL) break;
        if (action == ACTION_ACCEPT) { if (focus != 2) result = sheet->styles[selected].code; break; }
        if (action == ACTION_SHORTCUT) {
            uint32_t letter = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            if (letter == 'c') break;
            if (letter == 'o') { result = sheet->styles[selected].code; break; }
        }
        if (key == 8 || key == 127) { size_t length = strlen(typed); if (length) typed[length - 1] = 0; continue; }
        if (focus > 0 && (key == KEY_LEFT || key == KEY_RIGHT)) { focus = 3 - focus; continue; }
        if (action == ACTION_NEXT || action == ACTION_PREVIOUS) { focus = (focus + (action == ACTION_NEXT ? 1 : 2)) % 3; *typed = 0; continue; }
        if (focus) continue;
        if (key >= KEY_UP && key <= KEY_PAGE_DOWN) {
            if (key == KEY_UP) --selected;
            if (key == KEY_DOWN) ++selected;
            if (key == KEY_HOME) selected = 0;
            if (key == KEY_END) selected = sheet->count - 1;
            if (key == KEY_PAGE_UP) selected -= visible;
            if (key == KEY_PAGE_DOWN) selected += visible;
            if (selected < 0) selected = 0;
            if (selected >= sheet->count) selected = sheet->count - 1;
            *typed = 0;
        } else if (key >= 33 && key <= 126) {
            const Style *found;
            size_t length = strlen(typed);
            if (length == 2) { typed[0] = typed[1]; length = 1; }
            typed[length] = (char)key; typed[length + 1] = 0;
            found = style_find_key(sheet, typed);
            if (!found && length == 1) { typed[0] = typed[1]; typed[1] = 0; found = style_find_key(sheet, typed); }
            if (found) selected = (int)(found - sheet->styles);
        }
    }
    memory_free(text); return result;
}

/* All outer fields and nested definitions belong to this one private draft. */
typedef struct {
    BoxField fields[2];
    Style working;          /* The style as it is in the box. */
    const StyleSheet *sheet;
    const Backdrop *backdrop;
    const char *(*cursor_style)(void *, Style *); /* Takes over the format at the cursor. NULL if that can't be done here. */
    void *context;
} DefinitionDraft;

/* Bound the key before the manager checks whether another style uses it. */
static int definition_allowed(int field, const char *text) {
    return field ? text_columns(text) <= STYLE_REMARK : strlen(text) <= STYLE_KEY;
}

/* Dispatch Letters, Paragraph or Section and Cursor without committing the sheet. */
static const char *definition_button(void *context, BoxField *fields, int button) {
    DefinitionDraft *draft = context;
    int kind = style_kind(draft->working.code);
    (void)fields;
    if (button == (kind == STYLE_OF_PARAGRAPHS ? 2 : 1)) {
        Style captured = draft->working;
        const char *problem;
        if (!draft->cursor_style) return "Cursor formatting is not available.";
        problem = draft->cursor_style(draft->context, &captured);
        if (!problem) { draft->working.letters = captured.letters; draft->working.layout = captured.layout; }
        return problem;
    }
    {
        const char *problem = style_form(draft->backdrop, &draft->working,
            kind == STYLE_OF_SECTIONS ? STYLE_SECTION : button == 0 ? STYLE_CHARACTERS : STYLE_PARAGRAPH);
        draft->backdrop->draw(draft->backdrop->context);
        return problem;
    }
}

/* Take the key and remark into the draft before accepting the outer form. */
static const char *definition_accept(void *context, BoxField *fields) {
    DefinitionDraft *draft = context;
    const char *problem = style_set_remark(draft->sheet, &draft->working, fields[1].value);
    if (!problem) strcpy(draft->working.key, fields[0].value);
    return problem;
}

/* Stage every nested change until the definition's final OK. */
int style_change_box(const Backdrop *backdrop, const StyleSheet *sheet, Style *style,
                     const char *(*cursor_style)(void *context, Style *style), void *context) {
    static const char *const paragraph_buttons[] = { "&Letters", "&Paragraph", "C&ursor" };
    static const char *const character_buttons[] = { "&Letters", "C&ursor" };
    static const char *const section_buttons[] = { "&Section", "C&ursor" };
    DefinitionDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras = { NULL, 0, definition_button, NULL, definition_accept, NULL, 0 };
    char title[64], name[STYLE_NAME_ROOM];
    int accepted, kind = style_kind(style->code);
    if (!draft) { style_problem(backdrop, "Change Style", "There isn't enough memory or disk space for this."); return 0; }
    memset(draft, 0, sizeof *draft);
    draft->working = *style; draft->sheet = sheet; draft->backdrop = backdrop;
    draft->cursor_style = cursor_style; draft->context = context;
    draft->fields[0].label = "&Key"; draft->fields[1].label = "&Remark";
    draft->fields[0].kind = draft->fields[1].kind = FIELD_TEXT;
    draft->fields[0].text_limit = STYLE_KEY;
    draft->fields[1].text_limit = STYLE_REMARK;
    draft->fields[0].allowed = draft->fields[1].allowed = definition_allowed;
    strcpy(draft->fields[0].value, style->key);
    style_remark(sheet, style, draft->fields[1].value, sizeof draft->fields[1].value);
    style_name(style->code, name); strcpy(title, "Change ");
    if (*name) strcat(title, name); else { strcat(title, "Style "); append_number(title, style->code); }
    extras.buttons = kind == STYLE_OF_PARAGRAPHS ? paragraph_buttons : kind == STYLE_OF_SECTIONS ? section_buttons : character_buttons;
    extras.count = kind == STYLE_OF_PARAGRAPHS ? 3 : 2; extras.context = draft;
    accepted = box_form(backdrop, title, draft->fields, 2, "Cursor takes the formatting where the cursor stands.", &extras);
    if (accepted) *style = draft->working;
    memory_free(draft); return accepted;
}
