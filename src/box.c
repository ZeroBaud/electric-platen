/* A small shared form with a separate draft supplied by its caller. */
#include "box.h"
#include "screen.h"
#include "document.h"
#include <string.h>

typedef struct { int top, left, width, height, columns, per_column; } BoxLayout;

/* Lower an ASCII shortcut without locale-dependent rules. */
static uint32_t lower_key(uint32_t key) {
    return key >= 'A' && key <= 'Z' ? key + 'a' - 'A' : key;
}

/* Fit up to eleven fields in two columns on a standard DOS screen. */
static BoxLayout box_layout(int count) {
    BoxLayout layout;
    int rows, columns;
    screen_size(&rows, &columns);
    layout.columns = count > 6 ? 2 : 1;
    layout.per_column = (count + layout.columns - 1) / layout.columns;
    layout.width = 78;
    layout.height = layout.per_column * 3 + 6;
    layout.top = (rows - layout.height) / 2;
    layout.left = (columns - layout.width) / 2;
    return layout;
}

/* Draw a clipped label, leaving out its shortcut marker. */
static void field_label(int row, int column, const char *text, int room, uint8_t colors) {
    while (*text && room-- > 0) {
        int marked = *text == '&';
        if (marked) ++text;
        if (!*text) break;
        screen_letter(row, column++, (unsigned char)*text++, marked ? COLORS((colors >> 4) == BLUE ? YELLOW : RED, colors >> 4) : colors);
    }
}

/* Locate the value cell of one field. */
static void field_place(BoxLayout layout, int number, int *row, int *column) {
    *row = layout.top + 4 + (number % layout.per_column) * 3;
    *column = layout.left + 2 + (number / layout.per_column) * (layout.width / layout.columns);
}

void frame_draw(int top, int left, int height, int width, uint8_t colors) {
    const int bottom = top + height - 1, right = left + width - 1;
    int row;
    for (row = top; row <= bottom; ++row) {
        screen_fill(row, left, width, row == top || row == bottom ? 0x2500 : ' ', colors);
        screen_letter(row, left, row == top ? 0x250C : row == bottom ? 0x2514 : 0x2502, colors);
        screen_letter(row, right, row == top ? 0x2510 : row == bottom ? 0x2518 : 0x2502, colors);
    }
}

/* Paint the form and place the cursor only in the focused text field. */
static void draw_box(const char *title, BoxField *fields, int count, const char *hint,
                     int focus, size_t caret, int invalid) {
    BoxLayout layout = box_layout(count);
    const int title_width = (int)strlen(title), title_column = layout.left + (layout.width - title_width) / 2;
    int number, button_row = layout.top + layout.height - 3;
    frame_draw(layout.top, layout.left, layout.height, layout.width, COLORS(BLACK, LIGHT_GRAY));
    screen_fill(layout.top, title_column - 1, title_width + 2, ' ', COLORS(BLACK, LIGHT_GRAY));
    screen_write(layout.top, title_column, title, strlen(title), COLORS(BLACK, LIGHT_GRAY));
    screen_cursor(-1, 0);
    for (number = 0; number < count; ++number) {
        int value_row, column, room = layout.width / layout.columns - 4;
        uint8_t colors = number == focus ? COLORS(WHITE, BLUE) : COLORS(BLACK, WHITE);
        field_place(layout, number, &value_row, &column);
        if (fields[number].heading)
            field_label(value_row - 2, column, fields[number].heading, room, COLORS(BLUE, LIGHT_GRAY));
        field_label(value_row - 1, column, fields[number].label, room, COLORS(BLACK, LIGHT_GRAY));
        screen_fill(value_row, column, 25, ' ', colors);
        if (fields[number].kind == FIELD_CHECK) {
            const char *value = fields[number].value;
            const char *mark = !*value ? "   " : !strcmp(value, "On") ? "[X]" : "[ ]";
            screen_write(value_row, column, mark, 3, colors);
        } else {
            screen_write(value_row, column, fields[number].value, strlen(fields[number].value), colors);
            if (fields[number].choices) screen_letter(value_row, column + 24, 0x2193, colors);
            if (number == focus && fields[number].kind == FIELD_TEXT) {
                size_t offset = 0, letters = 0, size;
                while (offset < caret) { letter_at(fields[number].value, caret, offset, &size); offset += size; ++letters; }
                screen_cursor(value_row, column + (int)letters);
            }
        }
    }
    field_label(button_row, layout.left + 24, "[ &OK ]", 8,
                focus == count ? COLORS(WHITE, BLUE) : COLORS(BLACK, LIGHT_GRAY));
    field_label(button_row, layout.left + 42, "[ &Cancel ]", 12,
                focus == count + 1 ? COLORS(WHITE, BLUE) : COLORS(BLACK, LIGHT_GRAY));
    if (invalid) hint = "Check this value, or clear it to leave it unchanged.";
    if (hint) screen_write(button_row + 1, layout.left + 2, hint,
                           strlen(hint) < 74 ? strlen(hint) : 74, COLORS(BLACK, LIGHT_GRAY));
    screen_show();
}

