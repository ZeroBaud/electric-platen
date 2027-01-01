/* The Insert boxes retain the C++ texts, geometry and keyboard choices. */
#include "insert_boxes.h"
#include "form_fields.h"
#include "paragraph_boxes.h"
#include "memory.h"
#include "utf8.h"
#include "codepage.h"
#include <string.h>

/* Center a fixed reference box, clamping its origin on small screens. */
static void box_origin(int height, int width, int *top, int *left) {
    int rows, columns;
    screen_size(&rows, &columns);
    *top = rows > height ? (rows - height) / 2 : 0;
    *left = columns > width ? (columns - width) / 2 : 0;
}

/* Choose a page, column or section break. */
int break_box(const Backdrop *backdrop) {
    static const char *const labels[] = {"&Page", "&Column", "&Next page", "&Same page", "&Even page", "&Odd page"};
    static const int rows[] = {2, 3, 6, 7, 8, 9};
    static const char *const buttons[] = {"OK", "Cancel"};
    int focus = 0, chosen = 0;
    backdrop->draw(backdrop->context);
    for (;;) {
        int top, left, index, action, control;
        uint32_t key;
        box_origin(14, 42, &top, &left);
        panel_draw(top, left, 14, 42, "Break");
        screen_write(top + 1, left + 2, "Start a new", 11, (Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
        screen_write(top + 5, left + 2, "Start a new section on the", 26, (Colors)(color_for(COLOR_BOX) | LOOK_BOLD << LOOK_SHIFT));
        for (index = 0; index < 6; ++index) {
            int use = !focus && chosen == index ? COLOR_BOX_CHOSEN : COLOR_BOX;
            screen_fill(top + rows[index], left + 3, 18, ' ', color_for(use));
            control_place(index, top + rows[index], left + 3, 18);
            screen_letter(top + rows[index], left + 4, chosen == index ? 0x25c9 : 0x25cb, color_for(use));
            label_draw(top + rows[index], left + 6, labels[index], use);
        }
        buttons_draw(top + 11, left, 42, buttons, 2, focus - 1);
        hint_draw("Up/Down  Choose    Enter  Insert    Esc  Cancel");
        screen_cursor(-1, 0); screen_show(); key = control_key(&control);
        if (key == KEY_MOUSE) {
            if (control < CONTROL_BUTTON) { chosen = control; focus = 0; continue; }
            focus = control - CONTROL_BUTTON + 1; key = 13;
        }
        action = dialog_action(key, 0, focus != 0);
        if (key == KEY_RESIZED) backdrop->draw(backdrop->context);
        if (action == ACTION_CANCEL || (action == ACTION_ACCEPT && focus == 2)) return -1;
        if (action == ACTION_ACCEPT) return chosen;
        if (action == ACTION_NEXT) focus = (focus + 1) % 3;
        else if (action == ACTION_PREVIOUS) focus = (focus + 2) % 3;
        else if (action == ACTION_SHORTCUT) {
            key = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            for (index = 0; index < 6; ++index) if (label_letter(labels[index]) == key) { chosen = index; focus = 0; }
        } else if (key == KEY_UP || key == KEY_LEFT || key == KEY_DOWN || key == KEY_RIGHT) {
            if (!focus) chosen = (chosen + (key == KEY_UP || key == KEY_LEFT ? 5 : 1)) % 6;
            else focus = 3 - focus;
        }
    }
}

/* Limit an annotation mark to the reference's twenty letters. */
static int annotation_allowed(int field, const char *value) {
    (void)field;
    return text_columns(value) <= LONGEST_ANNOTATION_MARK && strlen(value) < sizeof ((AnnotationChoice *)0)->mark;
}

/* Remember annotation defaults only after acceptance. */
int annotation_box(const Backdrop *backdrop, AnnotationChoice *choice) {
    BoxField *fields = memory_resize(NULL, 3 * sizeof *fields);
    int result;
    if (!fields) return 0;
    setup_field(&fields[0], "&Your mark", NULL, FIELD_TEXT, NULL, annotation_allowed);
    fields[0].text_limit = LONGEST_ANNOTATION_MARK;
    strcpy(fields[0].value, choice->mark);
    setup_field(&fields[1], "&Include the date", NULL, FIELD_CHECK, on_off, NULL);
    setup_field(&fields[2], "I&nclude the time", NULL, FIELD_CHECK, on_off, NULL);
    choice_value(&fields[1], choice->has_date); choice_value(&fields[2], choice->has_time);
    result = box_form(backdrop, "Annotation", fields, 3, "Your initials, for example. It is numbered with the footnotes.", NULL);
    if (result) {
        strcpy(choice->mark, fields[0].value);
        choice->has_date = !strcmp(fields[1].value, "On"); choice->has_time = !strcmp(fields[2].value, "On");
    }
    memory_free(fields);
    return result;
}

static const char *const number_places[] = {"None", "Top of page", "Bottom of page", NULL};
static const char *const number_alignments[] = {"Left margin", "Center", "Right margin", "From left edge", NULL};

/* Translate a page number field without narrowing unsigned section numbers. */
static int number_value(int field, const char *text, int32_t *value) {
    int measured, index;
    if (field == NUMBER_DISTANCE || field == NUMBER_LEFT) {
        if (!measurement_read(text, "in", &measured)) return 0;
        *value = measured; return 1;
    }
    if (field == NUMBER_START) {
        if (!strcmp(text, "Continue")) { *value = SECTION_CONTINUES; return 1; }
        return number_read(text, 65534L, value);
    }
    index = choice_number(field == NUMBER_PLACE ? number_places : field == NUMBER_ALIGNMENT ? number_alignments : number_styles, text);
    if (index < 0) return 0;
    *value = field == NUMBER_ALIGNMENT ? 3 - index : index;
    return 1;
}

/* Validate syntax before a page number draft is accepted. */
static int number_allowed(int field, const char *text) {
    int32_t value;
    return number_value(field, text, &value);
}

typedef struct {
    BoxField fields[6];
    Editor *editor;
    uint32_t cursor, from, to;
    int had_none, result;
} NumberDraft;

/* Follow the reference's convenient initial alignment and explicit left distance. */
static void numbers_changed(void *context, BoxField *fields, int field) {
    NumberDraft *draft = context;
    if (draft->had_none && field == NUMBER_PLACE && strcmp(fields[field].value, "None") && !fields[NUMBER_ALIGNMENT].changed) {
        strcpy(fields[NUMBER_ALIGNMENT].value, "Center"); fields[NUMBER_ALIGNMENT].changed = 1;
    }
    if (field == NUMBER_LEFT) {
        strcpy(fields[NUMBER_ALIGNMENT].value, "From left edge"); fields[NUMBER_ALIGNMENT].changed = 1;
    }
}

/* Apply only changed page number values and retain an invalid draft. */
static const char *numbers_accept(void *context, BoxField *fields) {
    NumberDraft *draft = context;
    int32_t values[NUMBER_VALUES];
    int field, changed = 0;
    for (field = 0; field < NUMBER_VALUES; ++field) {
        values[field] = SECTION_MIXED;
        if (fields[field].changed && *fields[field].value) { number_value(field, fields[field].value, &values[field]); changed = 1; }
    }
    draft->result = changed ? edit_format_sections(draft->editor, draft->cursor, draft->from, draft->to, NUMBER_SETTINGS, values) : EDIT_DONE;
    if (draft->result >= 0) return NULL;
    if (draft->result == PROBLEM_RANGE) return "A page number setting is outside the page or the available range.";
    if (draft->result == EDIT_STYLED || draft->result == PROBLEM_SECTION_STYLED)
        return "This section is formatted by a style sheet, so its page numbers can't be changed yet.";
    return problem_text(draft->result);
}

/* Edit the selected sections' automatic page numbers. */
int page_numbers_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const char *const labels[] = {"&Show at", "&Distance", "&Align at", "&From left edge", "S&tyle", "Sta&rt at"};
    NumberDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras = {NULL, 0, NULL, numbers_changed, numbers_accept, NULL, 0};
    int32_t values[NUMBER_VALUES];
    int field, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft);
    draft->editor = editor; draft->cursor = cursor; draft->from = from; draft->to = to;
    edit_section_values(editor, from, to, NUMBER_SETTINGS, values);
    draft->had_none = values[0] == 0; extras.context = draft;
    for (field = 0; field < NUMBER_VALUES; ++field) {
        const char *const *choices = field == NUMBER_PLACE ? number_places : field == NUMBER_ALIGNMENT ? number_alignments :
            field == NUMBER_STYLE ? number_styles : field == NUMBER_START ? continues : NULL;
        int32_t value = values[field];
        section_field(&draft->fields[field], labels[field], field == 0 ? "Position" : field == 4 ? "Numbers" : NULL,
                      choices, choices && choices[1] ? FIELD_CHOICE : FIELD_TEXT,
                      field == NUMBER_ALIGNMENT && value != SECTION_MIXED ? 3 - value : value,
                      field == NUMBER_DISTANCE || field == NUMBER_LEFT);
        draft->fields[field].allowed = number_allowed;
        if (field == NUMBER_START && value != SECTION_MIXED) {
            if (value == SECTION_CONTINUES) strcpy(draft->fields[field].value, "Continue");
            else number_write(draft->fields[field].value, value);
        }
    }
    if (box_form(backdrop, "Page Numbers", draft->fields, 6, "The numbers show in Layout view.", &extras)) result = draft->result;
    memory_free(draft); return result;
}

