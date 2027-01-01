/* Paragraph extras use the C++ forms, with one small draft and one document edit. */
#include "paragraph_boxes.h"
#include "form_fields.h"
#include "memory.h"
#include <string.h>

static const char *const header_from[] = { "Left margin", "Edge of paper", NULL };

/* The boxes Borders, Position and Header/Footer, by `kind`. `result` is an EDIT_ result, once OK was chosen. */
typedef struct {
    BoxField fields[9];
    Editor *editor;
    uint32_t cursor, from, to;
    int kind, result;
    FormatChange change;
} ParagraphDraft;

/* The box Tabs. Nothing in the document changes before OK. The lists stand behind it in the same block of memory. */
typedef struct {
    BoxField fields[4];
    Editor *editor;
    uint32_t cursor, from, to;
    FormatChange changes[60];   /* What was done in the box so far, */
    int count;                  /* and how many of them. */
    int stop_count, capacity;   /* The stops there are now, and the room for them. */
    int selected;               /* The position of the chosen stop, or MIXED. */
    TabStop *stops, *trial;     /* `trial` is what a change would make of them. */
    const char **choices;       /* The list that the field offers, */
    char (*labels)[32];         /* and its texts. */
    char note[97];              /* The line that tells about the selection. */
} TabsDraft;

/* Return the original explanation for a failure shared by these boxes. */
const char *problem_text(int problem) {
    switch (problem) {
    case EDIT_NO_ROOM: return "There isn't enough memory or disk space for this.";
    case EDIT_STYLED: return "Paragraph uses an external style; its properties cannot yet be edited";
    case PROBLEM_TABS_FULL: return "Word stores at most 19 tab stops per paragraph";
    case PROBLEM_TAB_TAKEN: return "A stop already occupies the new position";
    case PROBLEM_TABS_DAMAGED: return "Tab table has duplicate stops or no terminator";
    case PROBLEM_NO_PAGES: return "Choose at least one page for the header or footer.";
    case PROBLEM_IS_HEADER: return "Change the paragraph to Body text before positioning it.";
    case PROBLEM_NOT_HEADER: return "Choose Header or Footer before setting its distance from the page edge.";
    case PROBLEM_LAST_EMPTY: return "Type text in the final empty paragraph before making it a header or footer.";
    case PROBLEM_HEADER_DISTANCE: return "The distance must fit between the top and bottom of the page.";
    case PROBLEM_NO_HEIGHT: return "These margins leave no room for text between top and bottom.";
    case PROBLEM_NO_WIDTH: return "These margins leave no room for text between left and right.";
    case PROBLEM_MANY_COLUMNS: return "This section has more columns than can be changed here.";
    case PROBLEM_COLUMNS_NO_ROOM: return "These columns leave no room for text.";
    case PROBLEM_SECTION_STYLED: return "This section is formatted by a style sheet, so it can't be changed yet.";
    case PROBLEM_RANGE: return "A section setting is outside the available range.";
    default: return "Paragraph value is out of range";
    }
}

/* Show an application error in the separate OK question used by Tabs and Borders. */
static void show_problem(const Backdrop *backdrop, const char *title, const char *problem) {
    char lines[3][65];
    const char *messages[4], *start = problem;
    static const char *const buttons[] = { "OK", NULL };
    int line;
    for (line = 0; line < 3 && *start; ++line) {
        size_t length = strlen(start), used;
        if (length > 64) {
            length = 64;
            while (length && start[length] != ' ') --length;
            if (!length) length = 64;
        }
        used = length;
        memcpy(lines[line], start, length);
        lines[line][length] = 0;
        messages[line] = lines[line];
        start += used;
        while (*start == ' ') ++start;
    }
    messages[line] = NULL;
    ask(backdrop, title, messages, buttons, 0);
}

