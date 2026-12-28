/* What the Format boxes and the style forms have in common. It stays in memory on DOS, because box.c calls it while
   either group is loaded. */
#include "form_fields.h"
#include "paragraph_extras.h"
#include <string.h>

static const char *const baseline_options[] = { "Normal", "Superscript (+3 pt)", "Subscript (-3 pt)", NULL };
static const char *const alignment_choices[] = { "Left", "Center", "Right", "Justified", NULL };

static const char *const indent_choices[] = { "0\"", "0.25\"", "0.5\"", "1\"", NULL };

static const char *const first_choices[] = { "0\"", "0.25\"", "0.5\"", "-0.25\"", "-0.5\"", NULL };

static const char *const spacing_choices[] = { "Single", "1.5 lines", "Double", "Auto", NULL };

static const char *const space_choices[] = { "0 pt", "6 pt", "12 pt", "24 pt", NULL };

const int character_properties[] = {
    BOLD, ITALIC, UNDERLINE, DOUBLE_UNDERLINE, STRIKE, SMALL_CAPITALS,
    CAPITALS, HIDDEN, RAISED_HALF_POINTS, FONT_NUMBER, SIZE_HALF_POINTS
};

const char *const on_off[] = { "Off", "On", NULL };

const char *const border_shapes[] = { "None", "Box", "Some sides", NULL };

const char *const border_styles[] = { "Single", "Bold", "Double", "Thick", NULL };

const char *const border_colors[] = { "Black", "Red", "Green", "Blue", "Violet", "Magenta", "Yellow", "White", NULL };

const char *const shading[] = { "0%", "10%", "25%", "50%", "75%", "100%", NULL };

static const char *const horizontal[] = { "Left", "Center", "Right", "Inside", "Outside", NULL };

static const char *const horizontal_from[] = { "Column", "Margins", "Page", NULL };

static const char *const vertical[] = { "In line", "Top", "Center", "Bottom", NULL };

static const char *const vertical_from[] = { "Margins", "Page", NULL };

static const char *const widths[] = { "One column", "Two columns", "Between margins", "Picture width", NULL };

const char *const header_kinds[] = { "Body text", "Header", "Footer", NULL };

const char *const tab_kinds[] = { "Left", "Center", "Right", "Decimal point", NULL };

const char *const tab_leaders[] = { "Nothing", "Dots ...", "Dashes ---", "Line ___", NULL };

const char *const tab_positions[] = { "0.5\"", "1\"", "1.5\"", "2\"", NULL };

const char *const tab_buttons[] = { "&Set", "C&lear", "Clear &all" };

const char *const starts[] = { "Same page", "New column", "New page", "Odd page", "Even page", NULL };

const char *const continues[] = { "Continue", NULL };

const char *const number_styles[] = { "1, 2, 3", "I, II, III", "i, ii, iii", "A, B, C", "a, b, c", NULL };

static const char *const restarts[] = { "Each page", "Each section", "Continue", NULL };

static const char *const note_places[] = { "Foot of page", "End of section", NULL };

const char *const papers[] = { "Letter", "Legal", "A4", "Custom", NULL };

const int paper_sizes[3][2] = { { 12240, 15840 }, { 12240, 20160 }, { 11906, 16838 } };

const int margin_properties[] = { PAGE_WIDTH, PAGE_HEIGHT, MARGIN_TOP, MARGIN_BOTTOM, MARGIN_LEFT, MARGIN_RIGHT, MARGIN_GUTTER, MARGIN_MIRROR };