typedef struct {
    BoxField fields[4];
    PictureFile picture;
    Editor *editor;
    uint32_t *cursor, from, to; /* `from` up to `to` is the selection. */
    char name[260];             /* The picture's file, as the user gave it. */
    int result;                 /* An EDIT_ result, once OK was chosen. */
} PictureDraft;

/* Scale proportions without a wide product, rounding to the nearest twip. */
static int32_t matching_side(int32_t side, int32_t across, int32_t down) {
    uint32_t quotient = 0, remainder = 0, bit;
    /* Long multiplication with division keeps the remainder below 300000. */
    for (bit = 65536UL; bit; bit >>= 1) {
        quotient *= 2;
        remainder *= 2;
        if ((uint32_t)side & bit) remainder += (uint32_t)down;
        quotient += remainder / (uint32_t)across;
        remainder %= (uint32_t)across;
        if (quotient > 65535UL) return 65535L;
    }
    if (remainder >= ((uint32_t)across + 1) / 2) ++quotient;
    if (quotient > 65535UL) quotient = 65535UL;
    return quotient ? (int32_t)quotient : 1;
}

/* Require positive dimensions within the shared measurement parser's range. */
static int picture_allowed(int field, const char *value) {
    int twips;
    (void)field;
    return measurement_read(value, "in", &twips) && twips > 0;
}