/* Edit border and shading properties, leaving every untouched mixed field alone. */
int borders_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const int properties[] = { BORDER_TYPE, BORDER_STYLE, BORDER_COLOR, BORDER_ABOVE, BORDER_BELOW,
                                      BORDER_LEFT, BORDER_RIGHT, BORDER_SHADING, SHADING_COLOR };
    static const char *const labels[] = { "&Border", "&Line style", "L&ine color", "&Above", "B&elow", "Le&ft", "&Right", "A&mount", "&Shading color" };
    ParagraphDraft *draft = memory_resize(NULL, sizeof *draft);
    BoxExtras extras = { NULL, 0, NULL, border_changed, NULL, NULL, 0 };
    int common[MOST_PROPERTIES], number, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    memset(draft, 0, sizeof *draft);
    edit_extra_values(editor, from, to, CHANGE_BORDERS, common);
    draft->change.kind = CHANGE_BORDERS;
    for (number = 0; number < MOST_PROPERTIES; ++number) draft->change.values[number] = MIXED;
    for (number = 0; number < 9; ++number) {
        BoxField *field = &draft->fields[number];
        const char *const *choices = number == 0 ? border_shapes : number == 1 ? border_styles :
            number == 2 || number == 8 ? border_colors : number == 7 ? shading : on_off;
        setup_field(field, labels[number], number == 0 ? "Lines" : number == 3 ? "Sides" : number == 7 ? "Shading" : NULL,
                    number >= 3 && number <= 6 ? FIELD_CHECK : number == 7 ? FIELD_TEXT : FIELD_CHOICE,
                    choices, number == 7 ? border_allowed : NULL);
        if (common[properties[number]] == MIXED) continue;
        if (number == 7) percent_write(field->value, common[properties[number]]);
        else choice_value(field, common[properties[number]]);
    }
    if (box_form(backdrop, "Format Borders", draft->fields, 9, "", &extras)) {
        for (number = 0; number < 9; ++number) {
            BoxField *field = &draft->fields[number];
            int value;
            if (!field->changed || !*field->value) continue;
            if (number == 7) percent_read(field->value, &value);
            else value = choice_number(field->choices, field->value);
            draft->change.values[properties[number]] = value;
        }
        for (number = 0; number < MOST_PROPERTIES && draft->change.values[number] == MIXED; ++number) {}
        result = number == MOST_PROPERTIES ? EDIT_DONE : edit_change_paragraphs(editor, cursor, from, to, &draft->change, 1);
        if (result < 0) show_problem(backdrop, "Format Borders", result == EDIT_STYLED ?
            "Paragraph uses an external style; its borders cannot yet be edited" :
            result == PROBLEM_RANGE ? "Border value is out of range" : problem_text(result));
    }
    memory_free(draft);
    return result;
}

/* Apply a Position or Header/Footer draft and retain its problem in the note line. */
static const char *paragraph_accept(void *context, BoxField *fields) {
    ParagraphDraft *draft = context;
    int field, count = draft->kind == CHANGE_POSITION ? POSITION_VALUES : HEADER_VALUES;
    for (field = 0; field < MOST_PROPERTIES; ++field) draft->change.values[field] = MIXED;
    for (field = 0; field < count; ++field) {
        int value;
        if (!fields[field].changed || !*fields[field].value) continue;
        if (draft->kind == CHANGE_POSITION) position_read(field, fields[field].value, &value);
        else if (field == HEADER_DISTANCE) measurement_read(fields[field].value, "in", &value);
        else value = choice_number(fields[field].choices, fields[field].value);
        draft->change.values[field] = value;
    }
    for (field = 0; field < count && draft->change.values[field] == MIXED; ++field) {}
    if (field == count) { draft->result = EDIT_DONE; return NULL; }
    draft->change.kind = draft->kind;
    draft->result = draft->kind == CHANGE_HEADER ?
        edit_header_footer(draft->editor, draft->cursor, draft->from, draft->to, draft->change.values) :
        edit_change_paragraphs(draft->editor, draft->cursor, draft->from, draft->to, &draft->change, 1);
    if (draft->result >= 0) return NULL;
    if (draft->result == EDIT_STYLED) return draft->kind == CHANGE_POSITION ?
        "This paragraph uses a style sheet; its position can't be changed yet." :
        "Paragraph uses an external style; its properties cannot yet be edited";
    if (draft->result == PROBLEM_SECTION_STYLED && draft->kind == CHANGE_HEADER)
        return "This section uses a style sheet, so its header position can't be changed yet.";
    if (draft->result == PROBLEM_RANGE) return draft->kind == CHANGE_POSITION ?
        "Position is outside its documented range." : "Choose Body text, Header or Footer, and the pages where it belongs.";
    return problem_text(draft->result);
}

