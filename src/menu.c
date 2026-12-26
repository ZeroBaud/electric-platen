/* Fixed menu contents and keyboard navigation; no document storage lives here. */
#include "menu.h"
#include "properties.h"
#include "screen.h"
#include "colors.h"
#include <string.h>

typedef struct { const char *label; int command; const char *description; const char *key; } Item;
typedef struct { const char *label; const Item *items; int count; } Menu;
static const Item items_0[] = {
    {"&New", COMMAND_NEW, "Starts a new, empty document", "Ctrl+N"},
    {"&Open...", COMMAND_OPEN, "Opens an existing document", "Ctrl+O"},
    {"&Save", COMMAND_SAVE, "Saves the document", "Ctrl+S"},
    {"Save &As...", COMMAND_SAVE_AS, "Saves the document under a new name", ""},
    {"", COMMAND_NONE, "", ""},
    {"&Print...", COMMAND_NONE, "Prints the document", ""},
    {"Print Pre&view", COMMAND_NONE, "Shows the pages as they will print", ""},
    {"Printer Set&up...", COMMAND_PRINTER_SETUP, "Selects a printer font description", ""},
    {"", COMMAND_NONE, "", ""},
    {"E&xit", COMMAND_EXIT, "Leaves Electric Platen", "Ctrl+Q"},
};
static const Item items_1[] = {
    {"&Undo", COMMAND_UNDO, "Reverses the last change", "Ctrl+Z"},
    {"Re&do", COMMAND_REDO, "Restores the last undone change", "Ctrl+Y"},
    {"", COMMAND_NONE, "", ""},
    {"Cu&t", COMMAND_CUT, "Moves the selection to the clipboard", "Ctrl+X"},
    {"&Copy", COMMAND_COPY, "Copies the selection to the clipboard", "Ctrl+C"},
    {"&Paste", COMMAND_PASTE, "Inserts the clipboard's text", "Ctrl+V"},
    {"Select &All", COMMAND_SELECT_ALL, "Selects the whole document", "Ctrl+A"},
    {"", COMMAND_NONE, "", ""},
    {"&Search...", COMMAND_NONE, "Finds text", "Ctrl+F"},
    {"Find &Next", COMMAND_NONE, "Repeats the search", "F3"},
    {"&Replace...", COMMAND_NONE, "Finds and replaces text", ""},
};
static const Item items_2[] = {
    {"&Layout", COMMAND_NONE, "Edits the page with its columns side by side", "Ctrl+L"},
    {"&Printed Line Breaks", COMMAND_NONE, "Breaks lines where the chosen printer will", ""},
    {"&Ruler", COMMAND_RULER, "Shows a fixed-pitch ruler above the text", ""},
    {"Ri&bbon", COMMAND_RIBBON, "Shows the current character format", ""},
    {"&Status Bar", COMMAND_STATUS_BAR, "Shows the document position", ""},
    {"Pr&eferences...", COMMAND_NONE, "Chooses screen details and non-printing symbols", ""},
};
static const Item items_3[] = {
    {"&Break...", COMMAND_BREAK, "Ends a page, column or section at the cursor", ""},
    {"Foot&note", COMMAND_FOOTNOTE, "Adds a number here and lets you write the note", ""},
    {"&File...", COMMAND_INSERT_FILE, "Puts everything in another file here", ""},
    {"Book&mark...", COMMAND_BOOKMARK, "Names a place in the text, to go back to it", ""},
    {"Page N&umbers...", COMMAND_PAGE_NUMBERS, "Prints a number on every page", ""},
    {"", COMMAND_NONE, "", ""},
    {"&Annotation...", COMMAND_ANNOTATION, "Adds a remark with your mark on it", ""},
    {"&Picture...", COMMAND_PICTURE, "Puts a link to a picture here", ""},
    {"", COMMAND_NONE, "", ""},
    {"Inde&x Entry...", COMMAND_INDEX_ENTRY, "Marks words to be listed in the index", ""},
    {"&Index...", COMMAND_INDEX, "Makes or updates the index from the marked words", ""},
    {"&Heading...", COMMAND_HEADING, "Marks a paragraph for the table of contents", ""},
    {"Table of &Contents...", COMMAND_CONTENTS, "Makes or updates the list of headings", ""},
};
static const Item items_4[] = {
    {"&Character...", COMMAND_CHARACTER, "Font, size, bold, italic, underline", ""},
    {"&Font", COMMAND_FONT, "Drops the list of fonts", "F2"},
    {"&Size", COMMAND_FONT_SIZE, "Drops the list of font sizes", "F4"},
    {"", COMMAND_NONE, "", ""},
    {"&Paragraph...", COMMAND_PARAGRAPH, "Indents, alignment, spacing and paragraph keeps", ""},
    {"&Tabs...", COMMAND_TABS, "Paragraph tab stops and leaders", ""},
    {"Tabs on R&uler", COMMAND_RULER_TABS, "Sets, moves and removes tab stops on the ruler", ""},
    {"&Borders...", COMMAND_BORDERS, "Paragraph borders and shading", ""},
    {"", COMMAND_NONE, "", ""},
    {"S&ection...", COMMAND_SECTION, "Section starts, columns and numbering", ""},
    {"&Margins...", COMMAND_MARGINS, "Page size and margins", ""},
    {"&Header/Footer...", COMMAND_HEADER_FOOTER, "Running paragraphs and their page positions", ""},
    {"", COMMAND_NONE, "", ""},
    {"P&osition...", COMMAND_POSITION, "Paragraph frames and page positions", ""},
    {"", COMMAND_NONE, "", ""},
    {"&Define Styles...", COMMAND_DEFINE_STYLES, "Add, change, delete and save definitions", ""},
    {"&Record Style...", COMMAND_RECORD_STYLE, "Record the formatting at the cursor", ""},
    {"App&ly Style...", COMMAND_APPLY_STYLE, "Choose a paragraph, character or section style", ""},
    {"&Attach Style Sheet...", COMMAND_ATTACH_STYLES, "Attach or detach paragraph and letter styles", ""},
};
static const Item items_5[] = {
    {"&Spelling...", COMMAND_NONE, "Checks spelling", ""},
    {"&Word Count", COMMAND_NONE, "Counts words, lines and paragraphs", ""},
};
static const Item items_6[] = {
    {"&About Electric Platen...", COMMAND_NONE, "Shows the version and what Electric Platen is", "F1"},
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

/* What a command is called while it does its opposite. */
static const Item leave_note = {"Leave Foot&note", COMMAND_FOOTNOTE, "Goes back to the footnote's number in the text", ""};
static const Item leave_annotation = {"Leave &Annotation", COMMAND_ANNOTATION, "Goes back to the annotation's number in the text", ""};

/* An item as it is now. */
static const Item *present_item(const Item *item, const int *usable) {
    if (item->command == COMMAND_NONE || usable[item->command] != OTHER_LABEL) return item;
    return item->command == COMMAND_FOOTNOTE ? &leave_note : &leave_annotation;
}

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

/* Paint an ASCII label with its separately colored shortcut letter. */
static void draw_label(int row, int column, const char *label, Colors colors, Colors letter_colors) {
    while (*label) {
        int marked = *label == '&';
        if (marked) ++label;
        if (!*label) break;
        screen_letter(row, column++, (unsigned char)*label++, marked ? (Colors)(letter_colors | (letter_colors != colors ? LOOK_UNDERLINE << LOOK_SHIFT : 0)) : colors);
    }
}

/* Place titles as in the reference, using smaller gaps on narrow screens. */
static int menu_column(int number, int columns) {
    int previous, title_width = 0, column, gap;
    for (previous = 0; previous < 7; ++previous) title_width += label_width(menus[previous].label);
    gap = title_width + 14 > columns ? 1 : 3;
    column = gap == 1 ? 0 : 2;
    for (previous = 0; previous < number; ++previous) column += label_width(menus[previous].label) + gap;
    if (number == 6 && column < columns - 6) column = columns - 6;
    return column;
}

/* Draw all titles, with a space beside each end of the chosen title. */
static void draw_bar(int chosen) {
    int rows, columns, number;
    screen_size(&rows, &columns);
    screen_fill(0, 0, columns, ' ', color_for(COLOR_MENU));
    for (number = 0; number < 7; ++number) {
        int column = menu_column(number, columns), width = label_width(menus[number].label);
        Colors colors = color_for(number == chosen ? COLOR_MENU_CHOSEN : COLOR_MENU);
        if (number == chosen) {
            if (column > 0) screen_letter(0, column - 1, ' ', colors);
            if (column + width < columns) screen_letter(0, column + width, ' ', colors);
        }
        draw_label(0, column, menus[number].label, colors,
                   color_for(number == chosen ? COLOR_MENU_CHOSEN_LETTER : COLOR_MENU_LETTER));
    }
}

/* Draw the always visible menu bar. */
void menu_bar_draw(void) { draw_bar(-1); }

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
    return item->command != COMMAND_NONE && usable[item->command] != 0;
}

