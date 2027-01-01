/* Definition forms stage format bytes and nested changes on private drafts. */
#include "style_forms.h"
#include "paragraph_boxes.h"
#include "sections.h"
#include "form_fields.h"
#include "font_lists.h"
#include "memory.h"
#include <string.h>

/* Each nesting level owns its fields and byte buffer on the heap. */
typedef struct {
    BoxField fields[11];
    char labels[11][64];
    Style working;            /* The style as it is in the form, */
    const Backdrop *backdrop;
    uint8_t bytes[255];       /* and its format as Word stores it. */
    size_t length;
    int form, count;          /* Which form, by its STYLE_ number, and how many fields it has. */
    int32_t values[MOST_SECTION_VALUES];
    FormatChange change;
    TabStop stops[MOST_TAB_STOPS];
    const char *tab_choices[MOST_TAB_STOPS + 2]; /* The list of stops that the form Tabs offers, and its texts. */
    char tab_labels[MOST_TAB_STOPS][32], note[97];
    int stop_count, selected; /* How many stops, and the position of the chosen one, or MIXED. */
} StyleDraft;

/* Assign the first unused letter, reserving action buttons before form fields. */
static void style_labels(BoxField *fields, int count, char labels[][64], const char *reserved) {
    unsigned char used[26] = { 0 };
    int field;
    while (*reserved) {
        unsigned letter = (unsigned)small_letter((unsigned char)*reserved++);
        if (letter >= 'a' && letter <= 'z') used[letter - 'a'] = 1;
    }
    for (field = 0; field < count; ++field) {
        const char *source = fields[field].label;
        char *target = labels[field];
        int marked = 0;
        while (*source) {
            unsigned letter = (unsigned)small_letter((unsigned char)*source);
            if (*source == '&') { ++source; continue; }
            if (!marked && letter >= 'a' && letter <= 'z' && !used[letter - 'a']) {
                *target++ = '&'; used[letter - 'a'] = 1; marked = 1;
            }
            *target++ = *source++;
        }
        *target = 0; fields[field].label = labels[field];
    }
}

/* Copy a table entry before any call can invalidate its address. */
static void style_bytes(StyleDraft *draft) {
    int table = draft->form == STYLE_CHARACTERS ? LETTER_FORMATS :
        style_kind(draft->working.code) == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS;
    const uint8_t *bytes = format_bytes(table, table == LETTER_FORMATS ? draft->working.letters : draft->working.layout, &draft->length);
    if (draft->length) memcpy(draft->bytes, bytes, draft->length);
    if (table == SECTION_FORMATS) {
        uint8_t original[SECTION_SIZE];
        memcpy(original, draft->bytes, draft->length < SECTION_SIZE ? draft->length : SECTION_SIZE);
        section_expand(draft->bytes, original, draft->length);
        draft->length = SECTION_SIZE;
    }
}

/* Store accepted bytes only after the table has room for them. */
static const char *store_style_bytes(StyleDraft *draft) {
    int table = draft->form == STYLE_CHARACTERS ? LETTER_FORMATS :
        style_kind(draft->working.code) == STYLE_OF_SECTIONS ? SECTION_FORMATS : PARAGRAPH_FORMATS;
    int number = format_number(table, draft->bytes, table == SECTION_FORMATS ? section_shorten(draft->bytes) : draft->length);
    if (number < 0) return "There isn't enough memory or disk space for this.";
    if (table == LETTER_FORMATS) draft->working.letters = (uint16_t)number;
    else draft->working.layout = (uint16_t)number;
    return NULL;
}