/* Keep the edit target in the single allocation shared by hooks and fields. */
static ParagraphDraft *paragraph_draft(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int kind) {
    ParagraphDraft *draft = memory_resize(NULL, sizeof *draft);
    if (draft) {
        memset(draft, 0, sizeof *draft);
        draft->editor = editor;
        draft->cursor = cursor;
        draft->from = from;
        draft->to = to;
        draft->kind = kind;
    }
    return draft;
}

/* Edit paragraph position with the reference named places and measurement choices. */
int position_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const char *const labels[] = { "&Horizontal place", "&Measured from", "&Vertical place", "M&easured from", "&Paragraph width", "&Distance from text" };
    ParagraphDraft *draft = paragraph_draft(editor, cursor, from, to, CHANGE_POSITION);
    BoxExtras extras = { NULL, 0, NULL, NULL, paragraph_accept, NULL, 0 };
    int common[MOST_PROPERTIES], field, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    extras.context = draft;
    edit_extra_values(editor, from, to, CHANGE_POSITION, common);
    for (field = 0; field < POSITION_VALUES; ++field) {
        int value = common[field], named = field == POSITION_ACROSS ? -80 - value :
            field == POSITION_DOWN ? -70 - value : field == POSITION_WIDTH ? -90 - value : value;
        setup_field(&draft->fields[field], labels[field], field == 0 ? "Horizontal" : field == 2 ? "Vertical" : NULL,
                    field == 1 || field == 3 ? FIELD_CHOICE : FIELD_TEXT, position_choices(field), position_valid);
        if (value == MIXED) continue;
        choice_value(&draft->fields[field], named);
        if (!*draft->fields[field].value) inches_write(draft->fields[field].value, value);
    }
    if (box_form(backdrop, "Format Position", draft->fields, POSITION_VALUES,
                 "Type inches, cm or pt. In line: with the text.", &extras)) result = draft->result;
    memory_free(draft);
    return result;
}

/* Show the chosen running-text distance and turn previously disabled pages on. */
static void header_changed(void *context, BoxField *fields, int field) {
    ParagraphDraft *draft = context;
    int page, body = !strcmp(fields[0].value, "Body text");
    if (field != 0) return;
    if (!fields[4].changed) {
        if (body) *fields[4].value = 0;
        else {
            int distance = edit_header_distance(draft->editor, draft->cursor, !strcmp(fields[0].value, "Footer"));
            if (distance == MIXED) *fields[4].value = 0;
            else inches_write(fields[4].value, distance);
        }
    }
    if (body) return;
    if (!strcmp(fields[1].value, "Off") && !strcmp(fields[2].value, "Off") && !strcmp(fields[3].value, "Off"))
        for (page = 1; page <= 3; ++page) { strcpy(fields[page].value, "On"); fields[page].changed = 1; }
}

/* Edit running-text flags and section distance together, keeping errors in the form. */
int header_footer_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    static const char *const labels[] = { "&Paragraph", "&First page", "O&dd pages", "&Even pages", "D&istance from edge", "&Align at" };
    ParagraphDraft *draft = paragraph_draft(editor, cursor, from, to, CHANGE_HEADER);
    BoxExtras extras = { NULL, 0, NULL, header_changed, paragraph_accept, NULL, 0 };
    int common[MOST_PROPERTIES], field, result = EDIT_NOTHING;
    if (!draft) return EDIT_NO_ROOM;
    extras.context = draft;
    edit_extra_values(editor, from, to, CHANGE_HEADER, common);
    for (field = 0; field < HEADER_VALUES; ++field) {
        BoxField *entry = &draft->fields[field];
        setup_field(entry, labels[field], NULL, field == 4 ? FIELD_TEXT : field > 0 && field < 4 ? FIELD_CHECK : FIELD_CHOICE,
                    field == 0 ? header_kinds : field == 5 ? header_from : field == 4 ? NULL : on_off, field == 4 ? header_allowed : NULL);
        if (common[field] == MIXED) continue;
        if (field == HEADER_DISTANCE) inches_write(entry->value, common[field]);
        else choice_value(entry, common[field]);
    }
    if (box_form(backdrop, "Format Header/Footer", draft->fields, HEADER_VALUES,
                 "Header: from top edge. Footer: from bottom edge.", &extras)) result = draft->result;
    memory_free(draft);
    return result;
}

