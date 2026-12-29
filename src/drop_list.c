/* Lists dropped from a field, with the C++ geometry and keyboard rules. */
#include "drop_list.h"
#include "utf8.h"
#include <string.h>

/* Where the list stands: `visible` rows of it, below its field or above. */
typedef struct { int top, left, width, visible, below; } DropPlace;

/* Keep a selection or a list edge within its bounds. */
static int bounded(int value, int low, int high) {
    return value < low ? low : value > high ? high : value;
}

/* Search after the selected entry and wrap once. */
int drop_initial(const char *const *entries, int selected, uint32_t letter) {
    int count = 0, distance;
    while (entries[count]) ++count;
    for (distance = 1; distance <= count; ++distance) {
        int candidate = (selected + distance) % count;
        if (small_letter((unsigned char)entries[candidate][0]) == small_letter(letter)) return candidate;
    }
    return selected;
}

/* Fit the list above or below its field, keeping the last screen row for hints. */
static DropPlace drop_place(int row, int column, int width, int count, int longest) {
    DropPlace place;
    int rows, columns, below, above;
    screen_size(&rows, &columns);
    below = rows - row - 3;
    above = row - 1;
    place.below = count <= below || below >= above;
    place.visible = bounded(count, 1, place.below ? below : above);
    if (place.visible < 1) place.visible = 1;
    place.width = width > longest + 6 ? width : longest + 6;
    if (place.width > columns) place.width = columns;
    place.left = bounded(column, 0, columns - place.width);
    place.top = place.below ? row + 1 : row - place.visible - 1;
    return place;
}

/* Paint the list's stationary bottom edge and its shadow below a field. */
static void drop_edge(DropPlace place) {
    if (place.below) {
        shadow_draw(place.top, place.left, place.visible + 1, place.width);
        screen_fill(place.top + place.visible, place.left, place.width, 0x2581, color_for(COLOR_EDGE_DARK));
    } else screen_fill(place.top + place.visible, place.left, place.width, ' ', color_for(COLOR_MENU));
}

/* Draw the offered value and the visible rows of a drop list. */
static void draw_drop(DropPlace place, int row, int column, int width, const char *const *entries,
                      int count, int selected, int first, const char *typed) {
    int number;
    screen_fill(row, column, width, ' ', color_entry(COLOR_FIELD));
    {   /* A long entry just ends there, without "...". */
        const char *text = *typed ? typed : entries[selected];
        const size_t length = strlen(text);
        size_t place = 0, size;
        int cell = 0;
        for (; place < length && cell < width - 3; place += size) screen_letter(row, column + 1 + cell++, letter_at(text, length, place, &size), color_entry(COLOR_FIELD));
    }
    screen_letter(row, column + width - 1, 0x25bc, color_for(COLOR_FIELD));
    for (number = 0; number < place.visible; ++number) {
        Colors colors = color_for(first + number == selected && !*typed ? COLOR_MENU_CHOSEN : COLOR_MENU);
        screen_fill(place.top + number, place.left, place.width, ' ', colors);
        clipped_draw(place.top + number, place.left + 2, entries[first + number], place.width - 5, 0, colors);
        if ((!number && first) || (number == place.visible - 1 && first + place.visible < count))
            screen_letter(place.top + number, place.left + place.width - 2, number ? 0x2193 : 0x2191, colors);
        if (color_is_single() && colors == color_for(COLOR_MENU)) { /* As in a menu. */
            screen_letter(place.top + number, place.left, 0x258F, colors);
            screen_letter(place.top + number, place.left + place.width - 1, 0x2595, colors);
        }
    }
    screen_cursor(*typed ? row : -1, column + 1 + (int)strlen(typed));
    screen_show();
}

/* Follows the mouse in the list. The button may have gone down on the field and been dragged in; `*is_held` remembers
   that. Returns 1 if an entry was chosen, -1 if the list is to be left. */
static int drop_mouse(DropPlace place, int count, int *is_held, int *first, int *selected, char *typed) {
    const int is_inside = mouse_inside(place.top, place.left, place.visible, place.width);
    if (mouse_wheel()) *first = bounded(*first + mouse_wheel(), 0, count - place.visible);
    if (mouse.button != 1) return 0;
    if (mouse.kind == MOUSE_PRESS && !is_inside) return -1;
    if (mouse.kind != MOUSE_RELEASE && is_inside) *is_held = 1;
    if (*is_held && is_inside) {
        *typed = 0;
        *selected = *first + mouse.row - place.top;
        if (mouse.kind == MOUSE_RELEASE) return 1;
    }
    if (mouse.kind == MOUSE_RELEASE) *is_held = 0;
    return 0;
}

/* Keep an invalid typed value in the list until it is corrected or cancelled. */
int drop_list(int row, int column, int width, const char *const *entries, int selected,
              char *value, int field, int (*allowed)(int, const char *)) {
    int count = 0, longest = 0, first, is_held = 0;
    char typed[6] = "";
    DropPlace place;
    while (entries[count]) {
        int length = text_columns(entries[count++]);
        if (length > longest) longest = length;
    }
    if (!count) return 0;
    place = drop_place(row, column, width, count, longest);
    selected = bounded(selected, 0, count - 1);
    first = bounded(selected - place.visible / 2, 0, count - place.visible);
    drop_edge(place);
    hint_draw(allowed ? "Up/Down  Choose    Enter  Use it    Esc  Cancel    Or type it" :
                        "Up/Down  Choose    Enter  Use it    Esc  Cancel");
    for (;;) {
        uint32_t key;
        int before = selected;
        size_t length;
        draw_drop(place, row, column, width, entries, count, selected, first, typed);
        key = screen_key();
        if (key == KEY_MOUSE) {
            const int result = drop_mouse(place, count, &is_held, &first, &selected, typed);
            if (result < 0) return 0;
            if (!result) continue;
            key = 13;
        }
        if (key == 27) return 0;
        if (key == KEY_RESIZED) return -1;
        if (key == 13 || key == 10 || key == 9 || (key == ' ' && !*typed)) {
            if (!*typed || (allowed && allowed(field, typed))) {
                strcpy(value, *typed ? typed : entries[selected]);
                return 1;
            }
            continue;
        }
        length = strlen(typed);
        if (key == 8 || key == 127) { if (length) typed[length - 1] = 0; continue; }
        if (key == KEY_UP) --selected;
        else if (key == KEY_DOWN) ++selected;
        else if (key == KEY_PAGE_UP) selected -= place.visible;
        else if (key == KEY_PAGE_DOWN) selected += place.visible;
        else if (key == KEY_HOME) selected = 0;
        else if (key == KEY_END) selected = count - 1;
        else if (key >= 32 && key <= 126) {
            if (allowed) {
                if (field == DROP_STYLES ? key > 32 && length < 2 : ((key >= '0' && key <= '9') || key == '.') && length < 5) {
                    typed[length] = (char)key;
                    typed[length + 1] = 0;
                }
                continue;
            }
            selected = drop_initial(entries, selected, key);
        } else continue;
        selected = bounded(selected, 0, count - 1);
        if (selected != before || *typed) *typed = 0;
        first = bounded(first, selected - place.visible + 1, selected);
    }
}