/* Explain commands that currently have nothing to do. */
static const char *disabled_reason(const Item *item) {
    switch (item->command) {
    case COMMAND_UNDO: return "nothing to undo";
    case COMMAND_REDO: return "nothing to redo";
    case COMMAND_CUT: case COMMAND_COPY: return "select text first";
    case COMMAND_PASTE: return "nothing copied yet";
    case COMMAND_SELECT_ALL: return "the document is empty";
    default: return "not built yet";
    }
}

/* Clear the help line and write a description with its unavailable reason. */
static void draw_help(const Item *item, const int *usable) {
    const char *text = item ? item->description :
        "Choose a menu: arrows and Enter, or its letter. Esc cancels.";
    int rows, columns, column = (int)strlen(text);
    Colors colors = color_for(COLOR_MESSAGE);
    screen_size(&rows, &columns);
    screen_fill(rows - 1, 0, columns, ' ', colors);
    screen_write(rows - 1, 0, text, strlen(text), colors);
    if (item && !available(item, usable)) {
        const char *reason = disabled_reason(item);
        screen_write(rows - 1, column, " (", 2, colors);
        column += 2;
        screen_write(rows - 1, column, reason, strlen(reason), colors);
        screen_letter(rows - 1, column + (int)strlen(reason), ')', colors);
    }
}