/* Validate the positive measured location of a tab stop. */
static int tab_allowed(int field, const char *text) {
    int value;
    (void)field;
    return measurement_read(text, "in", &value) && value > 0;
}

/* Bind the variable stop list within the draft's one allocation. */
static void tabs_storage(TabsDraft *draft, int capacity) {
    draft->capacity = capacity;
    draft->stops = (TabStop *)(draft + 1);
    draft->trial = draft->stops + capacity;
    draft->choices = (const char **)(draft->trial + capacity);
    draft->labels = (char (*)[32])(draft->choices + capacity + 2);
}

/* Size a tab draft without overflowing a DOS allocation or its 16-bit size. */
static size_t tabs_size(int capacity) {
    unsigned long size = sizeof(TabsDraft) + (unsigned long)capacity *
        (2 * sizeof(TabStop) + sizeof(char *) + 32) + 2 * sizeof(char *);
    return size <= 65500UL ? (size_t)size : 0;
}

/* Rebuild all fields and the clipped stop summary after a successful staged edit. */
static void tabs_show(TabsDraft *draft) {
    int stop, field;
    BoxField *fields = draft->fields;
    strcpy(fields[0].value, "New");
    *fields[1].value = 0;
    strcpy(fields[2].value, tab_kinds[0]);
    strcpy(fields[3].value, tab_leaders[0]);
    strcpy(draft->note, draft->stop_count ? "Set now:" : "No tab stops set yet.");
    draft->choices[0] = "New";
    for (stop = 0; stop < draft->stop_count; ++stop) {
        TabStop *entry = &draft->stops[stop];
        char place[16];
        size_t length;
        inches_write(place, entry->place);
        strcpy(draft->labels[stop], place);
        if (entry->kind == MIXED || entry->leader == MIXED) strcat(draft->labels[stop], " (mixed)");
        draft->choices[stop + 1] = draft->labels[stop];
        length = strlen(draft->note);
        if (length + strlen(place) + 2 < sizeof draft->note) {
            strcat(draft->note, " ");
            strcat(draft->note, place);
        }
        if (draft->selected != entry->place) continue;
        strcpy(fields[0].value, draft->labels[stop]);
        strcpy(fields[1].value, place);
        *fields[2].value = *fields[3].value = 0;
        choice_value(&fields[2], entry->kind);
        choice_value(&fields[3], entry->leader);
    }
    draft->choices[draft->stop_count + 1] = NULL;
    fields[0].choices = draft->choices;
    for (field = 0; field < 4; ++field) fields[field].changed = 0;
    if (draft->count == 60) strcpy(draft->note, "The list is full (60 changes). Choose OK or Cancel.");
}

/* Choosing a stop loads its values without staging a change. */
static void tabs_changed(void *context, BoxField *fields, int field) {
    TabsDraft *draft = context;
    int stop;
    if (field != 0) return;
    draft->selected = MIXED;
    for (stop = 0; stop < draft->stop_count; ++stop)
        if (!strcmp(fields[0].value, draft->labels[stop])) draft->selected = draft->stops[stop].place;
    tabs_show(draft);
}