/* Update the other dimension when known proportions are enabled. */
static void picture_changed(void *context, BoxField *fields, int field) {
    PictureDraft *draft = context;
    int side, height = field == 2;
    if (!draft->picture.across || strcmp(fields[3].value, "On") || field == 0) return;
    if (!measurement_read(fields[height ? 2 : 1].value, "in", &side) || side <= 0) return;
    section_inches(fields[height ? 1 : 2].value, matching_side(side,
        height ? draft->picture.down : draft->picture.across, height ? draft->picture.across : draft->picture.down));
}

/* Insert the link only after all fields have passed validation. */
static const char *picture_accept(void *context, BoxField *fields) {
    PictureDraft *draft = context;
    const char *problem = NULL;
    int width = 0, height = 0;
    if (!*fields[0].value) return "Choose what kind of picture this is.";
    measurement_read(fields[1].value, "in", &width); measurement_read(fields[2].value, "in", &height);
    draft->result = insert_picture(draft->editor, draft->cursor, draft->from, draft->to, draft->name, fields[0].value, width, height, &problem);
    return draft->result < 0 ? (problem ? problem : problem_text(draft->result)) : NULL;
}

/* Show the chosen picture's kind and dimensions before inserting a link. */
int picture_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to,
                const char *path, const char *document_path, int32_t text_width) {
    PictureDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras = {NULL, 0, NULL, picture_changed, picture_accept, NULL, 0};
    const char *base = path, *scan;
    int result = EDIT_NOTHING;
    int32_t across, down, width, height;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft);
    if (!picture_read(&draft->picture, path)) {
        const char *const lines[] = {"This file can't be read, or is empty.", NULL};
        const char *const buttons[] = {"OK", NULL};
        ask(backdrop, "Insert Picture", lines, buttons, 0);
        memory_free(draft); return EDIT_NOTHING;
    }
    if (!picture_link_name(draft->name, sizeof draft->name, path, document_path)) { memory_free(draft); return EDIT_NO_ROOM; }
    draft->editor = editor;
    draft->cursor = cursor;
    draft->from = from;
    draft->to = to;
    extras.context = draft;
    across = draft->picture.across ? draft->picture.across : 1;
    down = draft->picture.across ? draft->picture.down : 1;
    width = text_width > 0 ? text_width : 144;
    if (width > 65535L) width = 65535L;
    height = matching_side(width, across, down);
    if (height > 11520) { height = 11520; width = matching_side(height, down, across); }
    setup_field(&draft->fields[0], "&Kind of picture", NULL, FIELD_CHOICE, picture_kinds, NULL);
    strcpy(draft->fields[0].value, draft->picture.kind);
    setup_field(&draft->fields[1], "&Width", NULL, FIELD_TEXT, NULL, picture_allowed);
    setup_field(&draft->fields[2], "&Height", NULL, FIELD_TEXT, NULL, picture_allowed);
    section_inches(draft->fields[1].value, width); section_inches(draft->fields[2].value, height);
    setup_field(&draft->fields[3], "K&eep proportions", NULL, FIELD_CHECK, on_off, NULL);
    choice_value(&draft->fields[3], draft->picture.across != 0);
    for (scan = path; *scan; ++scan) if (*scan == '/' || *scan == '\\') base = scan + 1;
    if (box_form(backdrop, "Insert Picture", draft->fields, 4, base, &extras)) result = draft->result;
    memory_free(draft); return result;
}