/* Rebuild the single style's tab choices after staging an action. */
static void style_tabs_show(StyleDraft *draft) {
    int stop, field;
    BoxField *fields = draft->fields;
    draft->stop_count = tab_stops(draft->bytes, draft->length, draft->stops);
    strcpy(fields[0].value, "New");
    *fields[1].value = 0;
    strcpy(fields[2].value, tab_kinds[0]);
    strcpy(fields[3].value, tab_leaders[0]);
    strcpy(draft->note, draft->stop_count ? "Set now:" : "No tab stops set yet.");
    draft->tab_choices[0] = "New";
    for (stop = 0; stop < draft->stop_count; ++stop) {
        TabStop *entry = &draft->stops[stop];
        inches_write(draft->tab_labels[stop], entry->place);
        draft->tab_choices[stop + 1] = draft->tab_labels[stop];
        if (strlen(draft->note) + strlen(draft->tab_labels[stop]) + 2 < sizeof draft->note) {
            strcat(draft->note, " "); strcat(draft->note, draft->tab_labels[stop]);
        }
        if (draft->selected == entry->place) {
            strcpy(fields[0].value, draft->tab_labels[stop]);
            strcpy(fields[1].value, fields[0].value);
            choice_value(&fields[2], entry->kind); choice_value(&fields[3], entry->leader);
        }
    }
    draft->tab_choices[draft->stop_count + 1] = NULL;
    fields[0].choices = draft->tab_choices;
    for (field = 0; field < 4; ++field) fields[field].changed = 0;
}

/* Stage a tab action immediately on the private byte buffer. */
static const char *style_tab_button(void *context, BoxField *fields, int button) {
    StyleDraft *draft = context;
    int field, value = 0, result;
    FormatChange *change = &draft->change;
    change->kind = CHANGE_TAB;
    for (field = 0; field < MOST_PROPERTIES; ++field) change->values[field] = MIXED;
    change->values[TAB_ACTION] = button == 0 ? TAB_SET : button == 1 ? TAB_CLEAR : TAB_CLEAR_ALL;
    if (button != 2) {
        if (button == 1 && draft->selected != MIXED) value = draft->selected;
        else if (!measurement_read(fields[1].value, "in", &value) || value <= 0)
            return button == 0 ? "Type a position first, such as 1.5 or 4 cm." : "Choose the tab stop to clear first.";
    }
    change->values[TAB_PLACE] = value;
    change->values[TAB_BEFORE] = draft->selected;
    for (field = 2; button == 0 && field <= 3; ++field)
        if (fields[field].changed && *fields[field].value)
            change->values[field == 2 ? TAB_KIND : TAB_LEADER] = choice_number(fields[field].choices, fields[field].value);
    result = paragraph_change(draft->bytes, draft->length, change);
    if (result < 0) return problem_text(result);
    draft->length = (size_t)result;
    draft->selected = button == 0 ? value : MIXED;
    style_tabs_show(draft);
    return NULL;
}

/* Read a little-endian section number without narrowing it on DOS. */
static int32_t style_number_at(const uint8_t *bytes, int place) {
    return bytes[place] | (int32_t)bytes[place + 1] << 8;
}

/* Replace one documented section number. */
static void style_put_number(uint8_t *bytes, int place, int32_t number) {
    bytes[place] = (uint8_t)number; bytes[place + 1] = (uint8_t)(number >> 8);
}

static const char *const number_places[] = { "None", "Top of page", "Bottom of page", NULL };
static const char *const number_alignments[] = { "Left margin", "Center", "Right margin", "From left edge", NULL };
static const int number_align_codes[] = { 3, 2, 1, 0 };

/* Translate a page numbering field with the reference bounds. */
static int style_number_read(int field, const char *text, int32_t *value) {
    const char *const *choices = field == 0 ? number_places : field == 2 ? number_alignments : number_styles;
    int number, measured;
    if (field == 1 || field == 3) {
        if (!measurement_read(text, "in", &measured) || measured < 0) return 0;
        *value = measured; return 1;
    }
    if (field == 5) {
        if (!strcmp(text, "Continue")) { *value = SECTION_CONTINUES; return 1; }
        return number_read(text, 65534L, value);
    }
    number = choice_number(choices, text);
    if (number == MIXED) return 0;
    *value = field == 2 ? number_align_codes[number] : number; return 1;
}

/* Validate numbers before their section-wide range check. */
static int style_number_allowed(int field, const char *text) {
    int32_t value;
    return style_number_read(field, text, &value);
}

/* Decode the six documented page numbering controls. */
static int32_t style_number_value(const uint8_t *bytes, int field) {
    if (field == 0) return !(bytes[16] & 64) ? 0 : bytes[33] & 4 ? 2 : 1;
    if (field == 1) return bytes[33] & 4 ? style_number_at(bytes, 2) - style_number_at(bytes, 26) : style_number_at(bytes, 26);
    if (field == 2) return bytes[33] >> 3 & 3;
    if (field == 3) return style_number_at(bytes, 28);
    if (field == 4) return bytes[1] >> 3 & 7;
    return style_number_at(bytes, 6);
}

