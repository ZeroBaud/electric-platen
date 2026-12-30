/* Attach Style Sheet, Apply Style, Record Style and Define Styles, with the questions about saving a changed sheet. */
#include "window_parts.h"
#include "box.h"
#include "drop_list.h"
#include "folder.h"
#include "paragraph_boxes.h"
#include "style_boxes.h"
#include "style_files.h"
#include "files.h"

#include <string.h>
#include <unistd.h>

static const char others_change[] = "\nOther documents that use it will change too.";
enum { LINE_ROOM = STYLE_NAME_ROOM + STYLE_REMARK * 3 + 12 };

/* Shows a problem in a box, if there is one. Returns 1 if all went well. */
static int all_well(Window *window, const char *title, const char *problem) {
    if (problem) show_problem(window, title, problem);
    return !problem;
}

/* Asks a question that has a file's name in it. */
static int ask_about(Window *window, const char *title, const char *before, const char *path, const char *after, const char *const *buttons, int focus) {
    char text[PATH_ROOM + 80];
    text[0] = 0;
    append_text(text, sizeof text, before);
    append_text(text, sizeof text, file_name(path));
    append_text(text, sizeof text, after);
    append_text(text, sizeof text, others_change);
    return show_box(window, title, text, buttons, focus);
}

/* Says which file the styles went to. */
static void say_saved(Window *window, const char *path) {
    window->notice[0] = 0;
    append_text(window->notice, sizeof window->notice, "Styles saved in ");
    append_text(window->notice, sizeof window->notice, file_name(path));
    window->message = window->notice;
}

/* ---- Saving ---- */

/* Asks before a sheet that exists is written over. The Normal sheet has one place, unless the folder has its own. */
static int may_replace_sheet(Window *window, char *path) {
    static const char *const normal_buttons[] = {"Change Normal", "Cancel", NULL};
    static const char *const buttons[] = {"Replace", "Cancel", NULL};
    const char title[] = "Save Styles As";
    if (is_normal_sheet_name(path)) {
        if (access(path, F_OK) != 0) {
            char *normal = memory_resize(NULL, PATH_ROOM);
            if (!normal) return all_well(window, title, problem_text(EDIT_NO_ROOM));
            if (style_normal_path(normal, PATH_ROOM)) strcpy(path, normal);
            memory_free(normal);
        }
        return show_box(window, title, "This changes the Normal style sheet.\nOther documents that use it will change too.", normal_buttons, 1) == 0;
    }
    return access(path, F_OK) != 0 || ask_about(window, title, "", path, " already exists. Replace it?", buttons, 1) == 0;
}

/* Saves a sheet under a name the user chooses. File 0 is the attached one. */
static int save_styles_as(Window *window, unsigned file) {
    const Backdrop backdrop = window_backdrop(window);
    char *path = memory_resize(NULL, PATH_ROOM);
    int done = 0;
    if (!path) return all_well(window, "Save Styles As", problem_text(EDIT_NO_ROOM));
    path[0] = 0;
    done = file_box(&backdrop, BOX_SAVE_STYLES, path, NULL);
    redraw_all(window);
    if (done) done = may_replace_sheet(window, path);
    if (done) done = all_well(window, "Save Styles As", style_file_save_as(window->editor, window->cursor, file, window->path, path));
    if (done) say_saved(window, path);
    memory_free(path);
    return done;
}

/* Writes a sheet to the file it came from. */
static int update_sheet(Window *window, unsigned file, const char *title) {
    if (!all_well(window, title, style_file_save(window->editor, file))) return 0;
    say_saved(window, style_file_path(window->editor, file));
    return 1;
}

/* The Save button of Define Styles. */
static void save_styles(Window *window) {
    static const char *const normal_buttons[] = {"Save as new", "Cancel", NULL};
    static const char *const buttons[] = {"&Update", "&Save as new", "Cancel", NULL};
    const char *path = style_file_path(window->editor, 0);
    int choice;
    if (is_normal_sheet_name(path)) {
        if (show_box(window, "Save Styles", "The Normal style sheet stays as it is.\nSave these styles as a new sheet?", normal_buttons, 0) == 0)
            save_styles_as(window, 0);
        return;
    }
    choice = ask_about(window, "Save Styles", "Update ", path, "?", buttons, 0);
    if (choice == 1) save_styles_as(window, 0);
    if (choice == 0) update_sheet(window, 0, "Save Styles");
}