/* Stage one tab action only after every selected paragraph accepts its result. */
static const char *tabs_button(void *context, BoxField *fields, int button) {
    TabsDraft *draft = context;
    FormatChange *change;
    int value, property, result;
    if (draft->count == 60) return "The list is full (60 changes). Choose OK or Cancel.";
    change = &draft->changes[draft->count];
    change->kind = CHANGE_TAB;
    for (property = 0; property < MOST_PROPERTIES; ++property) change->values[property] = MIXED;
    change->values[TAB_ACTION] = button == 0 ? TAB_SET : button == 1 ? TAB_CLEAR : TAB_CLEAR_ALL;
    if (button != 2) {
        if (button == 1 && draft->selected != MIXED) value = draft->selected;
        else if (!measurement_read(fields[1].value, "in", &value) || value <= 0)
            return button == 0 ? "Type a position first, such as 1.5 or 4 cm." : "Choose the tab stop to clear first.";
        change->values[TAB_PLACE] = value;
    } else change->values[TAB_PLACE] = 0;
    if (button == 0) {
        change->values[TAB_BEFORE] = draft->selected;
        for (property = 2; property <= 3; ++property)
            if (fields[property].changed && *fields[property].value)
                change->values[property == 2 ? TAB_KIND : TAB_LEADER] = choice_number(fields[property].choices, fields[property].value);
    }
    result = edit_tab_stops(draft->editor, draft->from, draft->to, draft->changes, draft->count + 1,
                            draft->trial, draft->capacity);
    if (result < 0 || result > draft->capacity) {
        if (result == EDIT_STYLED) return "Paragraph uses an external style; its tab stops cannot yet be edited";
        return result > draft->capacity ? problem_text(EDIT_NO_ROOM) : result == PROBLEM_RANGE ?
            "Tab position or choice is out of range" : problem_text(result);
    }
    memcpy(draft->stops, draft->trial, (size_t)result * sizeof *draft->stops);
    ++draft->count;
    draft->stop_count = result;
    draft->selected = button == 0 ? change->values[TAB_PLACE] : MIXED;
    tabs_show(draft);
    return NULL;
}

/* OK stages any pending stop edit before applying the accumulated actions once. */
static const char *tabs_accept(void *context, BoxField *fields) {
    return fields[1].changed || fields[2].changed || fields[3].changed ? tabs_button(context, fields, 0) : NULL;
}

/* Allocate room for the initial union and sixty possible new positions before opening the form. */
static TabsDraft *tabs_draft(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int *problem) {
    TabsDraft *draft = NULL;
    int capacity = MOST_TAB_STOPS + 61;
    for (;;) {
        TabsDraft *larger;
        int count;
        size_t size = tabs_size(capacity);
        if (!size) break;
        larger = memory_resize(draft, size);
        if (!larger) break;
        draft = larger;
        memset(draft, 0, sizeof *draft);
        tabs_storage(draft, capacity);
        count = edit_tab_stops(editor, from, to, NULL, 0, draft->stops, capacity);
        if (count < 0) { *problem = count; memory_free(draft); return NULL; }
        if (count <= capacity - 60) {
            draft->editor = editor;
            draft->cursor = cursor;
            draft->from = from;
            draft->to = to;
            draft->stop_count = count;
            draft->selected = MIXED;
            return draft;
        }
        if (count > 32706) break;
        capacity = (count + 61) & ~1;
    }
    memory_free(draft);
    *problem = EDIT_NO_ROOM;
    return NULL;
}

/* Edit tab stops in a staged list, with Set and Clear sharing a single undo step. */
int tabs_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to) {
    TabsDraft *draft;
    int result = EDIT_NOTHING;
    BoxExtras extras = { tab_buttons, 3, tabs_button, tabs_changed, tabs_accept, NULL, 0 };
    draft = tabs_draft(editor, cursor, from, to, &result);
    if (!draft) {
        show_problem(backdrop, "Format Tabs", result == EDIT_STYLED ?
            "Paragraph uses an external style; its tab stops cannot yet be edited" :
            result == PROBLEM_RANGE ? "Tab position or choice is out of range" : problem_text(result));
        return result;
    }
    extras.context = draft;
    setup_field(&draft->fields[0], "&Tab stop", NULL, FIELD_CHOICE, draft->choices, NULL);
    setup_field(&draft->fields[1], "&Position", NULL, FIELD_TEXT, tab_positions, tab_allowed);
    setup_field(&draft->fields[2], "L&ine up text", NULL, FIELD_CHOICE, tab_kinds, NULL);
    setup_field(&draft->fields[3], "&Fill the gap with", NULL, FIELD_CHOICE, tab_leaders, NULL);
    tabs_show(draft);
    if (box_form(backdrop, "Format Tabs", draft->fields, 4, draft->note, &extras)) {
        result = draft->count ? edit_change_paragraphs(editor, cursor, from, to, draft->changes, draft->count) : EDIT_DONE;
        if (result < 0) show_problem(backdrop, "Format Tabs", result == EDIT_STYLED ?
            "Paragraph uses an external style; its tab stops cannot yet be edited" :
            result == PROBLEM_RANGE ? "Tab position or choice is out of range" : problem_text(result));
    }
    memory_free(draft);
    return result;
}