/* Translate a Character choice back to its stored property. */
int character_value(int field, const char *text, int *value) {
    int property = character_properties[field], choice;
    if (property == SIZE_HALF_POINTS) return font_size_value(text, value);
    if (property == FONT_NUMBER) {
        if (!font_value(text, value)) return 0;
    } else if (property == RAISED_HALF_POINTS) {
        for (choice = 0; baseline_options[choice]; ++choice)
            if (!strcmp(text, baseline_options[choice])) {
                *value = choice == 0 ? 0 : choice == 1 ? 6 : -6;
                return 1;
            }
        if (!strncmp(text, "Custom ", 7)) {
            int sign = 1;
            text += 7;
            if (*text == '-') { sign = -1; ++text; }
            *value = 0;
            while (*text >= '0' && *text <= '9') *value = *value * 10 + *text++ - '0';
            *value *= sign;
            if (strcmp(text, " half points")) return 0;
        } else return 0;
    } else *value = !strcmp(text, "On");
    return letter_property_allowed(property, *value);
}

/* Validate typed Character list sizes. */
static int character_allowed(int field, const char *text) {
    int value;
    return character_value(field, text, &value);
}

/* Left and Right visit every half point, including values outside the usual list. */
static void step_size(char *text, int direction) {
    int value;
    if (!font_size_value(text, &value)) value = direction > 0 ? 0 : 256;
    value += direction;
    if (value < 1) value = 255;
    if (value > 255) value = 1;
    points_write(text, value * 10);
}

/* Translate a paragraph field using the measurement interface's usual units. */
int paragraph_value(int field, const char *text, int *value) {
    int choice;
    if (field == ALIGNMENT) {
        for (choice = 0; alignment_choices[choice]; ++choice)
            if (!strcmp(text, alignment_choices[choice])) { *value = choice; return 1; }
        return 0;
    }
    if (field == KEEP_TOGETHER || field == KEEP_WITH_NEXT) *value = !strcmp(text, "On");
    else if (field == LINE_SPACING && !strcmp(text, "Auto")) *value = SPACING_AUTO;
    else if (field == LINE_SPACING && !strcmp(text, "Single")) *value = ONE_LINE;
    else if (field == LINE_SPACING && !strcmp(text, "Double")) *value = 2 * ONE_LINE;
    else if (!measurement_read(text, field >= INDENT_LEFT && field <= INDENT_FIRST ? "in" :
                                field == LINE_SPACING ? "li" : "pt", value)) return 0;
    return paragraph_property_allowed(field, *value);
}

/* Validate typed paragraph measurements and named spacings. */
static int paragraph_allowed(int field, const char *text) {
    int value;
    return paragraph_value(field, text, &value);
}

/* Set up one caller-owned field with an empty mixed value. */
void setup_field(BoxField *field, const char *label, const char *heading, int kind,
                        const char *const *choices, int (*allowed)(int, const char *)) {
    memset(field, 0, sizeof *field);
    field->label = label;
    field->heading = heading;
    field->kind = kind;
    field->choices = choices;
    field->drops_list = choices != NULL;
    field->allowed = allowed;
}

/* Preserve a nonstandard baseline as one extra named position. */
static void baseline_choices(FormatDraft *draft, int baseline) {
    int number;
    for (number = 0; number < 3; ++number) draft->positions[number] = baseline_options[number];
    draft->positions[3] = NULL;
    if (baseline != 0 && baseline != 6 && baseline != -6) {
        strcpy(draft->baseline, "Custom ");
        append_number(draft->baseline, baseline);
        strcat(draft->baseline, " half points");
        draft->positions[3] = draft->baseline;
        draft->positions[4] = NULL;
    }
}