/* Choose the next named value, including when the original value was mixed. */
static void cycle_field(BoxField *field, int direction) {
    int count = 0, chosen = -1;
    if (field->kind == FIELD_CHECK) {
        strcpy(field->value, !strcmp(field->value, "On") ? "Off" : "On");
    } else {
        if (!field->choices) return;
        while (field->choices[count]) {
            if (!strcmp(field->value, field->choices[count])) chosen = count;
            ++count;
        }
        if (!count) return;
        if (chosen < 0) chosen = direction > 0 ? 0 : count - 1;
        else chosen = (chosen + direction + count) % count;
        strncpy(field->value, field->choices[chosen], sizeof field->value - 1);
        field->value[sizeof field->value - 1] = 0;
    }
    field->changed = 1;
}

/* Step to the preceding UTF-8 boundary in a text field. */
static size_t previous_place(const char *text, size_t place) {
    if (place) --place;
    while (place && ((unsigned char)text[place] & 0xc0) == 0x80) --place;
    return place;
}

/* Edit the small text buffer without cutting a UTF-8 letter in half. */
static void text_key(BoxField *field, uint32_t key, size_t *caret, int *replace) {
    size_t length = strlen(field->value), size = 0, end = *caret;
    char added[4];
    if (key == KEY_HOME) { *caret = 0; *replace = 0; return; }
    if (key == KEY_END) { *caret = length; *replace = 0; return; }
    if (key == KEY_LEFT) { *caret = previous_place(field->value, *caret); *replace = 0; return; }
    if (key == KEY_RIGHT) {
        if (*caret < length) { letter_at(field->value, length, *caret, &size); *caret += size; }
        *replace = 0; return;
    }
    if (key != 8 && key != 127 && key != KEY_DELETE && !(key >= 32 && key < 0x110000)) return;
    if (*replace) { field->value[0] = 0; length = end = *caret = 0; *replace = 0; }
    if (key == 8 || key == 127) *caret = previous_place(field->value, *caret);
    else if (key == KEY_DELETE) {
        if (end < length) { letter_at(field->value, length, end, &size); end += size; }
    } else size = put_letter(added, key);
    if (key == 8 || key == 127 || key == KEY_DELETE) size = 0;
    if (length - (end - *caret) + size >= sizeof field->value) return;
    memmove(field->value + *caret + size, field->value + end, length - end + 1);
    if (size) memcpy(field->value + *caret, added, size);
    *caret += size;
    field->changed = 1;
}

/* Keep invalid changed values open at their field; empty values mean no request. */
static int invalid_field(BoxField *fields, int count) {
    int number;
    for (number = 0; number < count; ++number)
        if (fields[number].changed && *fields[number].value && fields[number].allowed &&
            !fields[number].allowed(number, fields[number].value)) return number;
    return -1;
}

/* Run a form until acceptance or cancellation, retaining mixed untouched fields. */
int box_fields(const char *title, BoxField *fields, int field_count, const char *hint) {
    int focus = 0, replace = 1, invalid = 0, number;
    size_t caret;
    if (field_count < 1 || field_count > 11) return 0;
    for (number = 0; number < field_count; ++number) fields[number].changed = 0;
    caret = strlen(fields[0].value);
    for (;;) {
        uint32_t key;
        int next = focus;
        draw_box(title, fields, field_count, hint, focus, caret, invalid);
        key = screen_key();
        if (key == 27 || key == KEY_ALT + 'c') return 0;
        if (key == KEY_RESIZED) {
            int rows, columns, row;
            screen_size(&rows, &columns);
            for (row = 0; row < rows; ++row)
                screen_fill(row, 0, columns, ' ', COLORS(LIGHT_GRAY, BLUE));
            continue;
        }
        if (key != 13 && key != KEY_ALT + 'o') invalid = 0;
        if (key == 13 || key == KEY_ALT + 'o') {
            if (key == 13 && focus == field_count + 1) return 0;
            next = invalid_field(fields, field_count);
            if (next < 0) return 1;
            invalid = 1;
        } else if (key == 9 || key == KEY_SHIFT + 9) {
            next = (focus + (key == 9 ? 1 : field_count + 1)) % (field_count + 2);
        } else if (key >= KEY_ALT && key < KEY_ALT + 128) {
            for (number = 0; number < field_count; ++number) {
                const char *mark = strchr(fields[number].label, '&');
                if (mark && lower_key((unsigned char)mark[1]) == lower_key(key - KEY_ALT)) { next = number; break; }
            }
        } else if (focus < field_count) {
            BoxField *field = &fields[focus];
            if ((key == KEY_UP || key == KEY_DOWN) && field->choices)
                cycle_field(field, key == KEY_UP ? -1 : 1);
            else if (field->kind == FIELD_CHECK && (key == ' ' || key == KEY_LEFT || key == KEY_RIGHT))
                cycle_field(field, 1);
            else if (field->kind == FIELD_CHOICE && (key == ' ' || key == KEY_LEFT || key == KEY_RIGHT))
                cycle_field(field, key == KEY_LEFT ? -1 : 1);
            else if (field->kind == FIELD_TEXT) text_key(field, key, &caret, &replace);
            if (field->choices && (key == KEY_UP || key == KEY_DOWN)) { caret = strlen(field->value); replace = 1; }
        } else if (key == KEY_LEFT || key == KEY_RIGHT) next = focus == field_count ? field_count + 1 : field_count;
        if (next != focus || invalid) {
            focus = next;
            caret = focus < field_count ? strlen(fields[focus].value) : 0;
            replace = 1;
        }
    }
}