int may_leave_styles(Window *window) {
    static const char *const normal_buttons[] = {"&Save as new", "&Don't save", "Cancel", NULL};
    static const char *const buttons[] = {"&Update", "&Save as new", "&Don't save", "Cancel", NULL};
    Editor *editor = window->editor;
    unsigned file = 0;
    while ((file = (unsigned)style_file_unsaved(editor, file)) != 0) {
        const char *path = style_file_path(editor, file);
        const int is_normal = is_normal_sheet_name(path);
        int choice = is_normal ?
            show_box(window, "Style Sheet", "You changed the styles. The Normal sheet itself stays as it is.\nSave your changes as a new style sheet?", normal_buttons, 0) + 1 :
            ask_about(window, "Style Sheet", "Save changes to ", path, "?", buttons, 0);
        if (is_normal && !choice) return 0; /* Escape. */
        if (choice == 2) style_file_decline(editor, file);
        else if (choice == 1 ? !save_styles_as(window, file) : choice != 0 || !update_sheet(window, file, "Save Style Sheet")) return 0;
    }
    return 1;
}

/* ---- Attaching ---- */

/* Lets the user find a sheet, or name a new one, and attaches it. */
static void attach_chosen(Window *window) {
    static const char *const buttons[] = {"OK", "Cancel", NULL};
    const Backdrop backdrop = window_backdrop(window);
    char *path = memory_resize(NULL, PATH_ROOM);
    const char *problem = NULL;
    int done;
    if (!path) { all_well(window, "Style Sheet", problem_text(EDIT_NO_ROOM)); return; }
    path[0] = 0;
    done = file_box(&backdrop, BOX_ATTACH_STYLES, path, NULL);
    redraw_all(window);
    if (done) done = may_leave_styles(window);
    if (done && access(path, F_OK) != 0) {
        done = show_box(window, "Create Style Sheet", "The file does not exist. Create it now?", buttons, 0) == 0;
        if (done) problem = styles_create_file(path);
    }
    if (done && !problem) problem = styles_attach_file(window->editor, window->cursor, window->path, path);
    if (done) all_well(window, "Style Sheet", problem);
    memory_free(path);
}

void attach_styles_command(Window *window) {
    static const char *const buttons[] = {"Attach", "Normal", "Detach", "Cancel", NULL};
    char text[80] = "Current: ";
    int choice;
    append_text(text, sizeof text, window->editor->document.style_sheet);
    choice = show_box(window, "Style Sheet", text, buttons, 0);
    if (choice == 0) attach_chosen(window);
    if ((choice != 1 && choice != 2) || !may_leave_styles(window)) return;
    all_well(window, "Style Sheet", choice == 1 ? styles_attach_normal(window->editor, window->cursor) : styles_detach(window->editor, window->cursor));
}

/* ---- Recording ---- */

/* The Record box with the names it offers. Too much for the stack of a DOS program. */
typedef struct {
    BoxField fields[4];
    char names[STYLE_CODES][STYLE_NAME_ROOM];
    const char *choices[STYLE_CODES + 1];
    const Editor *editor;
} RecordDraft;

static const char *const kinds[] = {"Character", "Paragraph", "Section", NULL};

/* The number of the kind that a field names. */
static int kind_named(const char *name) {
    int kind = STYLE_OF_LETTERS;
    while (kind < STYLE_OF_SECTIONS && strcmp(kinds[kind], name)) ++kind;
    return kind;
}

/* Offers the names of one kind, and the first that is free. */
static void offer_names(RecordDraft *draft, int kind) {
    const int free_code = style_next_free(draft->editor, kind);
    int code, count = 0;
    for (code = 0; code < STYLE_CODES; ++code) {
        style_name(code, draft->names[code]);
        if (style_kind(code) == kind && *draft->names[code]) draft->choices[count++] = draft->names[code];
    }
    draft->choices[count] = NULL;
    draft->fields[1].choices = draft->choices;
    strcpy(draft->fields[1].value, free_code >= 0 ? draft->names[free_code] : draft->choices[0]);
}

/* Follows a change of the kind with that of the names. */
static void record_changed(void *context, BoxField *fields, int number) {
    if (number == 0) offer_names(context, kind_named(fields[0].value));
}

/* Keys have at most 2 letters and remarks 28. */
static int record_allowed(int field, const char *value) { return text_columns(value) <= (field == 2 ? STYLE_KEY : STYLE_REMARK); }

/* The number of the chosen name. */
static int chosen_code(const RecordDraft *draft) {
    int code = 0;
    while (code < STYLE_CODES - 1 && strcmp(draft->names[code], draft->fields[1].value)) ++code;
    return code;
}

