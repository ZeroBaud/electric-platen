/* Fixed menu contents and keyboard navigation; no document storage lives here. */
#include "menu.h"
#include "screen.h"
#include <string.h>

typedef struct { const char *label; int command; const char *description; } Item;
typedef struct { const char *label; const Item *items; int count; } Menu;
static const Item items_0[] = {
    {"&New", COMMAND_NONE, "Starts a new, empty document"},
    {"&Open...", COMMAND_NONE, "Opens an existing document"},
    {"&Save", COMMAND_SAVE, "Saves the document"},
    {"Save &As...", COMMAND_NONE, "Saves the document under a new name"},
    {"", COMMAND_NONE, ""},
    {"&Print...", COMMAND_NONE, "Prints the document"},
    {"Print Pre&view", COMMAND_NONE, "Shows the pages as they will print"},
    {"Printer Set&up...", COMMAND_NONE, "Selects a printer font description"},
    {"", COMMAND_NONE, ""},
    {"E&xit", COMMAND_EXIT, "Leaves Electric Platen"},
};
static const Item items_1[] = {
    {"&Undo", COMMAND_UNDO, "Reverses the last change"},
    {"Re&do", COMMAND_REDO, "Restores the last undone change"},
    {"", COMMAND_NONE, ""},
    {"Cu&t", COMMAND_CUT, "Moves the selection to the clipboard"},
    {"&Copy", COMMAND_COPY, "Copies the selection to the clipboard"},
    {"&Paste", COMMAND_PASTE, "Inserts the clipboard's text"},
    {"Select &All", COMMAND_SELECT_ALL, "Selects the whole document"},
    {"", COMMAND_NONE, ""},
    {"&Search...", COMMAND_NONE, "Finds text"},
    {"Find &Next", COMMAND_NONE, "Repeats the search"},
    {"&Replace...", COMMAND_NONE, "Finds and replaces text"},
};
static const Item items_2[] = {
    {"&Layout", COMMAND_NONE, "Edits the page with its columns side by side"},
    {"&Printed Line Breaks", COMMAND_NONE, "Breaks lines where the chosen printer will"},
    {"&Ruler", COMMAND_NONE, "Shows a fixed-pitch ruler above the text"},
    {"Ri&bbon", COMMAND_NONE, "Shows the current character format"},
    {"&Status Bar", COMMAND_NONE, "Shows the document position"},
    {"Pr&eferences...", COMMAND_NONE, "Chooses screen details and non-printing symbols"},
};
static const Item items_3[] = {
    {"&Break...", COMMAND_NONE, "Ends a page, column or section at the cursor"},
    {"Foot&note", COMMAND_NONE, "Adds a number here and lets you write the note"},
    {"&File...", COMMAND_NONE, "Puts everything in another file here"},
    {"Book&mark...", COMMAND_NONE, "Names a place in the text, to go back to it"},
    {"Page N&umbers...", COMMAND_NONE, "Prints a number on every page"},
    {"", COMMAND_NONE, ""},
    {"&Annotation...", COMMAND_NONE, "Adds a remark with your mark on it"},
    {"&Picture...", COMMAND_NONE, "Puts a link to a picture here"},
    {"", COMMAND_NONE, ""},
    {"Inde&x Entry...", COMMAND_NONE, "Marks words to be listed in the index"},
    {"&Index...", COMMAND_NONE, "Makes or updates the index from the marked words"},
    {"&Heading...", COMMAND_NONE, "Marks a paragraph for the table of contents"},
    {"Table of &Contents...", COMMAND_NONE, "Makes or updates the list of headings"},
};
static const Item items_4[] = {
    {"&Character...", COMMAND_CHARACTER, "Font, size, bold, italic, underline"},
    {"&Font", COMMAND_NONE, "Drops the list of fonts"},
    {"&Size", COMMAND_NONE, "Drops the list of font sizes"},
    {"", COMMAND_NONE, ""},
    {"&Paragraph...", COMMAND_PARAGRAPH, "Indents, alignment, spacing and paragraph keeps"},
    {"&Tabs...", COMMAND_NONE, "Paragraph tab stops and leaders"},
    {"Tabs on R&uler", COMMAND_NONE, "Sets, moves and removes tab stops on the ruler"},
    {"&Borders...", COMMAND_NONE, "Paragraph borders and shading"},
    {"", COMMAND_NONE, ""},
    {"S&ection...", COMMAND_NONE, "Section starts, columns and numbering"},
    {"&Margins...", COMMAND_NONE, "Page size and margins"},
    {"&Header/Footer...", COMMAND_NONE, "Running paragraphs and their page positions"},
    {"", COMMAND_NONE, ""},
    {"P&osition...", COMMAND_NONE, "Paragraph frames and page positions"},
    {"", COMMAND_NONE, ""},
    {"&Define Styles...", COMMAND_NONE, "Add, change, delete and save definitions"},
    {"&Record Style...", COMMAND_NONE, "Record the formatting at the cursor"},
    {"App&ly Style...", COMMAND_NONE, "Choose a paragraph, character or section style"},
    {"&Attach Style Sheet...", COMMAND_NONE, "Attach or detach paragraph and letter styles"},
};
static const Item items_5[] = {
    {"&Spelling...", COMMAND_NONE, "Checks spelling"},
    {"&Word Count", COMMAND_NONE, "Counts words, lines and paragraphs"},
};
static const Item items_6[] = {
    {"&About Electric Platen...", COMMAND_NONE, "Shows the version and what Electric Platen is"},
};
static const Menu menus[] = {
    {"&File", items_0, 10},
    {"&Edit", items_1, 11},
    {"&View", items_2, 6},
    {"&Insert", items_3, 13},
    {"F&ormat", items_4, 19},
    {"&Utilities", items_5, 2},
    {"&Help", items_6, 1},
};