/* Prepare Character rows in precisely the reference order, with its assigned shortcuts. */
void character_fields(FormatDraft *draft, const int *common, const int *first) {
    static const char *const labels[] = {
        "&Bold", "&Italic", "&Underline", "&Double underline", "&Strikethrough", "S&mall capitals",
        "&All capitals", "&Hidden", "&Position", "&Font", "Si&ze"
    };
    int field;
    font_lists_fill(&draft->lists, first[FONT_NUMBER], first[SIZE_HALF_POINTS]);
    baseline_choices(draft, first[RAISED_HALF_POINTS]);
    for (field = 0; field < LETTER_PROPERTIES; ++field) {
        BoxField *entry = &draft->fields[field];
        int property = character_properties[field], value = common[property];
        setup_field(entry, labels[field], field == 0 ? "Style" : field == 8 ? "Font" : NULL,
                    field < 8 ? FIELD_CHECK : field == 10 ? FIELD_TEXT : FIELD_CHOICE,
                    field == 8 ? draft->positions : field == 9 ? draft->lists.fonts : field == 10 ? draft->lists.sizes : NULL,
                    field == 10 ? character_allowed : NULL);
        if (field >= 8) entry->width = 25; /* "Superscript (+3 pt)" and long font names need more than usual. */
        if (field == 5 || field == 6) entry->exclusive_group = 1;
        if (field == 10) entry->step = step_size;
        if (value == MIXED) continue;
        if (field < 8) strcpy(entry->value, value ? "On" : "Off");
        else if (field == 8) strcpy(entry->value, value == 0 ? draft->positions[0] :
                                  value == 6 ? draft->positions[1] : value == -6 ? draft->positions[2] : draft->baseline);
        else if (field == 9) font_label(entry->value, value);
        else points_write(entry->value, value * 10);
    }
}

/* Fill the paragraph form with the same measurements and keeps as the earlier editor. */
void paragraph_fields(BoxField *fields, const int *common) {
    static const char *const labels[] = {
        "&Alignment", "&Left", "&Right", "&First line", "&Between lines", "B&efore the paragraph",
        "Af&ter the paragraph", "&Keep its lines on one page", "Kee&p on the page of the next paragraph"
    };
    int field;
    for (field = 0; field < PARAGRAPH_PROPERTIES; ++field) {
        int value = common[field];
        const char *heading = field == INDENT_LEFT ? "Indents" : field == LINE_SPACING ? "Spacing" :
                              field == KEEP_TOGETHER ? "Page breaks" : NULL;
        const char *const *choices = field == ALIGNMENT ? alignment_choices : field == INDENT_FIRST ? first_choices :
                                    field <= INDENT_RIGHT ? indent_choices : field == LINE_SPACING ? spacing_choices :
                                    field <= SPACE_AFTER ? space_choices : NULL;
        setup_field(&fields[field], labels[field], heading,
                    field == ALIGNMENT ? FIELD_CHOICE : field >= KEEP_TOGETHER ? FIELD_CHECK : FIELD_TEXT,
                    choices, field > ALIGNMENT && field < KEEP_TOGETHER ? paragraph_allowed : NULL);
        if (value == MIXED) continue;
        if (field == ALIGNMENT) strcpy(fields[field].value, alignment_choices[value]);
        else if (field >= KEEP_TOGETHER) strcpy(fields[field].value, value ? "On" : "Off");
        else if (field <= INDENT_FIRST) inches_write(fields[field].value, value);
        else if (field == LINE_SPACING && value == SPACING_AUTO) strcpy(fields[field].value, "Auto");
        else if (field == LINE_SPACING && value == ONE_LINE) strcpy(fields[field].value, "Single");
        else if (field == LINE_SPACING && value == ONE_LINE * 3 / 2) strcpy(fields[field].value, "1.5 lines");
        else if (field == LINE_SPACING && value == ONE_LINE * 2) strcpy(fields[field].value, "Double");
        else points_write(fields[field].value, value);
    }
}

/* Find a choice without treating a mixed blank as its first entry. */
int choice_number(const char *const *choices, const char *text) {
    int number;
    if (choices) for (number = 0; choices[number]; ++number)
        if (!strcmp(choices[number], text)) return number;
    return MIXED;
}

/* Fill a choice only when its stored number names an offered entry. */
void choice_value(BoxField *field, int value) {
    int number;
    if (value == MIXED || !field->choices) return;
    for (number = 0; field->choices[number]; ++number)
        if (number == value) { strcpy(field->value, field->choices[number]); return; }
}

/* Read an integer percentage, allowing its trailing percent sign. */
int percent_read(const char *text, int *value) {
    int digits = 0, number = 0;
    while (*text >= '0' && *text <= '9') {
        if (++digits > 3) return 0;
        number = number * 10 + *text++ - '0';
    }
    if (*text == '%') ++text;
    if (!digits || *text || number > 100) return 0;
    *value = number;
    return 1;
}