/* Makes the style: a plain one, or the formatting where the cursor stands. */
static const char *make_style(const Window *window, int is_plain, int code, Style *style) {
    if (!is_plain) return style_at_cursor(window->editor, window->cursor, code, style);
    return style_plain(code, style) ? NULL : problem_text(EDIT_NO_ROOM);
}

/* Asks "Replace Heading 1 ...?" if the sheet has that style. */
static int may_replace_style(Window *window, const char *name, int code, int is_plain) {
    static const char *const buttons[] = {"OK", "Cancel", NULL};
    char text[100] = "Replace ";
    if (!style_find(styles_sheet(window->editor->document.shown_sheet), code)) return 1;
    append_text(text, sizeof text, name);
    append_text(text, sizeof text, is_plain ? " with a plain style?" : " with the cursor's formatting?");
    return show_box(window, "Replace Style", text, buttons, 0) == 0;
}

/* Shows what will be recorded, and puts it in the sheet if the user agrees. */
static void put_recorded(Window *window, const RecordDraft *draft, int is_plain, const char *title) {
    const char *const buttons[] = {"Record", "Cancel", NULL}, *const plain_buttons[] = {"Add", "Cancel", NULL};
    const int code = chosen_code(draft);
    const char *name = draft->names[code], *problem;
    char text[STYLE_TEXT_ROOM], heading[STYLE_NAME_ROOM + 8];
    Style style;
    if (!may_replace_style(window, name, code, is_plain)) return;
    problem = make_style(window, is_plain, code, &style);
    if (!problem) {
        strcpy(style.key, draft->fields[2].value);
        problem = style_set_remark(styles_sheet(window->editor->document.shown_sheet), &style, draft->fields[3].value);
    }
    if (!all_well(window, title, problem)) return;
    style_description(&style, text);
    strcpy(heading, is_plain ? "Add " : "Record ");
    append_text(heading, sizeof heading, name);
    if (show_box(window, heading, text, is_plain ? plain_buttons : buttons, 0) != 0) return;
    if (!all_well(window, title, style_put(window->editor, window->cursor, &style))) return;
    window->notice[0] = 0;
    append_text(window->notice, sizeof window->notice, is_plain ? "Added " : "Recorded ");
    append_text(window->notice, sizeof window->notice, name);
    append_text(window->notice, sizeof window->notice, "; the sheet has unsaved changes.");
    window->message = window->notice;
}

/* The box Record Style, or with `is_plain` Add Style. */
static void record_style(Window *window, int is_plain) {
    static const char *const labels[] = {"Kind", "Style name", "Key", "Remark"};
    const char *title = is_plain ? "Add Style" : "Record Style";
    const Backdrop backdrop = window_backdrop(window);
    char note[STYLE_TEXT_ROOM];
    RecordDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras;
    Style style;
    int number, code, done;
    if (!draft) { all_well(window, title, problem_text(EDIT_NO_ROOM)); return; }
    memset(draft, 0, sizeof *draft);
    memset(&extras, 0, sizeof extras);
    draft->editor = window->editor;
    for (number = 0; number < 4; ++number) {
        draft->fields[number].label = labels[number];
        draft->fields[number].kind = number < 2 ? FIELD_CHOICE : FIELD_TEXT;
        draft->fields[number].drops_list = number < 2;
        if (number > 1) draft->fields[number].allowed = record_allowed;
    }
    draft->fields[0].choices = kinds;
    strcpy(draft->fields[0].value, kinds[STYLE_OF_PARAGRAPHS]);
    offer_names(draft, STYLE_OF_PARAGRAPHS);
    extras.changed = record_changed;
    extras.context = draft;
    code = style_next_free(window->editor, STYLE_OF_PARAGRAPHS);
    if (make_style(window, is_plain, code < 0 ? NORMAL_STYLE : code, &style)) strcpy(note, "The formatting here can't be recorded. Move the cursor and try again.");
    else style_description(&style, note);
    done = box_form(&backdrop, title, draft->fields, 4, note, &extras);
    redraw_all(window);
    if (done) put_recorded(window, draft, is_plain, title);
    memory_free(draft);
}

/* ---- Applying and defining ---- */

/* What the user may type in the list below. */
static const StyleSheet *listed_sheet;
/* 1 if a typed key belongs to one of those styles. */
static int is_listed_key(int field, const char *key) { (void)field; return style_find_key(listed_sheet, key) != NULL; }