/* Measure the labels and shortcut names, including borders and toggle space. */
static void items_area(int number, const int *usable, int *left, int *width) {
    int rows, columns, index, column;
    const Menu *menu = &menus[number];
    *width = 0;
    screen_size(&rows, &columns);
    for (index = 0; index < menu->count; ++index) {
        const Item *item = present_item(&menu->items[index], usable);
        int needed = label_width(item->label);
        if (*item->key) needed += (int)strlen(item->key) + 3;
        if (needed > *width) *width = needed;
    }
    *width += 6;
    column = menu_column(number, columns) - 1;
    if (column < 0) column = 0;
    if (column > columns - *width) column = columns > *width ? columns - *width : 0;
    *left = column;
}

/* Draw the raised panel's shadow, side edges and lower edge. */
static void draw_panel(int left, int height, int width) {
    int row;
    for (row = 2; row <= height + 1; ++row)
        screen_recolor(row, left + width, 2, color_for(COLOR_SHADOW));
    screen_recolor(height + 1, left + 2, width, color_for(COLOR_SHADOW));
    for (row = 1; row <= height; ++row) screen_fill(row, left, width, ' ', color_for(COLOR_MENU));
    for (row = 2; row < height; ++row) {
        screen_letter(row, left, 0x258F, color_for(COLOR_EDGE_LIGHT));
        screen_letter(row, left + width - 1, 0x2595, color_for(COLOR_EDGE_DARK));
    }
    screen_fill(height, left, width, 0x2581, color_for(COLOR_EDGE_DARK));
}