/* Write the compact integer percentage used by Borders. */
void percent_write(char *text, int value) {
    if (value == 100) { strcpy(text, "100%"); return; }
    if (value >= 10) *text++ = (char)('0' + value / 10);
    *text++ = (char)('0' + value % 10);
    strcpy(text, "%");
}

/* Validate the only typed field in Borders. */
int border_allowed(int field, const char *text) {
    int value;
    (void)field;
    return percent_read(text, &value);
}

/* Keep the border shape and its four sides consistent in the draft. */
void border_changed(void *context, BoxField *fields, int number) {
    int side, fixed = !strcmp(fields[0].value, "None") || !strcmp(fields[0].value, "Box");
    (void)context;
    if (number == 0 && fixed) {
        for (side = 3; side <= 6; ++side) {
            strcpy(fields[side].value, !strcmp(fields[0].value, "Box") ? "On" : "Off");
            fields[side].changed = 0;
        }
    } else if (number >= 3 && number <= 6 && !*fields[number].value) {
        /* A side is mixed again. Without another change, so is the shape. */
        for (side = 3; side <= 6 && !fields[side].changed; ++side) {}
        if (side <= 6) return;
        if (fields[0].was_mixed) *fields[0].value = 0;
        fields[0].changed = 0;
    } else if (number >= 3 && number <= 6) {
        strcpy(fields[0].value, "Some sides");
        fields[0].changed = 1;
        if (fixed) for (side = 3; side <= 6; ++side) fields[side].changed = *fields[side].value != 0;
    }
}

/* Return the documented choices for each positioned paragraph property. */
const char *const *position_choices(int field) {
    switch (field) {
    case POSITION_ACROSS: return horizontal;
    case POSITION_ACROSS_FROM: return horizontal_from;
    case POSITION_DOWN: return vertical;
    case POSITION_DOWN_FROM: return vertical_from;
    case POSITION_WIDTH: return widths;
    default: return NULL;
    }
}

/* Translate a named position or a nonnegative measured distance. */
int position_read(int field, const char *text, int *value) {
    int number = choice_number(position_choices(field), text);
    if (number != MIXED) {
        *value = field == POSITION_ACROSS ? -80 - number : field == POSITION_DOWN ? -70 - number :
                 field == POSITION_WIDTH ? -90 - number : number;
        return 1;
    }
    return field != POSITION_ACROSS_FROM && field != POSITION_DOWN_FROM &&
           measurement_read(text, "in", value) && position_allowed(field, *value);
}

/* Validate typed positions with the same parser used when applying them. */
int position_valid(int field, const char *text) {
    int value;
    return position_read(field, text, &value);
}

/* Validate a typed header distance in twips without allowing negative distances. */
int header_allowed(int field, const char *text) {
    int value;
    (void)field;
    return measurement_read(text, "in", &value) && value >= 0;
}

/* Write a nonnegative 32-bit integer without depending on a DOS int's width. */
char *number_write(char *text, int32_t number) {
    char digits[10];
    int count = 0;
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
    return text;
}

/* Display every twip of a stored unsigned section measurement, even above 22 inches. */
void section_inches(char *text, int32_t twips) {
    int32_t scaled = (twips * 10000L + 720) / 1440, rest = scaled % 10000, scale = 10000;
    text = number_write(text, scaled / 10000);
    if (rest) *text++ = '.';
    while (rest) {
        scale /= 10;
        *text++ = (char)('0' + rest / scale);
        rest %= scale;
    }
    strcpy(text, "\"");
}

/* Read bounded decimal numbers before multiplying, avoiding 16-bit overflow. */
int number_read(const char *text, int32_t largest, int32_t *value) {
    int32_t number = 0;
    if (!*text) return 0;
    while (*text >= '0' && *text <= '9') {
        int digit = *text++ - '0';
        if (number > (largest - digit) / 10) return 0;
        number = number * 10 + digit;
        if (number > largest) return 0;
    }
    if (*text) return 0;
    *value = number;
    return 1;
}