/* Drops the list of styles from the status line. Returns the chosen one's number, or -1. */
static int drop_styles(Window *window, const StyleSheet *sheet, int present) {
    const int width = window->width < 100 ? 22 : 30; /* Of the field with its label. */
    char *texts = memory_resize(NULL, (size_t)(sheet->count + 1) * LINE_ROOM);
    const char **entries = memory_resize(NULL, (size_t)(sheet->count + 1) * sizeof *entries);
    int number, selected = 0, code = -1;
    if (texts && entries) {
        char *chosen = texts + (size_t)sheet->count * LINE_ROOM;
        for (number = 0; number < sheet->count; ++number) {
            const Style *style = &sheet->styles[number];
            char *text = texts + (size_t)number * LINE_ROOM;
            entries[number] = text;
            style_name(style->code, text);
            strcat(text, " (");
            strcat(text, style->key);
            strcat(text, ") ");
            style_remark(sheet, style, text + strlen(text), STYLE_REMARK * 3 + 1);
            if (style->code == present) selected = number;
        }
        entries[number] = NULL;
        listed_sheet = sheet;
        if (drop_list(window->status_row, 50, width - 6, entries, selected, chosen, DROP_STYLES, is_listed_key) == 1) {
            const Style *typed = style_find_key(sheet, chosen);
            for (number = 0; number < sheet->count; ++number) if (!strcmp(chosen, entries[number])) code = sheet->styles[number].code;
            if (code < 0 && typed) code = typed->code;
        }
    } else window->message = problem_text(EDIT_NO_ROOM);
    memory_free(texts);
    memory_free(entries);
    return code;
}

/* Lets the user pick a style from the box or the status line's list, beginning at that of the cursor's paragraph. */
static void apply_style(Window *window, int drops_list) {
    const Backdrop backdrop = window_backdrop(window);
    uint32_t from, to;
    int result;
    const StyleSheet *sheet = styles_sheet(window->editor->document.shown_sheet);
    const int present = edit_paragraph_style(window->editor, window->cursor);
    const int code = drops_list && sheet->count ? drop_styles(window, sheet, present) : style_list_box(&backdrop, "Apply Style", sheet, present);
    redraw_all(window);
    if (code < 0) return;
    selection_range(window, &from, &to);
    result = edit_apply_style(window->editor, window->cursor, from, to, code);
    if (result == EDIT_FIELDS) show_problem(window, "Apply Style", "Apply character styles to ordinary letters, not fields.");
    else if (result < 0) show_problem(window, "Apply Style", problem_text(result));
}

/* Word's name for a style, or "Style" and its number. */
static void name_definition(int code, char name[STYLE_NAME_ROOM]) {
    style_name(code, name);
    if (*name) return;
    strcpy(name, "Style ");
    append_number(name, code);
}

/* The Cursor button of the Change box. It keeps the key and remark. */
static const char *take_cursor_style(void *context, Style *style) {
    const Window *window = context;
    Style captured;
    const char *problem = style_at_cursor(window->editor, window->cursor, style->code, &captured);
    if (problem) return problem;
    style->letters = captured.letters;
    style->layout = captured.layout;
    return NULL;
}

/* The Change button. A refused key or remark opens the box again with everything else still changed. */
static void change_style(Window *window, const Style *original) {
    const Backdrop backdrop = window_backdrop(window);
    Style style = *original;
    while (style_change_box(&backdrop, styles_sheet(window->editor->document.shown_sheet), &style, take_cursor_style, window)) {
        redraw_all(window);
        if (all_well(window, "Define Styles", style_put(window->editor, window->cursor, &style))) return;
    }
    redraw_all(window);
}

/* The Delete button. Returns 1 if the style is gone. */
static int delete_style(Window *window, int code) {
    static const char *const buttons[] = {"Delete", "Cancel", NULL};
    char text[STYLE_NAME_ROOM + 80] = "Delete ", name[STYLE_NAME_ROOM];
    if (style_in_use(window->editor, code))
        return all_well(window, "Define Styles", "This style is in use. Give that text another style before deleting it.");
    name_definition(code, name);
    append_text(text, sizeof text, name);
    append_text(text, sizeof text, "?\nOther documents that use this sheet may still need it.");
    return show_box(window, "Delete Style", text, buttons, 1) == 0 &&
        all_well(window, "Define Styles", style_delete(window->editor, window->cursor, code));
}

