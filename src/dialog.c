/* The look of all boxes and their common keys, as in the C++ version. */
#include "dialog.h"
#include "utf8.h"
#include "properties.h"

#include <string.h>

enum { LEFT_EDGE = 0x258F, RIGHT_EDGE = 0x2595, LOWER_EDGE = 0x2581, UPPER_EDGE = 0x2594, LOWER_HALF = 0x2584, UPPER_HALF = 0x2580,
       UP_ARROW = 0x2191, DOWN_ARROW = 0x2193, BUTTON_EXTRA = 4, BUTTON_GAP = 2 };

uint32_t small_letter(uint32_t key) { return key >= 'A' && key <= 'Z' ? key + ('a' - 'A') : key; }

uint32_t label_letter(const char *label) {
    const char *mark = strchr(label, '&');
    return mark ? small_letter((unsigned char)mark[1]) : 0;
}

int label_width(const char *label) { return (int)strlen(label) - (strchr(label, '&') != NULL); }

int text_columns(const char *text) {
    int count = 0;
    for (; *text; ++text) if (((unsigned char)*text & 0xC0) != 0x80) ++count;
    return count;
}

/* Draws a label with its letter marked, and with more looks, such as bold. */
static int label_draw_with(int row, int column, const char *label, int use, unsigned looks) {
    const Colors colors = (Colors)(color_for(use) | looks << LOOK_SHIFT);
    const Colors letter = (Colors)(color_for(use == COLOR_BOX_CHOSEN ? COLOR_BOX_CHOSEN_LETTER : COLOR_BOX_LETTER) | (looks | LOOK_UNDERLINE) << LOOK_SHIFT);
    const int first = column;
    for (; *label; ++label) {
        const int is_marked = *label == '&' && label[1];
        if (is_marked) ++label;
        screen_letter(row, column++, (unsigned char)*label, is_marked ? letter : colors);
    }
    return column - first;
}

int label_draw(int row, int column, const char *label, int use) {
    return label_draw_with(row, column, label, use, 0);
}

void clipped_draw(int row, int column, const char *text, int room, int keep_end, Colors colors) {
    const int columns = text_columns(text);
    const size_t length = strlen(text);
    size_t place = 0, size;
    int number = 0, skipped = 0;
    if (room < 4) return;
    if (columns > room && keep_end) {
        screen_write(row, column, "...", 3, colors);
        column += 3;
        skipped = columns - room + 3;
        room -= 3;
    } else if (columns > room) {
        room -= 3;
        screen_write(row, column + room, "...", 3, colors);
    }
    for (; place < length && number < skipped + room; place += size, ++number) {
        const uint32_t letter = letter_at(text, length, place, &size);
        if (number >= skipped) screen_letter(row, column++, letter, colors);
    }
}

void hint_draw(const char *text) {
    int rows, columns;
    screen_size(&rows, &columns);
    screen_fill(rows - 1, 0, columns, ' ', color_for(COLOR_MESSAGE));
    screen_write(rows - 1, 1, text, strlen(text), color_for(COLOR_MESSAGE));
}

/* Where the parts of the box on the screen are. */
enum { MOST_CONTROLS = 20 };
/* Where the fields and buttons of the box stand, for the mouse. */
static struct { uint8_t number, row, column, width; } controls[MOST_CONTROLS];
static int control_count;

void control_place(int number, int row, int column, int width) {
    if (control_count == MOST_CONTROLS || width <= 0 || row < 0 || column < 0) return;
    controls[control_count].number = (uint8_t)number;
    controls[control_count].row = (uint8_t)row;
    controls[control_count].column = (uint8_t)column;
    controls[control_count++].width = (uint8_t)width;
}

int control_under_mouse(void) {
    int number = control_count;
    while (number-- > 0)
        if (mouse_inside(controls[number].row, controls[number].column, 1, controls[number].width)) return controls[number].number;
    return -1;
}