/* Return the choices in section property order. */
const char *const *section_choices(int field) {
    switch (field) {
    case SECTION_START: return starts;
    case SECTION_FIRST_PAGE: return continues;
    case SECTION_PAGE_STYLE: return number_styles;
    case SECTION_LINE_NUMBERS: return on_off;
    case SECTION_LINE_RESTART: return restarts;
    case SECTION_END_NOTES: return note_places;
    default: return NULL;
    }
}

/* Translate measurements, choices and numbering without narrowing a stored section value. */
int section_read(int field, const char *text, int32_t *value) {
    const char *const *choices = section_choices(field);
    int number, measurement;
    if (field == SECTION_GAP || field == SECTION_LINE_DISTANCE) {
        if (!measurement_read(text, "in", &measurement) || measurement < 0) return 0;
        *value = measurement;
        return 1;
    }
    if (field == SECTION_FIRST_PAGE && !strcmp(text, "Continue")) { *value = SECTION_CONTINUES; return 1; }
    if (choices && choices[1]) {
        for (number = 0; choices[number]; ++number)
            if (!strcmp(text, choices[number])) { *value = number; return 1; }
        return 0;
    }
    return number_read(text, field == SECTION_COLUMNS ? 16 : field == SECTION_LINE_INTERVAL ? 255 : 65534L, value) &&
           *value >= (field == SECTION_COLUMNS ? 1 : 0);
}

/* Validate exactly the values later put into the section patch. */
int section_allowed(int field, const char *text) {
    int32_t value;
    return section_read(field, text, &value);
}

/* Validate typed margins with the common 22-inch measurement limit. */
int margin_allowed(int field, const char *text) {
    int value;
    (void)field;
    return measurement_read(text, "in", &value) && value >= 0;
}

/* Suggest useful spacing when columns or line numbers are switched on. */
void section_changed(void *context, BoxField *fields, int field) {
    int32_t columns;
    int gap;
    (void)context;
    if (field == SECTION_COLUMNS && number_read(fields[field].value, 16, &columns) && columns > 1 &&
        measurement_read(fields[SECTION_GAP].value, "in", &gap) && gap == 0) {
        strcpy(fields[SECTION_GAP].value, "0.5\"");
        fields[SECTION_GAP].changed = 1;
    }
    if (field == SECTION_LINE_NUMBERS && !strcmp(fields[field].value, "On") && !strcmp(fields[SECTION_LINE_INTERVAL].value, "0")) {
        strcpy(fields[SECTION_LINE_INTERVAL].value, "1");
        fields[SECTION_LINE_INTERVAL].changed = 1;
    }
}

/* Selecting paper fills its dimensions; typing a dimension selects Custom. */
void margins_changed(void *context, BoxField *fields, int field) {
    int paper;
    (void)context;
    if (field == 0) {
        for (paper = 0; paper < 3; ++paper)
            if (!strcmp(fields[0].value, papers[paper])) {
                section_inches(fields[1].value, paper_sizes[paper][0]);
                section_inches(fields[2].value, paper_sizes[paper][1]);
                fields[1].changed = fields[2].changed = 1;
                return;
            }
    } else if (field == 1 || field == 2) strcpy(fields[0].value, "Custom");
}

/* Set common field surfaces and display a stored choice or unsigned measurement. */
void section_field(BoxField *field, const char *label, const char *heading,
                          const char *const *choices, int kind, int32_t value, int measurement) {
    int number;
    field->label = label;
    field->heading = heading;
    field->choices = choices;
    field->kind = kind;
    field->drops_list = choices != NULL;
    if (value == SECTION_MIXED) return;
    if (measurement) section_inches(field->value, value);
    else if (choices) {
        for (number = 0; choices[number]; ++number)
            if (value == number) { strcpy(field->value, choices[number]); return; }
    } else number_write(field->value, value);
}