typedef struct {
    Bookmark *list;
    TextReader reader;
    char name[LONGEST_BOOKMARK_NAME + 1]; /* In the field. */
    char words[81];      /* The text at the bookmark that is being drawn. */
    const char *problem; /* Shown in the box, or "". */
    int count, selected, first; /* Of the list: its length, the marked row, and the first one in sight. */
    int focus, replace;  /* What the keys go to; 1 if the next letter replaces the whole name. */
    size_t caret;
    int top, left; /* Where the box stands. */
} BookmarkDraft;

/* Copy a length-delimited bookmark name from the shared format table. */
static void bookmark_name(char *name, unsigned number) {
    size_t length;
    const uint8_t *bytes = format_bytes(NAMES, number, &length);
    if (length > LONGEST_BOOKMARK_NAME) length = LONGEST_BOOKMARK_NAME;
    if (length) memcpy(name, bytes, length);
    name[length] = 0;
}

/* Select an existing name and keep its row visible. */
static void bookmark_choose(BookmarkDraft *draft, int selected) {
    if (!draft->count) return;
    if (selected < 0) selected = 0;
    if (selected >= draft->count) selected = draft->count - 1;
    draft->selected = selected;
    if (draft->first > selected) draft->first = selected;
    if (draft->first < selected - 7) draft->first = selected - 7;
    bookmark_name(draft->name, draft->list[selected].name);
    draft->caret = strlen(draft->name); draft->replace = 1; draft->problem = "";
}