/* Compare shortcut letters without depending on the current locale. */
static uint32_t lower_letter(uint32_t key) {
    return key >= 'A' && key <= 'Z' ? key + 'a' - 'A' : key;
}

/* Read the marked shortcut in a label. */
static uint32_t shortcut(const char *label) {
    const char *mark = strchr(label, '&');
    return mark ? lower_letter((unsigned char)mark[1]) : 0;
}

/* Count visible cells in an ASCII menu label. */
static int label_width(const char *label) {
    return (int)strlen(label) - (strchr(label, '&') != NULL);
}

/* Paint a label and emphasize its shortcut when it can be used. */
static void draw_label(int row, int column, const char *label, uint8_t colors, int enabled) {
    while (*label) {
        int marked = *label == '&';
        if (marked) ++label;
        if (!*label) break;
        screen_letter(row, column++, (unsigned char)*label++, marked && enabled ?
                      COLORS((colors >> 4) == BLUE ? YELLOW : RED, colors >> 4) : colors);
    }
}

/* Place Help against the right edge and the other menus from the left. */
static int menu_column(int number, int columns) {
    int previous, column = 1;
    if (number == 6) return columns - 6;
    for (previous = 0; previous < number; ++previous) column += label_width(menus[previous].label) + 3;
    return column;
}

/* Draw the always visible menu bar. */
void menu_bar_draw(void) {
    int rows, columns, number;
    screen_size(&rows, &columns);
    screen_fill(0, 0, columns, ' ', COLORS(BLACK, LIGHT_GRAY));
    for (number = 0; number < 7; ++number)
        draw_label(0, menu_column(number, columns), menus[number].label, COLORS(BLACK, LIGHT_GRAY), 1);
}

/* Recognize entry to the menu bar, including an unmodified Escape. */
int menu_for_key(uint32_t key) {
    int number;
    if (key == KEY_F10 || key == KEY_ALT || key == 27) return 0;
    if (key < KEY_ALT || key >= KEY_ALT + 128) return -1;
    for (number = 0; number < 7; ++number)
        if (shortcut(menus[number].label) == lower_letter(key - KEY_ALT)) return number;
    return -1;
}

/* Report whether an item has an implemented and available command. */
static int available(const Item *item, const int *usable) {
    return item->command != COMMAND_NONE && usable[item->command];
}

/* Name only shortcuts that work in this version. */
static const char *command_key(int command) {
    switch (command) {
    case COMMAND_SAVE: return "Ctrl+S";
    case COMMAND_EXIT: return "Ctrl+Q";
    case COMMAND_UNDO: return "Ctrl+Z";
    case COMMAND_REDO: return "Ctrl+Y";
    case COMMAND_CUT: return "Ctrl+X";
    case COMMAND_COPY: return "Ctrl+C";
    case COMMAND_PASTE: return "Ctrl+V";
    case COMMAND_SELECT_ALL: return "Ctrl+A";
    default: return "";
    }
}