uint32_t control_key(int *control) {
    uint32_t key;
    *control = -1;
    do key = screen_key();
    while (key == KEY_MOUSE && (*control = mouse_clicked(control_under_mouse())) < 0);
    return key;
}

void shadow_draw(int top, int left, int height, int width) {
    int row;
    if (color_is_single()) return; /* It would only make holes in the light bars. */
    for (row = top + 1; row <= top + height; ++row) screen_recolor(row, left + width, 2, color_for(COLOR_SHADOW));
    screen_recolor(top + height, left + 2, width, color_for(COLOR_SHADOW));
}

void panel_draw(int top, int left, int height, int width, const char *title) {
    int row;
    control_count = 0;
    shadow_draw(top, left, height, width);
    hint_draw("Tab  Next    Enter  Choose    Esc  Cancel");
    screen_fill(top, left, width, ' ', color_for(COLOR_BOX_CHOSEN));
    screen_write(top, left + 2, title, strlen(title), (Colors)(color_for(COLOR_BOX_CHOSEN) | LOOK_BOLD << LOOK_SHIFT));
    for (row = top + 1; row < top + height - 1; ++row) {
        screen_fill(row, left, width, ' ', color_for(COLOR_BOX));
        screen_letter(row, left, LEFT_EDGE, color_for(COLOR_EDGE_LIGHT));
        screen_letter(row, left + width - 1, RIGHT_EDGE, color_for(COLOR_EDGE_DARK));
    }
    screen_fill(top + height - 1, left, width, LOWER_EDGE, color_for(COLOR_EDGE_DARK));
}

int well_thumb(int height, int total, int first, int *length) {
    const int track = height - 2;
    *length = 0;
    if (height < 3 || total <= height) return 0;
    if (first > total - height) first = total - height;
    *length = (int)(((long)track * height + total - 1) / total);
    return (int)((long)first * (track - *length) / (total - height));
}

void well_draw(int top, int left, int height, int width, int total, int first) {
    const int track = height - 2, right = left + width - 1;
    int row, length, offset;
    screen_fill(top - 1, left, width, LOWER_EDGE, color_for(COLOR_EDGE_DARK));
    for (row = 0; row < height; ++row) screen_fill(top + row, left, width, ' ', color_for(COLOR_FIELD));
    screen_fill(top + height, left, width, UPPER_EDGE, color_for(COLOR_EDGE_LIGHT));
    offset = well_thumb(height, total, first, &length);
    if (!length) return;
    screen_letter(top, right, UP_ARROW, color_for(COLOR_EDGE_DARK));
    screen_letter(top + height - 1, right, DOWN_ARROW, color_for(COLOR_EDGE_DARK));
    for (row = 0; row < track; ++row)
        screen_letter(top + 1 + row, right, ' ', color_for(row >= offset && row < offset + length ? COLOR_BOX_CHOSEN : COLOR_BUTTON));
}

void buttons_draw(int row, int left, int width, const char *const *labels, int count, int focus) {
    int number, column, total = 0;
    for (number = 0; number < count; ++number) total += label_width(labels[number]) + BUTTON_EXTRA + BUTTON_GAP;
    column = left + (width - total - 3 > 1 ? width - total - 3 : 1);
    for (number = 0; number < count; ++number) {
        const int cells = label_width(labels[number]) + BUTTON_EXTRA, use = number == focus ? COLOR_BOX_CHOSEN : COLOR_BUTTON;
        const unsigned looks = number == focus ? LOOK_BOLD | LOOK_UNDERLINE : 0;
        control_place(CONTROL_BUTTON + number, row, column, cells);
        screen_fill(row, column, cells, ' ', (Colors)(color_for(use) | looks << LOOK_SHIFT));
        if (focus < 0 && !number) {
            screen_letter(row, column, '[', color_for(use));
            screen_letter(row, column + cells - 1, ']', color_for(use));
        }
        label_draw_with(row, column + 2, labels[number], use, looks);
        screen_letter(row, column + cells, LOWER_HALF, color_for(COLOR_EDGE_DARK));
        screen_fill(row + 1, column + 1, cells, UPPER_HALF, color_for(COLOR_EDGE_DARK));
        column += cells + BUTTON_GAP;
    }
}