/* Apply a complete numbering patch while preserving every unrelated bit. */
static const char *style_numbers_accept(StyleDraft *draft, BoxField *fields) {
    int field, changed = 0, bottom;
    for (field = 0; field < 6; ++field) {
        draft->values[field] = style_number_value(draft->bytes, field);
        if (fields[field].changed && *fields[field].value) {
            changed = 1; style_number_read(field, fields[field].value, &draft->values[field]);
            if ((field == 1 && draft->values[field] > style_number_at(draft->bytes, 2)) ||
                (field == 3 && draft->values[field] > style_number_at(draft->bytes, 4)))
                return "A page number setting is outside the page or the available range.";
        }
    }
    if (!changed) return store_style_bytes(draft);
    bottom = draft->values[0] ? draft->values[0] == 2 : (draft->bytes[33] & 4) != 0;
    draft->bytes[16] = (uint8_t)((draft->bytes[16] & ~64) | (draft->values[0] ? 64 : 0));
    draft->bytes[33] = (uint8_t)((draft->bytes[33] & ~28) | (bottom ? 4 : 0) | (draft->values[2] << 3));
    style_put_number(draft->bytes, 26, bottom ? style_number_at(draft->bytes, 2) - draft->values[1] : draft->values[1]);
    style_put_number(draft->bytes, 28, draft->values[3]);
    draft->bytes[1] = (uint8_t)((draft->bytes[1] & ~56) | (draft->values[4] << 3));
    style_put_number(draft->bytes, 6, draft->values[5]);
    return store_style_bytes(draft);
}

/* Fill page numbering with the reference alignment order and headings. */
static void style_numbers_fields(StyleDraft *draft) {
    static const char *const labels[] = { "&Show at", "&Distance", "&Align at", "&From left edge", "S&tyle", "Sta&rt at" };
    int field, index;
    draft->count = 6;
    for (field = 0; field < 6; ++field) {
        BoxField *entry = &draft->fields[field];
        int32_t value = style_number_value(draft->bytes, field);
        const char *const *choices = field == 0 ? number_places : field == 2 ? number_alignments : field == 4 ? number_styles : field == 5 ? continues : NULL;
        setup_field(entry, labels[field], field == 0 ? "Position" : field == 4 ? "Numbers" : NULL,
                    field == 1 || field == 3 || field == 5 ? FIELD_TEXT : FIELD_CHOICE, choices, style_number_allowed);
        if (field == 1 || field == 3) section_inches(entry->value, value);
        else if (field == 5) {
            if (value == SECTION_CONTINUES) strcpy(entry->value, "Continue"); else number_write(entry->value, value);
        } else if (field == 2) {
            for (index = 0; index < 4; ++index) if (number_align_codes[index] == value) choice_value(entry, index);
        } else choice_value(entry, (int)value);
    }
}

/* Keep dependent fields consistent without changing the original definition. */
static void style_changed(void *context, BoxField *fields, int field) {
    StyleDraft *draft = context;
    int page;
    if (draft->form == STYLE_BORDERS) border_changed(NULL, fields, field);
    else if (draft->form == STYLE_NUMBERS) {
        if ((field == 0 && !(draft->bytes[16] & 64) && strcmp(fields[0].value, "None") && !fields[2].changed) || field == 3) {
            strcpy(fields[2].value, field == 3 ? "From left edge" : "Center"); fields[2].changed = 1;
        }
    } else if (draft->form == STYLE_SECTION) section_changed(NULL, fields, field);
    else if (draft->form == STYLE_MARGINS) margins_changed(NULL, fields, field);
    else if (draft->form == STYLE_TABS && field == 0) {
        draft->selected = MIXED;
        for (page = 0; page < draft->stop_count; ++page)
            if (!strcmp(fields[0].value, draft->tab_labels[page])) draft->selected = draft->stops[page].place;
        style_tabs_show(draft);
    } else if (draft->form == STYLE_RUNNING && field == 0 && strcmp(fields[0].value, "Body text") &&
               !strcmp(fields[1].value, "Off") && !strcmp(fields[2].value, "Off") && !strcmp(fields[3].value, "Off")) {
        for (page = 1; page <= 3; ++page) { strcpy(fields[page].value, "On"); fields[page].changed = 1; }
    }
}

