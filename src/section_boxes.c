/* Section and margin forms keep one draft, applying only changed nonblank fields. */
#include "paragraph_boxes.h"
#include "form_fields.h"
#include "memory.h"
#include <string.h>

/* The boxes Section and Margins. */
typedef struct {
    BoxField fields[10];
    int32_t values[MOST_SECTION_VALUES]; /* What to change; SECTION_MIXED leaves a setting alone. */
    Editor *editor;
    uint32_t cursor, from, to;
    int is_margin;                       /* 1 for Margins. */
    int result;                          /* An EDIT_ result, once OK was chosen. */
} SectionDraft;

/* Apply changed fields, leaving an unsuccessful section edit open with its exact explanation. */
static const char *section_accept(void *context, BoxField *fields) {
    SectionDraft *draft = context;
    int field;
    for (field = 0; field < MOST_SECTION_VALUES; ++field) draft->values[field] = SECTION_MIXED;
    for (field = draft->is_margin ? 1 : 0; field < (draft->is_margin ? 9 : SECTION_VALUES); ++field) {
        int measured;
        if (!fields[field].changed || !*fields[field].value) continue;
        if (!draft->is_margin) section_read(field, fields[field].value, &draft->values[field]);
        else if (field == 8) draft->values[MARGIN_MIRROR] = !strcmp(fields[field].value, "On");
        else if (measurement_read(fields[field].value, "in", &measured)) draft->values[margin_properties[field - 1]] = measured;
    }
    for (field = 0; field < MOST_SECTION_VALUES && draft->values[field] == SECTION_MIXED; ++field) {}
    if (field == MOST_SECTION_VALUES) { draft->result = EDIT_DONE; return NULL; }
    draft->result = edit_format_sections(draft->editor, draft->cursor, draft->from, draft->to, draft->is_margin, draft->values);
    if (draft->result >= 0) return NULL;
    if (draft->result == EDIT_STYLED || draft->result == PROBLEM_SECTION_STYLED) return draft->is_margin ?
        "This section is formatted by a style sheet, so its margins can't be changed yet." :
        "This section is formatted by a style sheet, so it can't be changed yet.";
    if (draft->result == PROBLEM_RANGE && draft->is_margin) return "A margin or page size is too large.";
    return problem_text(draft->result);
}

/* Allocate one form and retain the target for its accept hook. */
static SectionDraft *section_draft(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int is_margin) {
    SectionDraft *draft = memory_resize(NULL, sizeof *draft);
    if (draft) {
        memset(draft, 0, sizeof *draft);
        draft->editor = editor;
        draft->cursor = cursor;
        draft->from = from;
        draft->to = to;
        draft->is_margin = is_margin;
        edit_section_values(editor, from, to, is_margin, draft->values);
    }
    return draft;
}

/* Edit section starts, columns, numbering and footnote placement as one change. */
int section_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const char *const labels[] = { "&Start section", "Co&lumns", "S&pace between", "S&tart at", "&Number style", "N&umber lines", "&Restart", "Count &by", "&Distance from text", "Pl&ace notes at" };
    SectionDraft *draft = section_draft(editor, cursor, from, to, 0);
    BoxExtras extras = { NULL, 0, NULL, section_changed, section_accept, NULL, 0 };
    int field, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    extras.context = draft;
    for (field = 0; field < SECTION_VALUES; ++field) {
        const char *const *choices = section_choices(field);
        int32_t value = draft->values[field];
        section_field(&draft->fields[field], labels[field], field == 0 ? "Section" : field == 3 ? "Page numbers" :
                      field == 5 ? "Line numbers" : field == 9 ? "Footnotes" : NULL, choices,
                      field == SECTION_LINE_NUMBERS ? FIELD_CHECK : choices && choices[1] ? FIELD_CHOICE : FIELD_TEXT,
                      value, field == SECTION_GAP || field == SECTION_LINE_DISTANCE);
        draft->fields[field].allowed = section_allowed;
        if (field == SECTION_FIRST_PAGE && value != SECTION_MIXED) {
            if (value == SECTION_CONTINUES) strcpy(draft->fields[field].value, "Continue");
            else number_write(draft->fields[field].value, value);
        }
    }
    if (box_form(backdrop, "Format Section", draft->fields, SECTION_VALUES, "", &extras)) result = draft->result;
    memory_free(draft);
    return result;
}

/* Edit paper dimensions and margins, preserving mixed blanks until explicitly changed. */
int margins_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const char *const labels[] = { "&Paper", "&Width", "&Height", "&Top", "&Bottom", "&Left", "&Right", "&Gutter for binding", "&Mirror margins" };
    SectionDraft *draft = section_draft(editor, cursor, from, to, 1);
    BoxExtras extras = { NULL, 0, NULL, margins_changed, section_accept, NULL, 0 };
    int field, paper, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    extras.context = draft;
    section_field(&draft->fields[0], labels[0], "Page", papers, FIELD_CHOICE, SECTION_MIXED, 0);
    if (draft->values[PAGE_WIDTH] != SECTION_MIXED && draft->values[PAGE_HEIGHT] != SECTION_MIXED) {
        strcpy(draft->fields[0].value, "Custom");
        for (paper = 0; paper < 3; ++paper)
            if (draft->values[PAGE_WIDTH] == paper_sizes[paper][0] && draft->values[PAGE_HEIGHT] == paper_sizes[paper][1])
                strcpy(draft->fields[0].value, papers[paper]);
    }
    for (field = 1; field < 9; ++field) {
        section_field(&draft->fields[field], labels[field], field == 3 ? "Margins" : NULL,
                      field == 8 ? on_off : NULL, field == 8 ? FIELD_CHECK : FIELD_TEXT,
                      draft->values[margin_properties[field - 1]], field != 8);
        if (field != 8) draft->fields[field].allowed = margin_allowed;
    }
    if (box_form(backdrop, "Format Margins", draft->fields, 9, "", &extras)) result = draft->result;
    memory_free(draft);
    return result;
}