int dialog_action(uint32_t key, int takes_letters, int is_button) {
    if (key == 9) return ACTION_NEXT;
    if (key == KEY_SHIFT + 9) return ACTION_PREVIOUS;
    if (key == 13 || key == 10) return ACTION_ACCEPT;
    if (key == 27) return ACTION_CANCEL;
    if (key == ' ') return is_button ? ACTION_ACCEPT : ACTION_NONE;
    if (key > KEY_ALT && key < KEY_ALT + 128) return ACTION_SHORTCUT;
    key = small_letter(key);
    return key >= 'a' && key <= 'z' && !takes_letters ? ACTION_SHORTCUT : ACTION_NONE;
}

/* The widest of some texts that end with NULL, and how many there are. */
static int widest_text(const char *const *texts, int *count) {
    int widest = 0;
    for (*count = 0; texts[*count]; ++*count) {
        const int columns = text_columns(texts[*count]);
        if (columns > widest) widest = columns;
    }
    return widest;
}

/* Draws a question. */
static void draw_question(const char *title, const char *const *lines, const char *const *buttons, int focus) {
    int rows, columns, line_count, button_count, number, width, height, top, left, buttons_width = 0;
    screen_size(&rows, &columns);
    width = widest_text(lines, &line_count) + 6;
    widest_text(buttons, &button_count);
    /* The "&" counts, as in the C++ version, which had none in Yes and No. */
    for (number = 0; number < button_count; ++number) {
        const int plain = !strcmp(buttons[number], "&Yes") || !strcmp(buttons[number], "&No");
        buttons_width += (plain ? label_width(buttons[number]) : text_columns(buttons[number])) + 6;
    }
    if (width < buttons_width + 4) width = buttons_width + 4;
    if (width < text_columns(title) + 6) width = text_columns(title) + 6;
    if (width > columns) width = columns;
    height = line_count + 6;
    top = rows > height ? (rows - height) / 2 : 0;
    left = (columns - width) / 2;
    panel_draw(top, left, height, width, title);
    for (number = 0; number < line_count; ++number) {
        const int length = text_columns(lines[number]), inset = (width - length) / 2;
        clipped_draw(top + 2 + number, left + (inset > 1 ? inset : 1), lines[number], width - 2, 0, color_for(COLOR_BOX));
    }
    buttons_draw(top + height - 3, left, width, buttons, button_count, focus);
}

int ask(const Backdrop *backdrop, const char *title, const char *const *lines, const char *const *buttons, int focus) {
    int count = 0, number;
    while (buttons[count]) ++count;
    backdrop->draw(backdrop->context);
    for (;;) {
        uint32_t key;
        int action, control;
        draw_question(title, lines, buttons, focus);
        screen_cursor(-1, 0);
        screen_show();
        key = control_key(&control);
        if (key == KEY_MOUSE) return control - CONTROL_BUTTON;
        action = dialog_action(key, 0, 1);
        if (key == KEY_RESIZED) backdrop->draw(backdrop->context);
        if (action == ACTION_CANCEL) return -1;
        if (action == ACTION_ACCEPT) return focus;
        if (action == ACTION_NEXT || key == KEY_RIGHT) focus = (focus + 1) % count;
        if (action == ACTION_PREVIOUS || key == KEY_LEFT) focus = (focus + count - 1) % count;
        if (action == ACTION_SHORTCUT)
            for (number = 0; number < count; ++number)
                if (label_letter(buttons[number]) == small_letter(key >= KEY_ALT ? key - KEY_ALT : key)) return number;
    }
}