/* Open nested forms on the outer form's private working definition. */
static const char *style_nested(void *context, BoxField *fields, int button) {
    StyleDraft *draft = context;
    int form;
    (void)fields;
    if (draft->form == STYLE_PARAGRAPH) {
        if (button == 2) {
            static const char *const lines[] = { "Additional paragraph properties", NULL };
            static const char *const buttons[] = { "&Running", "&Position", "Cancel", NULL };
            int choice = ask(draft->backdrop, "Paragraph Style", lines, buttons, 0);
            if (choice < 0 || choice == 2) return NULL;
            form = choice == 0 ? STYLE_RUNNING : STYLE_POSITION;
        } else form = button == 0 ? STYLE_TABS : STYLE_BORDERS;
    } else form = button == 0 ? STYLE_MARGINS : button == 1 ? STYLE_RUNNING_POSITIONS : STYLE_NUMBERS;
    {
        const char *problem = style_form(draft->backdrop, &draft->working, form);
        draft->backdrop->draw(draft->backdrop->context);
        return problem;
    }
}

/* Apply accepted field edits to bytes copied after any nested forms returned. */
static const char *style_accept(void *context, BoxField *fields) {
    static const int border_properties[] = { BORDER_TYPE, BORDER_STYLE, BORDER_COLOR, BORDER_ABOVE, BORDER_BELOW,
                                            BORDER_LEFT, BORDER_RIGHT, BORDER_SHADING, SHADING_COLOR };
    StyleDraft *draft = context;
    int field, value, result;
    const char *problem;
    if (draft->form == STYLE_TABS) {
        if (fields[1].changed || fields[2].changed || fields[3].changed) {
            problem = style_tab_button(draft, fields, 0);
            if (problem) return problem;
        }
        return store_style_bytes(draft);
    }
    style_bytes(draft);
    if (draft->form == STYLE_NUMBERS) return style_numbers_accept(draft, fields);
    for (field = 0; field < MOST_PROPERTIES; ++field) draft->change.values[field] = MIXED;
    for (field = 0; field < MOST_SECTION_VALUES; ++field) draft->values[field] = SECTION_MIXED;
    for (field = 0; field < draft->count; ++field) {
        if (!fields[field].changed || !*fields[field].value) continue;
        if (draft->form == STYLE_PARAGRAPH) paragraph_value(field, fields[field].value, &draft->change.values[field]);
        else if (draft->form == STYLE_BORDERS) {
            if (field == 7) percent_read(fields[field].value, &value);
            else value = choice_number(fields[field].choices, fields[field].value);
            draft->change.values[border_properties[field]] = value;
        } else if (draft->form == STYLE_POSITION) position_read(field, fields[field].value, &draft->change.values[field]);
        else if (draft->form == STYLE_RUNNING)
            draft->change.values[field == 4 ? HEADER_FROM_EDGE : field] = choice_number(fields[field].choices, fields[field].value);
        else if (draft->form == STYLE_SECTION) section_read(field, fields[field].value, &draft->values[field]);
        else if (draft->form == STYLE_MARGINS && field) {
            if (field == 8) draft->values[MARGIN_MIRROR] = !strcmp(fields[field].value, "On");
            else if (measurement_read(fields[field].value, "in", &value)) draft->values[margin_properties[field - 1]] = value;
        }
    }
    if (draft->form == STYLE_SECTION || draft->form == STYLE_MARGINS) {
        result = section_change(draft->bytes, draft->form == STYLE_MARGINS, draft->values);
        if (result < 0) return problem_text(result);
    } else if (draft->form == STYLE_RUNNING_POSITIONS) {
        for (field = 0; field < 2; ++field) if (fields[field].changed && *fields[field].value) {
            unsigned distance;
            measurement_read(fields[field].value, "in", &value);
            if (value > section_setting(draft->bytes, 1, PAGE_HEIGHT)) return "The distance must fit between the top and bottom of the page.";
            distance = (unsigned)(field ? section_setting(draft->bytes, 1, PAGE_HEIGHT) - value : value);
            draft->bytes[field ? 20 : 18] = (uint8_t)distance;
            draft->bytes[field ? 21 : 19] = (uint8_t)(distance >> 8);
        }
    } else {
        draft->change.kind = draft->form == STYLE_PARAGRAPH ? CHANGE_VALUES : draft->form == STYLE_BORDERS ? CHANGE_BORDERS :
                             draft->form == STYLE_POSITION ? CHANGE_POSITION : CHANGE_HEADER;
        result = paragraph_change(draft->bytes, draft->length, &draft->change);
        if (result < 0) return problem_text(result);
        draft->length = (size_t)result;
    }
    return store_style_bytes(draft);
}