/* Draw the active menu, its separators, and the chosen item's description. */
static void draw_menu(int number, int chosen, int opened, const int *usable) {
    const Menu *menu = &menus[number];
    int rows, columns, index, width = 0, left;
    screen_size(&rows, &columns);
    menu_bar_draw();
    draw_label(0, menu_column(number, columns), menu->label, COLORS(WHITE, BLUE), 1);
    screen_cursor(-1, 0);
    if (!opened) return;
    for (index = 0; index < menu->count; ++index) {
        int needed = label_width(menu->items[index].label) + 14;
        if (needed > width) width = needed;
    }
    left = menu_column(number, columns) - 1;
    if (left + width > columns) left = columns - width;
    frame_draw(1, left, menu->count + 2, width, COLORS(BLACK, LIGHT_GRAY));
    for (index = 0; index < menu->count; ++index) {
        const Item *item = &menu->items[index];
        int enabled = available(item, usable);
        uint8_t colors = !enabled ? COLORS(DARK_GRAY, LIGHT_GRAY) :
                         index == chosen ? COLORS(WHITE, BLUE) : COLORS(BLACK, LIGHT_GRAY);
        const char *key = enabled ? command_key(item->command) : "";
        screen_fill(index + 2, left + 1, width - 2, *item->label ? ' ' : 0x2500, colors);
        if (*item->label) {
            draw_label(index + 2, left + 2, item->label, colors, enabled);
            screen_write(index + 2, left + width - (int)strlen(key) - 2, key, strlen(key), colors);
        } else {
            screen_letter(index + 2, left, 0x251C, COLORS(BLACK, LIGHT_GRAY));
            screen_letter(index + 2, left + width - 1, 0x2524, COLORS(BLACK, LIGHT_GRAY));
        }
    }
    screen_fill(rows - 1, 0, columns, ' ', COLORS(BLACK, LIGHT_GRAY));
    if (chosen >= 0) screen_write(rows - 1, 0, menu->items[chosen].description,
                                  strlen(menu->items[chosen].description), COLORS(BLACK, LIGHT_GRAY));
}

/* Find the next enabled item, or keep no selection in an unfinished menu. */
static int next_item(int number, int chosen, int direction, const int *usable) {
    int tries, count = menus[number].count;
    if (chosen < 0 && direction < 0) chosen = 0;
    for (tries = 0; tries < count; ++tries) {
        chosen = (chosen + direction + count) % count;
        if (available(&menus[number].items[chosen], usable)) return chosen;
    }
    return -1;
}

/* Navigate the fixed menus and return only an enabled command. */
int menu_run(uint32_t first_key, const int *usable, void (*redraw)(void *), void *context) {
    int number = menu_for_key(first_key), chosen, opened;
    if (number < 0) return COMMAND_NONE;
    opened = first_key >= KEY_ALT && first_key != KEY_ALT;
    chosen = next_item(number, -1, 1, usable);
    for (;;) {
        uint32_t key;
        int direct;
        draw_menu(number, chosen, opened, usable);
        screen_show();
        key = screen_key();
        if (key == 27 || key == KEY_F10) return COMMAND_NONE;
        if (key == KEY_RESIZED) { redraw(context); continue; }
        direct = menu_for_key(key);
        if (key == KEY_LEFT || key == KEY_RIGHT || direct >= 0) {
            number = direct >= 0 ? direct : (number + (key == KEY_LEFT ? 6 : 1)) % 7;
            chosen = next_item(number, -1, 1, usable);
            if (direct >= 0) opened = 1;
            redraw(context);
        } else if (key == KEY_UP || key == KEY_DOWN) {
            if (!opened) { opened = 1; continue; }
            chosen = next_item(number, chosen, key == KEY_UP ? -1 : 1, usable);
        } else if (key == 13) {
            if (!opened) opened = 1;
            else if (chosen >= 0) return menus[number].items[chosen].command;
        } else if (key < 128) {
            int index;
            if (!opened) {
                for (index = 0; index < 7; ++index)
                    if (shortcut(menus[index].label) == lower_letter(key)) {
                        number = index; opened = 1;
                        chosen = next_item(number, -1, 1, usable); redraw(context); break;
                    }
            } else for (index = 0; index < menus[number].count; ++index)
                if (shortcut(menus[number].items[index].label) == lower_letter(key) &&
                    available(&menus[number].items[index], usable)) return menus[number].items[index].command;
        }
    }
}