/* Read only the visible bookmark's following twenty paragraph letters. */
static void bookmark_words(BookmarkDraft *draft, uint32_t place) {
    size_t length = 0;
    int index;
    for (index = 0; index < 20; ++index) {
        int byte = text_byte(&draft->reader, place + (uint32_t)index);
        if (byte < 0 || byte == LETTER_CR || byte == LETTER_LF || byte == LETTER_BREAK || byte == LETTER_COLUMN_BREAK) break;
        length += put_letter(draft->words + length, byte < 32 ? ' ' : letter_from_byte((uint8_t)byte, draft->reader.document->code_page));
    }
    draft->words[length] = 0;
}

/* Write a bounded text without the clipping helper's ellipsis. */
static void bookmark_text(int row, int column, const char *text, int room, int use) {
    size_t at = 0, size, length = strlen(text);
    while (at < length && room-- > 0) {
        uint32_t letter = letter_at(text, length, at, &size);
        screen_letter(row, column++, letter, color_for(use)); at += size;
    }
}

/* Draw the reference name field, eight rows and four action buttons. */
static void bookmark_draw(BookmarkDraft *draft) {
    static const char *const buttons[] = {"&Add", "&Go To", "&Delete", "Close"};
    int top, left, row;
    char name[LONGEST_BOOKMARK_NAME + 1];
    box_origin(20, 62, &top, &left);
    draft->top = top; draft->left = left;
    panel_draw(top, left, 20, 62, "Bookmark");
    control_place(0, top + 2, left + 9, 33);
    label_draw(top + 2, left + 2, "&Name:", COLOR_BOX);
    well_draw(top + 2, left + 9, 1, 33, 0, 0);
    bookmark_text(top + 2, left + 9, draft->name, 33, !draft->focus && draft->replace ? COLOR_BOX_CHOSEN : COLOR_FIELD);
    label_draw(top + 4, left + 2, "&Bookmarks in this document:", COLOR_BOX);
    well_draw(top + 6, left + 3, 8, 56, draft->count, draft->first);
    for (row = 0; row < 8 && draft->first + row < draft->count; ++row) {
        Bookmark *bookmark = &draft->list[draft->first + row];
        int use = draft->focus == 1 && draft->first + row == draft->selected ? COLOR_BOX_CHOSEN : COLOR_FIELD;
        screen_fill(top + 6 + row, left + 3, 55, ' ', color_for(use));
        bookmark_name(name, bookmark->name);
        bookmark_text(top + 6 + row, left + 4, name, 31, use);
        bookmark_words(draft, bookmark->from);
        bookmark_text(top + 6 + row, left + 37, draft->words, 21, use);
    }
    if (!draft->count) bookmark_text(top + 6, left + 4, "None yet. Type a name and choose Add.", 54, COLOR_FIELD);
    bookmark_text(top + 15, left + 2, draft->problem, 58, COLOR_BOX);
    /* Move the default brackets to Go To when the list has focus. */
    buttons_draw(top + 17, left, 62, buttons, 4, draft->focus - 2);
    if (draft->focus == 1) {
        screen_letter(top + 17, left + 16, ' ', color_for(COLOR_BUTTON));
        screen_letter(top + 17, left + 22, ' ', color_for(COLOR_BUTTON));
        screen_letter(top + 17, left + 25, '[', color_for(COLOR_BUTTON));
        screen_letter(top + 17, left + 33, ']', color_for(COLOR_BUTTON));
    }
    hint_draw(draft->focus == 1 ? "Up/Down  Choose    Enter  Go To    Del  Delete    Esc  Close" : "Tab  Next    Enter  Add    Esc  Close");
    screen_cursor(draft->focus ? -1 : top + 2, left + 9 + (int)draft->caret); screen_show();
}

