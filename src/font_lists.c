/* The lists of fonts and sizes, and the box Printer Setup. */
#include "font_lists.h"
#include "box.h"
#include "drop_list.h"
#include "memory.h"
#include "settings.h"
#include <string.h>

void append_number(char *text, int number) {
    char digits[6];
    int count = 0;
    text += strlen(text);
    if (number < 0) { *text++ = '-'; number = -number; }
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
}

void font_label(char *text, int number) {
    const char *name = printer_font_name(number);
    strcpy(text, name ? name : "Unknown font ");
    if (!name) append_number(text, number);
}

int font_value(const char *text, int *number) {
    const char *name;
    int place;
    for (place = 0; place < printer_font_count(); ++place) {
        *number = printer_font(place, &name);
        if (!strcmp(text, name)) return 1;
    }
    if (strncmp(text, "Unknown font ", 13)) return 0;
    for (*number = 0, text += 13; *text >= '0' && *text <= '9'; ++text) *number = *number * 10 + *text - '0';
    return !*text;
}

int font_size_value(const char *text, int *half_points) {
    int whole = 0, digits = 0, half = 0;
    while (*text >= '0' && *text <= '9') {
        if (++digits > 3) return 0;
        whole = whole * 10 + *text++ - '0';
    }
    if (*text == '.') {
        ++text;
        if (*text == '5') { half = 1; ++text; }
        else if (*text == '0') ++text;
        else if (*text || !digits) return 0;
    } else if (!digits) return 0;
    /* Listed labels have a unit; typed list input contains only digits and a dot. */
    if (!strcmp(text, " pt")) text += 3;
    *half_points = whole * 2 + half;
    return !*text && letter_property_allowed(SIZE_HALF_POINTS, *half_points);
}

/* Adds one size, in half points, to the list. */
static void add_size(FontLists *lists, int *count, int size) {
    points_write(lists->size_texts[*count], size * 10);
    lists->sizes[*count] = lists->size_texts[*count];
    ++*count;
}

void font_lists_fill(FontLists *lists, int font, int size) {
    static const int usual_sizes[] = {16, 18, 20, 22, 24, 28, 32, 36, 40, 48, 56, 72, 96, 144};
    int number, count = 0, is_known = 0;
    for (number = 0; number < 14; ++number) {
        if (size < usual_sizes[number] && (!number || size > usual_sizes[number - 1])) add_size(lists, &count, size);
        add_size(lists, &count, usual_sizes[number]);
    }
    if (size > usual_sizes[13]) add_size(lists, &count, size);
    lists->sizes[count] = NULL;
    for (number = 0; number < printer_font_count(); ++number)
        if (printer_font(number, &lists->fonts[number]) == font) is_known = 1;
    /* Text in a font this printer hasn't got keeps it unless another is chosen. */
    if (!is_known) {
        font_label(lists->unknown, font);
        lists->fonts[number++] = lists->unknown;
    }
    lists->fonts[number] = NULL;
}

/* Says whether a typed size can be used. */
static int size_allowed(int field, const char *text) {
    int size;
    (void)field;
    return font_size_value(text, &size);
}

int font_list_run(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int property, int row, int font_width) {
    FontLists *lists = memory_resize(NULL, sizeof *lists);
    const int is_font = property == FONT_NUMBER;
    const char *const *entries;
    char text[FONT_LABEL_ROOM];
    int values[MOST_PROPERTIES], present, number, chosen = 0, result = EDIT_NOTHING;
    if (!lists) return EDIT_NO_ROOM;
    edit_letter_values(editor, from, from < to ? from + 1 : from, values);
    present = values[property];
    font_lists_fill(lists, values[FONT_NUMBER], values[SIZE_HALF_POINTS]);
    entries = is_font ? lists->fonts : lists->sizes;
    for (number = 0; entries[number]; ++number)
        if ((is_font ? font_value(entries[number], &chosen) : font_size_value(entries[number], &chosen)) && chosen == present) break;
    if (drop_list(row, is_font ? 8 : 18 + font_width, is_font ? font_width + 1 : 11, entries, number, text, 0, is_font ? NULL : size_allowed) == 1 &&
        (is_font ? font_value(text, &chosen) : font_size_value(text, &chosen)) && (chosen != present || from < to)) {
        for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
        values[property] = chosen;
        result = edit_format_letters(editor, cursor, from, to, values);
    }
    memory_free(lists);
    backdrop->draw(backdrop->context);
    return result;
}

/* Shows what is wrong with the descriptions. */
static void show_problem(const Backdrop *backdrop, const char *problem) {
    static const char *const buttons[] = {"OK", NULL};
    const char *lines[2];
    lines[0] = problem;
    lines[1] = NULL;
    ask(backdrop, "Printer Setup", lines, buttons, 0);
}

int printer_box(const Backdrop *backdrop, const char **message) {
    static char chosen_message[16 + PRINTER_NAME_ROOM];
    PrinterList list;
    const char *problem = printer_list(&list), **choices = NULL;
    BoxField *field = memory_resize(NULL, sizeof *field);
    int number, is_chosen = 0;
    *message = NULL;
    if (!problem) choices = memory_resize(NULL, (size_t)(list.count + 1) * sizeof *choices);
    if (!field || (!problem && !choices)) problem = "There isn't enough memory for this.";
    if (!problem) {
        memset(field, 0, sizeof *field);
        for (number = 0; number < list.count; ++number) choices[number] = list.names[number];
        choices[number] = NULL;
        field->label = "&Printer";
        field->kind = FIELD_CHOICE;
        field->choices = choices;
        strcpy(field->value, choices[0]);
        for (number = 0; number < list.count; ++number) if (!strcmp(choices[number], printer_name())) strcpy(field->value, printer_name());
        is_chosen = box_choices(backdrop, "Printer Setup", field, 1);
        for (number = 0; is_chosen && strcmp(choices[number], field->value); ++number) {}
        if (is_chosen) problem = printer_choose(list.files[number]);
    }
    if (problem) show_problem(backdrop, problem);
    else if (is_chosen) {
        strcpy(chosen_message, "Printer fonts: ");
        strcat(chosen_message, printer_name());
        *message = settings_write("printer", printer_name()) ? chosen_message : "Cannot save preferences.";
    }
    memory_free((void *)choices);
    memory_free(field);
    printer_list_free(&list);
    return is_chosen && !problem;
}
