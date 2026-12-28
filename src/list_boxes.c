/* Index and contents forms keep the C++ labels, defaults and acceptance rules. */
#include "list_boxes.h"
#include "form_fields.h"
#include "paragraph_boxes.h"
#include "memory.h"
#include <string.h>

static const char *const levels[] = {
    "Not in the contents", "Main heading", "Level 2", "Level 3", "Level 4",
    "Level 5", "Level 6", "Level 7", "Level 8", "Level 9", NULL
};
static const char *const numbers[] = {"None", "Right edge", "Right, dotted", "After a comma", NULL};
static const char *const places[] = {"At the cursor", "At the end", NULL};
static const char mark_note[] = "The mark stays in the text but is not printed.";

typedef struct {
    BoxField fields[2];
    Editor *editor;
    uint32_t *cursor, from, to, *moved;
    int result, heading;
} MarkDraft;

/* Apply a mark and keep the form open with the core's own explanation on failure. */
static const char *mark_accept(void *context, BoxField *fields) {
    MarkDraft *draft = context;
    const char *problem = NULL;
    if (draft->heading)
        draft->result = set_heading_level(draft->editor, draft->cursor, draft->from, draft->to,
                                         choice_number(levels, fields[0].value), &problem);
    else
        draft->result = mark_index_entry(draft->editor, draft->cursor, draft->from,
                                        fields[0].value, fields[1].value, draft->moved, &problem);
    if (problem) return problem;
    return draft->result < 0 ? problem_text(draft->result) : NULL;
}

/* Offer visible selected words and insert an index mark when accepted. */
int index_entry_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor,
                    uint32_t from, uint32_t to, uint32_t *moved) {
    MarkDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras;
    int result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft); memset(&extras, 0, sizeof extras);
    draft->editor = editor;
    draft->cursor = cursor;
    draft->from = from;
    draft->to = to;
    draft->moved = moved;
    extras.accept = mark_accept; extras.context = draft;
    setup_field(&draft->fields[0], "&Entry", NULL, FIELD_TEXT, NULL, NULL);
    setup_field(&draft->fields[1], "&Below main entry", NULL, FIELD_TEXT, NULL, NULL);
    words_at_cursor(editor, from, to, draft->fields[0].value, sizeof draft->fields[0].value);
    if (box_form(backdrop, "Index Entry", draft->fields, 2, mark_note, &extras)) result = draft->result;
    memory_free(draft); return result;
}

/* Default ordinary paragraphs to a main heading and apply the chosen level. */
int heading_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    MarkDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras;
    int level, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft); memset(&extras, 0, sizeof extras);
    draft->editor = editor;
    draft->cursor = cursor;
    draft->from = from;
    draft->to = to;
    draft->heading = 1;
    extras.accept = mark_accept; extras.context = draft;
    setup_field(&draft->fields[0], "&This paragraph is", NULL, FIELD_CHOICE, levels, NULL);
    level = heading_level(editor, from);
    choice_value(&draft->fields[0], level ? level : 1);
    if (box_form(backdrop, "Heading", draft->fields, 1, mark_note, &extras)) result = draft->result;
    memory_free(draft); return result;
}

/* Restrict each level's indentation to two inches, as in the reference form. */
static int indent_allowed(int field, const char *text) {
    int value;
    (void)field;
    return measurement_read(text, "in", &value) && value >= 0 && value <= 2880;
}

/* Ask for list appearance and placement, or explain which marks must be made first. */
int list_box(const Backdrop *backdrop, const Editor *editor, int kind, ListLook *look) {
    static const char *const okay[] = {"OK", NULL};
    BoxField *fields;
    const char *lines[3], *title = kind == LIST_INDEX ? "Index" : "Table of Contents";
    char note[100], *end;
    int update, count = 2, result, index = kind == LIST_INDEX;
    uint32_t marked = marked_entries(editor, kind, &update);
    if (!marked) {
        lines[0] = index ? "Nothing is marked for the index yet." : "No headings are marked yet.";
        lines[1] = index ? "Mark words with Insert > Index Entry first." : "Mark them with Insert > Heading first.";
        lines[2] = NULL;
        ask(backdrop, title, lines, okay, 0); return 0;
    }
    fields = memory_resize(NULL, 4 * sizeof *fields);
    if (!fields) {
        lines[0] = problem_text(EDIT_NO_ROOM); lines[1] = NULL;
        ask(backdrop, title, lines, okay, 0); return 0;
    }
    setup_field(&fields[0], "&Page numbers", NULL, FIELD_CHOICE, numbers + (index ? 1 : 0), NULL);
    strcpy(fields[0].value, numbers[index ? NUMBERS_RIGHT : NUMBERS_DOTTED]);
    setup_field(&fields[1], "&Indent each level", NULL, FIELD_TEXT, NULL, indent_allowed);
    strcpy(fields[1].value, index ? "0.2\"" : "0.4\"");
    if (index) {
        setup_field(&fields[count], "C&apitalize main entries", NULL, FIELD_CHECK, on_off, NULL);
        strcpy(fields[count++].value, "On");
    }
    if (!update) {
        setup_field(&fields[count], "P&lace", NULL, FIELD_CHOICE, places, NULL);
        strcpy(fields[count++].value, places[index ? 1 : 0]);
    }
    strcpy(note, update ? "Replaces the one made earlier, with " : "Makes it from ");
    end = number_write(note + strlen(note), (int32_t)marked);
    strcpy(end, index ? (marked == 1 ? " entry." : " entries.") : (marked == 1 ? " heading." : " headings."));
    result = box_form(backdrop, title, fields, count, note, NULL);
    if (result) {
        look->numbers = choice_number(numbers, fields[0].value);
        look->indent = 288;
        measurement_read(fields[1].value, "in", &look->indent);
        look->capitals = index ? !strcmp(fields[2].value, "On") : 1;
        look->at_end = update || !strcmp(fields[count - 1].value, places[1]);
    }
    memory_free(fields); return result;
}