/* Character fields retain full-range stepping and the printer's font list. */
static const char *style_characters(const Backdrop *backdrop, Style *style) {
    FormatDraft *draft = memory_resize(NULL, sizeof *draft);
    StyleDraft *bytes = memory_resize(NULL, sizeof *bytes);
    int values[MOST_PROPERTIES], field;
    const char *problem = NULL;
    if (!draft || !bytes) { memory_free(draft); memory_free(bytes); return "There isn't enough memory or disk space for this."; }
    memset(draft, 0, sizeof *draft); memset(bytes, 0, sizeof *bytes);
    bytes->working = *style; bytes->form = STYLE_CHARACTERS; style_bytes(bytes);
    if (bytes->length && (bytes->bytes[0] & 1)) problem = "The definition's character properties cannot be resolved for editing.";
    else {
        for (field = 0; field < LETTER_PROPERTIES; ++field) values[field] = letter_property(bytes->bytes, bytes->length, field);
        character_fields(draft, values, values);
        style_labels(draft->fields, LETTER_PROPERTIES, bytes->labels, "");
        if (box_fields(backdrop, "Style Characters", draft->fields, LETTER_PROPERTIES, "You can type any size, such as 10.5")) {
            for (field = 0; field < MOST_PROPERTIES; ++field) values[field] = MIXED;
            for (field = 0; field < LETTER_PROPERTIES; ++field)
                if (draft->fields[field].changed) character_value(field, draft->fields[field].value, &values[character_properties[field]]);
            bytes->length = properties_change(bytes->bytes, bytes->length, values, 1);
            problem = store_style_bytes(bytes);
            if (!problem) *style = bytes->working;
        }
    }
    memory_free(bytes); memory_free(draft); return problem;
}

/* Prepare paragraph, border, position and running rows from a single record. */
static void paragraph_style_fields(StyleDraft *draft) {
    static const int border_properties[] = { BORDER_TYPE, BORDER_STYLE, BORDER_COLOR, BORDER_ABOVE, BORDER_BELOW, BORDER_LEFT, BORDER_RIGHT, BORDER_SHADING, SHADING_COLOR };
    static const char *const border_labels[] = { "&Border", "&Line style", "L&ine color", "&Above", "B&elow", "Le&ft", "&Right", "A&mount", "&Shading color" };
    static const char *const position_labels[] = { "&Horizontal place", "&Measured from", "&Vertical place", "M&easured from", "&Paragraph width", "&Distance from text" };
    static const char *const running_labels[] = { "&Paragraph", "&First page", "&Odd pages", "&Even pages", "&Align at" };
    static const char *const running_from[] = { "Left margin", "Paper edge", NULL };
    int common[MOST_PROPERTIES], field;
    if (draft->form == STYLE_PARAGRAPH) {
        draft->count = PARAGRAPH_PROPERTIES;
        for (field = 0; field < draft->count; ++field) common[field] = paragraph_property(draft->bytes, draft->length, field);
        paragraph_fields(draft->fields, common);
        return;
    }
    draft->count = draft->form == STYLE_BORDERS ? 9 : draft->form == STYLE_POSITION ? 6 : 5;
    for (field = 0; field < draft->count; ++field) {
        BoxField *entry = &draft->fields[field];
        int value;
        if (draft->form == STYLE_BORDERS) {
            const char *const *choices = field == 0 ? border_shapes : field == 1 ? border_styles : field == 2 || field == 8 ? border_colors : field == 7 ? shading : on_off;
            value = paragraph_extra(draft->bytes, draft->length, CHANGE_BORDERS, border_properties[field]);
            setup_field(entry, border_labels[field], field == 0 ? "Lines" : field == 3 ? "Sides" : field == 7 ? "Shading" : NULL,
                        field >= 3 && field <= 6 ? FIELD_CHECK : field == 7 ? FIELD_TEXT : FIELD_CHOICE, choices, field == 7 ? border_allowed : NULL);
            if (field == 7) percent_write(entry->value, value); else choice_value(entry, value);
        } else if (draft->form == STYLE_POSITION) {
            int named;
            value = paragraph_extra(draft->bytes, draft->length, CHANGE_POSITION, field);
            named = field == 0 ? -80 - value : field == 2 ? -70 - value : field == 4 ? -90 - value : value;
            setup_field(entry, position_labels[field], field == 0 ? "Horizontal" : field == 2 ? "Vertical" : NULL,
                        field == 1 || field == 3 ? FIELD_CHOICE : FIELD_TEXT, position_choices(field), position_valid);
            choice_value(entry, named);
            if (!*entry->value) inches_write(entry->value, value);
        } else {
            value = paragraph_extra(draft->bytes, draft->length, CHANGE_HEADER, field == 4 ? HEADER_FROM_EDGE : field);
            setup_field(entry, running_labels[field], NULL, field > 0 && field < 4 ? FIELD_CHECK : FIELD_CHOICE,
                        field == 0 ? header_kinds : field == 4 ? running_from : on_off, NULL);
            choice_value(entry, value);
        }
    }
}

