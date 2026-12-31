/* Help > Keys: one screen with the keys of the text window. The manual has them all. */
#include "key_help.h"
#include "properties.h"

#include <string.h>

/* One key and what it does. Without a meaning it is the heading of the keys below it. */
typedef struct { const char *keys, *meaning; } KeyLine;

static const KeyLine left_side[] = {
    {"Move", ""},
    {"Ctrl+Left, Right", "by word"},
    {"Home, End", "in the line"},
    {"PgUp, PgDn", "by screen"},
    {"Ctrl+Home, End", "in the document"},
    {"Shift+the above", "select"},
    {"Ctrl+A", "select all"},
    {"Edit", ""},
    {"Ctrl+Z, Ctrl+Y", "undo, redo"},
    {"Ctrl+X, C, V", "cut, copy, paste"},
    {"Ctrl+F, F3", "search, next"},
    {"Ctrl+G, F5", "go to"},
    {"F7", "spelling"},
#if defined(__WATCOMC__) || defined(_WIN32)
    {"Ctrl+H", "replace"},
#endif
    {NULL, NULL}
};
static const KeyLine right_side[] = {
    {"Letters", ""},
    {"Ctrl+B, Ctrl+T", "bold, italic"},
    {"Ctrl+U, Ctrl+D", "underline, double"},
    {"Ctrl+K", "strikethrough"},
    {"F2, F4", "font, size"},
    {"", ""},
    {"File and view", ""},
    {"Ctrl+N, Ctrl+O", "new, open"},
    {"Ctrl+S", "save"},
    {"Ctrl+Q", "exit"},
    {"Ctrl+L", "Layout or Draft"},
    {"F1", "this list"},
    {NULL, NULL}
};
enum { BOX_WIDTH = 76, BOX_HEIGHT = 20, KEYS_WIDTH = 17 };

/* Writes one side of the list, the headings in bold. */
static void draw_side(int row, int column, const KeyLine *lines) {
    const Colors plain = color_for(COLOR_BOX), bold = (Colors)(plain | LOOK_BOLD << LOOK_SHIFT);
    for (; lines->keys; ++lines, ++row) {
        const int is_heading = !*lines->meaning;
        screen_write(row, is_heading ? column : column + 1, lines->keys, strlen(lines->keys), is_heading ? bold : plain);
        screen_write(row, column + 1 + KEYS_WIDTH, lines->meaning, strlen(lines->meaning), plain);
    }
}

void key_help_show(const Backdrop *backdrop) {
    static const char *const buttons[] = {"Close"};
    static const char menus[] = "Esc or F10 opens the menus. The marked letter chooses a command.";
    static const char manual[] = "Help > Manual explains everything.";
    for (;;) {
        int rows, columns, top, left, control, action;
        uint32_t key;
        screen_size(&rows, &columns);
        top = (rows - BOX_HEIGHT) / 2;
        left = (columns - BOX_WIDTH) / 2;
        panel_draw(top, left, BOX_HEIGHT, BOX_WIDTH, "Keys");
        hint_draw("Esc  Close");
        draw_side(top + 2, left + 3, left_side);
        draw_side(top + 2, left + 38, right_side);
        screen_write(top + 15, left + 3, menus, sizeof menus - 1, color_for(COLOR_BOX));
        screen_write(top + 16, left + 3, manual, sizeof manual - 1, color_for(COLOR_BOX));
        buttons_draw(top + BOX_HEIGHT - 3, left, BOX_WIDTH, buttons, 1, 0);
        screen_cursor(-1, 0);
        screen_show();
        key = control_key(&control);
        if (key == KEY_MOUSE) return;
        if (key == KEY_RESIZED) { backdrop->draw(backdrop->context); continue; }
        action = dialog_action(key, 0, 1);
        if (action == ACTION_ACCEPT || action == ACTION_CANCEL || action == ACTION_SHORTCUT || key == KEY_F1) return;
    }
}