/* Shows the chosen style and the buttons for it. Returns the button's number, or -1. */
static int show_definition(Window *window, const StyleSheet *sheet, const Style *style) {
    static const char *const buttons[] = {"&List", "&Add", "&Change", "&Delete", "&Save", "Sa&ve As", "Cl&ose", NULL};
    enum { TEXT_ROOM = STYLE_TEXT_ROOM + LINE_ROOM + 140 };
    char *text = memory_resize(NULL, TEXT_ROOM), name[STYLE_NAME_ROOM], line[STYLE_REMARK * 3 + 1];
    int choice;
    if (!text) { window->message = problem_text(EDIT_NO_ROOM); return -1; }
    strcpy(text, "Sheet: ");
    append_text(text, TEXT_ROOM, window->editor->document.style_sheet);
    append_text(text, TEXT_ROOM, "\n");
    if (style) {
        name_definition(style->code, name);
        append_text(text, TEXT_ROOM, name);
        append_text(text, TEXT_ROOM, " (");
        append_text(text, TEXT_ROOM, style->key);
        append_text(text, TEXT_ROOM, ") ");
        style_remark(sheet, style, line, sizeof line);
        append_text(text, TEXT_ROOM, line);
        append_text(text, TEXT_ROOM, "\n");
        style_description(style, text + strlen(text));
    } else append_text(text, TEXT_ROOM, "This sheet has no styles yet. Choose Add to make one.");
    if (style_file_unsaved(window->editor, 0)) append_text(text, TEXT_ROOM, "\nSome style sheets have unsaved changes.");
    choice = show_box(window, "Define Styles", text, buttons, 0);
    memory_free(text);
    return choice;
}

/* Does what a button of Define Styles asks for the style `*code`, and says in it which one to show next. */
static void use_definition(Window *window, int button, int *code) {
    const StyleSheet *sheet = styles_sheet(window->editor->document.shown_sheet);
    const Style *style = style_find(sheet, *code);
    const int count = sheet->count;
    if (button == 1) {
        record_style(window, 1);
        sheet = styles_sheet(window->editor->document.shown_sheet);
        if (sheet->count > count) *code = sheet->styles[sheet->count - 1].code;
    } else if (button == 4) save_styles(window);
    else if (button == 5) save_styles_as(window, 0);
    else if (!style) show_problem(window, "Define Styles", "Choose a style from the list first.");
    else if (button == 2) change_style(window, style);
    else if (delete_style(window, *code)) {
        sheet = styles_sheet(window->editor->document.shown_sheet);
        *code = sheet->count ? sheet->styles[0].code : -1;
    }
}

/* Goes on between the list and the chosen style until the user leaves and has answered what to do with the changes. */
static void define_styles(Window *window) {
    const Backdrop backdrop = window_backdrop(window);
    int code = edit_paragraph_style(window->editor, window->cursor), shows_list = 1;
    for (;;) {
        const StyleSheet *sheet = styles_sheet(window->editor->document.shown_sheet);
        int button;
        if (shows_list && sheet->count) {
            const int chosen = style_list_box(&backdrop, "Define Styles", sheet, code);
            redraw_all(window);
            shows_list = 0;
            if (chosen < 0) {
                if (may_leave_styles(window)) return;
                continue;
            }
            code = chosen;
        }
        button = show_definition(window, sheet, style_find(sheet, code));
        if (button < 0 || button == 6) {
            if (may_leave_styles(window)) return;
            continue;
        }
        shows_list = button < 4;
        if (button) use_definition(window, button, &code);
        if (button != 0) refresh_styles(window);
    }
}

/* ---- The commands ---- */

/* The other commands need a sheet. Without one they get the Normal sheet, which goes away again if nothing used it, so
   that looking at the styles never changes a document. */
void styles_command(Window *window, int command) {
    static const char *const buttons[] = {"Use Normal", "Cancel", NULL};
    const char *title = command == COMMAND_DEFINE_STYLES ? "Define Styles" : command == COMMAND_RECORD_STYLE ? "Record Style" : "Apply Style";
    Editor *editor = window->editor;
    const int is_lent = !editor->document.shown_sheet;
    if (is_lent) {
        const char *name = editor->document.style_sheet;
        if (*name && !is_normal_sheet_name(name)) {
            char text[140] = "The style sheet ";
            append_text(text, sizeof text, name);
            append_text(text, sizeof text, " can't be read.\nUse the Normal style sheet instead?");
            if (show_box(window, title, text, buttons, 1) != 0) return;
        }
        if (!all_well(window, title, styles_attach_normal(editor, window->cursor))) return;
        refresh_styles(window);
    }
    if (command == COMMAND_DEFINE_STYLES) define_styles(window);
    else if (command == COMMAND_RECORD_STYLE) record_style(window, 0);
    else apply_style(window, command == COMMAND_NONE);
    if (is_lent) styles_drop_unused(editor, &window->cursor);
}