/* Prepare section and page surfaces with the reference property order. */
static void section_style_fields(StyleDraft *draft) {
    static const char *const labels[] = { "&Start section", "Co&lumns", "S&pace between", "S&tart at", "&Number style", "N&umber lines", "&Restart", "Count &by", "&Distance from text", "Pl&ace notes at" };
    static const char *const margin_labels[] = { "&Paper", "&Width", "&Height", "&Top", "&Bottom", "&Left", "&Right", "&Gutter for binding", "&Mirror margins" };
    int field, paper;
    draft->count = draft->form == STYLE_SECTION ? SECTION_VALUES : draft->form == STYLE_RUNNING_POSITIONS ? 2 : 9;
    if (draft->form == STYLE_RUNNING_POSITIONS) {
        for (field = 0; field < 2; ++field) {
            setup_field(&draft->fields[field], field ? "&Footer from bottom" : "&Header from top", NULL, FIELD_TEXT, NULL, header_allowed);
            section_inches(draft->fields[field].value, header_distance(draft->bytes, field));
        }
    } else if (draft->form == STYLE_SECTION) {
        for (field = 0; field < SECTION_VALUES; ++field) {
            const char *const *choices = section_choices(field);
            int32_t value = section_setting(draft->bytes, 0, field);
            section_field(&draft->fields[field], labels[field], field == 0 ? "Section" : field == 3 ? "Page numbers" : field == 5 ? "Line numbers" : field == 9 ? "Footnotes" : NULL,
                          choices, field == SECTION_LINE_NUMBERS ? FIELD_CHECK : choices && choices[1] ? FIELD_CHOICE : FIELD_TEXT,
                          value, field == SECTION_GAP || field == SECTION_LINE_DISTANCE);
            draft->fields[field].allowed = section_allowed;
            if (field == SECTION_FIRST_PAGE) {
                if (value == SECTION_CONTINUES) strcpy(draft->fields[field].value, "Continue");
                else number_write(draft->fields[field].value, value);
            }
        }
    } else {
        section_field(&draft->fields[0], margin_labels[0], "Page", papers, FIELD_CHOICE, SECTION_MIXED, 0);
        strcpy(draft->fields[0].value, "Custom");
        for (paper = 0; paper < 3; ++paper)
            if (section_setting(draft->bytes, 1, PAGE_WIDTH) == paper_sizes[paper][0] && section_setting(draft->bytes, 1, PAGE_HEIGHT) == paper_sizes[paper][1])
                strcpy(draft->fields[0].value, papers[paper]);
        for (field = 1; field < 9; ++field) {
            section_field(&draft->fields[field], margin_labels[field], field == 3 ? "Margins" : NULL, field == 8 ? on_off : NULL,
                          field == 8 ? FIELD_CHECK : FIELD_TEXT, section_setting(draft->bytes, 1, margin_properties[field - 1]), field != 8);
            if (field != 8) draft->fields[field].allowed = margin_allowed;
        }
    }
}