/* Edit an ASCII bookmark name using the reference replacement and caret rules. */
static void bookmark_type(BookmarkDraft *draft, uint32_t key) {
    size_t length = strlen(draft->name);
    if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_HOME || key == KEY_END) {
        if (key == KEY_LEFT && draft->caret) --draft->caret;
        if (key == KEY_RIGHT && draft->caret < length) ++draft->caret;
        if (key == KEY_HOME) draft->caret = 0;
        if (key == KEY_END) draft->caret = length;
        draft->replace = 0; return;
    }
    if (key == ' ') { draft->problem = "A name can't have spaces. Use _ instead."; return; }
    if (key != KEY_DELETE && key != 8 && key != 127 && !(key > 32 && key < 127)) return;
    draft->problem = "";
    if (draft->replace) { draft->name[0] = 0; draft->caret = length = 0; }
    draft->replace = 0;
    if (key == 8 || key == 127) {
        if (!draft->caret) return;
        --draft->caret; key = KEY_DELETE;
    }
    if (key == KEY_DELETE) {
        if (draft->caret < length) memmove(draft->name + draft->caret, draft->name + draft->caret + 1, length - draft->caret);
    } else if (length < LONGEST_BOOKMARK_NAME) {
        memmove(draft->name + draft->caret + 1, draft->name + draft->caret, length - draft->caret + 1);
        draft->name[draft->caret++] = (char)key;
    }
}

/* Return a bounded status sentence after a bookmark action. */
static void bookmark_notice(char *notice, size_t room, const char *prefix, const char *name, const char *suffix) {
    const char *parts[3];
    size_t used = 0;
    int index;
    parts[0] = prefix; parts[1] = name; parts[2] = suffix;
    if (!room) return;
    for (index = 0; index < 3; ++index) {
        const char *text = parts[index];
        while (*text && used + 1 < room) notice[used++] = *text++;
    }
    notice[used] = 0;
}

/* Carry out one bookmark button, keeping a failed name in the box. */
static int bookmark_press(BookmarkDraft *draft, int pressed, Editor *editor, uint32_t cursor,
                          uint32_t *from, uint32_t *to, char *notice, size_t room, int *result) {
    int index;
    if (pressed == 5) return 1;
    for (index = 0; index < draft->count; ++index) if (same_bookmark(draft->list[index].name, draft->name)) break;
    if (pressed == 2) {
        draft->problem = bookmark_problem(draft->name);
        if (draft->problem) { draft->focus = 0; return 0; }
        *result = bookmark_set(editor, cursor, *from, *to, draft->name);
        if (*result >= 0) bookmark_notice(notice, room, index < draft->count ? "Moved bookmark " : "Added bookmark ", draft->name, index < draft->count ? " here" : "");
        return 1;
    }
    if (index == draft->count) { draft->problem = *draft->name ? "There is no bookmark with this name." : "Choose a bookmark first."; return 0; }
    if (pressed == 3) {
        *from = draft->list[index].from; *to = draft->list[index].to;
        bookmark_name(draft->name, draft->list[index].name);
        bookmark_notice(notice, room, "Bookmark ", draft->name, ""); *result = BOOKMARK_GO_TO; return 1;
    }
    *result = bookmark_delete(editor, cursor, draft->name);
    if (*result < 0) return 1;
    memory_free(draft->list); draft->list = NULL;
    draft->count = bookmark_list(editor, &draft->list);
    if (draft->count < 0) { *result = EDIT_NO_ROOM; return 1; }
    reader_begin(&draft->reader, &editor->document, 0);
    draft->name[0] = 0; draft->caret = 0;
    if (draft->focus == 1) bookmark_choose(draft, draft->selected);
    else if (draft->first > draft->count - 8) draft->first = draft->count > 8 ? draft->count - 8 : 0;
    return 0;
}