/* Paint items directly below the bar; item rows cover the panel's side edges. */
static void draw_items(int number, int chosen, int left, int width, const int *usable) {
    int index;
    const Menu *menu = &menus[number];
    for (index = 0; index < menu->count; ++index) {
        const Item *item = present_item(&menu->items[index], usable);
        int enabled = available(item, usable), row = index + 1;
        Colors colors = color_for(index == chosen ? COLOR_MENU_CHOSEN :
                                  enabled ? COLOR_MENU : COLOR_MENU_GRAYED);
        if (!*item->label) {
            screen_fill(row, left + 1, width - 2, 0x2500, color_for(COLOR_EDGE_DARK));
            continue;
        }
        screen_fill(row, left, width, ' ', colors);
        if (enabled && usable[item->command] == 2) screen_letter(row, left + 2, 0x2022, colors);
        draw_label(row, left + 4, item->label, colors, enabled ?
                   color_for(index == chosen ? COLOR_MENU_CHOSEN_LETTER : COLOR_MENU_LETTER) : colors);
        screen_write(row, left + width - 2 - (int)strlen(item->key), item->key, strlen(item->key), colors);
    }
    draw_help(present_item(&menu->items[chosen], usable), usable);
}

/* Move through every item, including grayed commands, skipping only separators. */
static int next_item(int number, int chosen, int direction) {
    int tries, count = menus[number].count;
    for (tries = 0; tries < count; ++tries) {
        chosen = (chosen + direction + count) % count;
        if (*menus[number].items[chosen].label) return chosen;
    }
    return chosen;
}

/* Navigate the fixed menus and return only an enabled command. */
int menu_run(uint32_t first_key, const int *usable, void (*redraw)(void *), void *context) {
    int number = menu_for_key(first_key), chosen, opened, repaint = 1, left = 0, width = 0;
    if (number < 0) return COMMAND_NONE;
    opened = first_key > KEY_ALT && first_key < KEY_ALT + 128;
    chosen = next_item(number, -1, 1);
    for (;;) {
        uint32_t key;
        int direct, index;
        if (repaint) {
            redraw(context);
            draw_bar(number);
            screen_cursor(-1, 0);
            if (opened) {
                items_area(number, usable, &left, &width);
                draw_panel(left, menus[number].count + 1, width);
            }
            repaint = 0;
        }
        if (opened) draw_items(number, chosen, left, width, usable);
        else draw_help(NULL, usable);
        screen_show();
        key = screen_key();
        if (key == 27 || key == KEY_F10) return COMMAND_NONE;
        if (key == KEY_RESIZED) { repaint = 1; continue; }
        direct = key > KEY_ALT && key < KEY_ALT + 128 ? menu_for_key(key) : -1;
        if (key == KEY_LEFT || key == KEY_RIGHT || direct >= 0) {
            if (direct == number && opened) continue;
            number = direct >= 0 ? direct : (number + (key == KEY_LEFT ? 6 : 1)) % 7;
            chosen = next_item(number, -1, 1);
            if (direct >= 0) opened = 1;
            repaint = 1;
        } else if (key == KEY_UP || key == KEY_DOWN) {
            if (opened) chosen = next_item(number, chosen, key == KEY_UP ? -1 : 1);
            else if (key == KEY_DOWN) { opened = 1; repaint = 1; }
        } else if (key == 13 || key == 10) {
            if (!opened) { opened = 1; repaint = 1; }
            else if (available(&menus[number].items[chosen], usable)) return menus[number].items[chosen].command;
        } else if (key < 128) {
            if (!opened) {
                for (index = 0; index < 7; ++index)
                    if (shortcut(menus[index].label) == lower_letter(key)) {
                        number = index; opened = 1; repaint = 1;
                        chosen = next_item(number, -1, 1); break;
                    }
            } else for (index = 0; index < menus[number].count; ++index)
                if (*menus[number].items[index].label && shortcut(menus[number].items[index].label) == lower_letter(key)) {
                    if (available(&menus[number].items[index], usable)) return menus[number].items[index].command;
                    chosen = index;
                }
        }
    }
}