/* Open a staged definition form and return an explanation on failure. */
const char *style_form(const Backdrop *backdrop, Style *style, int form) {
    static const char *const titles[] = { "Style Characters", "Style Paragraph", "Style Tabs", "Style Borders", "Style Position", "Style Header/Footer", "Format Section", "Format Margins", "Page Numbers", "Style Running Positions" };
    static const char *const paragraph_buttons[] = { "&Tabs", "&Borders", "&More" };
    static const char *const section_buttons[] = { "&Page", "&Running", "Page &numbers" };
    StyleDraft *draft;
    BoxExtras extras = { NULL, 0, NULL, style_changed, style_accept, NULL, 0 };
    const char *problem = NULL, *note = "";
    int accepted;
    if (form == STYLE_CHARACTERS) return style_characters(backdrop, style);
    draft = memory_resize(NULL, sizeof *draft);
    if (!draft) return "There isn't enough memory or disk space for this.";
    memset(draft, 0, sizeof *draft);
    draft->working = *style; draft->form = form; draft->backdrop = backdrop;
    style_bytes(draft);
    if ((draft->length && (draft->bytes[0] & 1)) ||
        (form >= STYLE_SECTION ? style_kind(style->code) != STYLE_OF_SECTIONS : style_kind(style->code) != STYLE_OF_PARAGRAPHS))
        problem = "This style holds something Electric Platen doesn't know yet, so it can't be changed here.";
    else if (form == STYLE_POSITION && paragraph_extra(draft->bytes, draft->length, CHANGE_HEADER, HEADER_KIND))
        problem = "Make the style Body text before positioning it.";
    if (!problem && form >= STYLE_SECTION &&
        (section_setting(draft->bytes, 0, SECTION_START) > 4 || section_setting(draft->bytes, 0, SECTION_PAGE_STYLE) > 4 ||
         section_setting(draft->bytes, 0, SECTION_LINE_RESTART) > 2))
        problem = "This style holds something Electric Platen doesn't know yet, so it can't be changed here.";
    if (problem) { memory_free(draft); return problem; }
    extras.context = draft;
    if (form == STYLE_TABS) {
        draft->count = 4; draft->selected = MIXED;
        if (tab_stops(draft->bytes, draft->length, draft->stops) < 0) { memory_free(draft); return problem_text(PROBLEM_TABS_DAMAGED); }
        setup_field(&draft->fields[0], "&Tab stop", NULL, FIELD_CHOICE, draft->tab_choices, NULL);
        setup_field(&draft->fields[1], "&Position", NULL, FIELD_TEXT, tab_positions, header_allowed);
        setup_field(&draft->fields[2], "L&ine up text", NULL, FIELD_CHOICE, tab_kinds, NULL);
        setup_field(&draft->fields[3], "&Fill the gap with", NULL, FIELD_CHOICE, tab_leaders, NULL);
        style_tabs_show(draft); note = draft->note;
        extras.buttons = tab_buttons; extras.count = 3; extras.button = style_tab_button;
    } else if (form < STYLE_SECTION) paragraph_style_fields(draft);
    else if (form == STYLE_NUMBERS) style_numbers_fields(draft);
    else section_style_fields(draft);
    if (form == STYLE_PARAGRAPH || form == STYLE_SECTION) {
        extras.buttons = form == STYLE_PARAGRAPH ? paragraph_buttons : section_buttons;
        extras.count = 3; extras.button = style_nested;
    }
    if (form == STYLE_PARAGRAPH) note = "Sizes accept inches, cm and pt.";
    if (form == STYLE_POSITION) note = "Type inches, cm or pt. In line: with the text.";
    if (form == STYLE_RUNNING) note = "Distances belong to the section style.";
    if (form == STYLE_NUMBERS) note = "The numbers show in Layout view.";
    if (form == STYLE_RUNNING_POSITIONS) note = "Distances accept inches, cm and pt.";
    style_labels(draft->fields, draft->count, draft->labels, form == STYLE_PARAGRAPH ? "octbm" : form == STYLE_SECTION ? "ocprn" : form == STYLE_TABS ? "ocsla" : "oc");
    accepted = box_form(backdrop, titles[form], draft->fields, draft->count, note, &extras);
    if (accepted) *style = draft->working;
    memory_free(draft);
    return NULL;
}