/* Follow the mouse: the list takes presses, the rest clicks. Returns 1 if the box changed, and may name a button to press. */
static int bookmark_mouse(BookmarkDraft *draft, int *pressed) {
    const int entry = draft->first + mouse.row - draft->top - 6, last = draft->count > 8 ? draft->count - 8 : 0;
    const int control = mouse_clicked(control_under_mouse());
    if (mouse_wheel()) {
        draft->first += mouse_wheel();
        if (draft->first > last) draft->first = last;
        if (draft->first < 0) draft->first = 0;
        return 1;
    }
    if (mouse_pressed() && mouse_inside(draft->top + 6, draft->left + 3, 8, 56) && entry < draft->count) {
        draft->focus = 1;
        bookmark_choose(draft, entry);
        if (mouse.double_click) *pressed = 3;
        return 1;
    }
    if (control < 0) return 0;
    if (control >= CONTROL_BUTTON) { *pressed = draft->focus = control - CONTROL_BUTTON + 2; return 1; }
    draft->focus = draft->replace = 0;
    draft->caret = (size_t)(mouse.column - draft->left - 9);
    if (draft->caret > strlen(draft->name)) draft->caret = strlen(draft->name);
    return 1;
}

/* Manage bookmarks with the reference list and name-field keyboard policy. */
int bookmark_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t *from, uint32_t *to, char *notice, size_t room) {
    BookmarkDraft *draft = memory_resize(NULL, sizeof *draft);
    int result = EDIT_NOTHING;
    if (room) *notice = 0;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft); draft->problem = "";
    draft->count = bookmark_list(editor, &draft->list);
    if (draft->count < 0) { memory_free(draft); return EDIT_NO_ROOM; }
    reader_begin(&draft->reader, &editor->document, 0);
    backdrop->draw(backdrop->context);
    for (;;) {
        uint32_t key;
        int action, pressed = -1;
        bookmark_draw(draft);
        do key = screen_key(); while (key == KEY_MOUSE && !bookmark_mouse(draft, &pressed));
        if (key == KEY_MOUSE) {
            if (pressed >= 2 && bookmark_press(draft, pressed, editor, cursor, from, to, notice, room, &result)) break;
            continue;
        }
        if (key == KEY_RESIZED) { backdrop->draw(backdrop->context); continue; }
        action = dialog_action(key, draft->focus == 0, draft->focus >= 2);
        if (action == ACTION_CANCEL) break;
        if (action == ACTION_NEXT || action == ACTION_PREVIOUS) {
            draft->focus = (draft->focus + (action == ACTION_NEXT ? 1 : 5)) % 6;
            if (!draft->focus) draft->replace = 1;
            if (draft->focus == 1) bookmark_choose(draft, draft->selected);
            continue;
        }
        if (action == ACTION_ACCEPT) pressed = draft->focus == 0 ? 2 : draft->focus == 1 ? 3 : draft->focus;
        if (action == ACTION_SHORTCUT) {
            key = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            if (key == 'n') { draft->focus = 0; draft->replace = 1; }
            if (key == 'b') { draft->focus = 1; bookmark_choose(draft, draft->selected); }
            if (key == 'a') pressed = draft->focus = 2;
            if (key == 'g') pressed = draft->focus = 3;
            if (key == 'd') pressed = draft->focus = 4;
            if (pressed < 0) continue;
        }
        if (pressed < 0 && draft->focus == 1) {
            int selected = draft->selected;
            if (key == KEY_UP) --selected;
            else if (key == KEY_DOWN) ++selected;
            else if (key == KEY_PAGE_UP) selected -= 8;
            else if (key == KEY_PAGE_DOWN) selected += 8;
            else if (key == KEY_HOME) selected = 0;
            else if (key == KEY_END) selected = draft->count - 1;
            else if (key == KEY_DELETE && draft->count) pressed = 4;
            if (selected != draft->selected) bookmark_choose(draft, selected);
        }
        if (pressed < 0 && draft->focus >= 2) {
            if (key == KEY_LEFT) draft->focus = 2 + (draft->focus + 1) % 4;
            if (key == KEY_RIGHT) draft->focus = 2 + (draft->focus - 1) % 4;
        }
        if (pressed >= 2) {
            if (bookmark_press(draft, pressed, editor, cursor, from, to, notice, room, &result)) break;
            continue;
        }
        if (!draft->focus) {
            if (key == KEY_DOWN) { draft->focus = 1; bookmark_choose(draft, draft->selected); }
            else bookmark_type(draft, key);
        }
    }
    memory_free(draft->list); memory_free(draft); return result;
}
