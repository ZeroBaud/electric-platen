/* Draws what stands around the page: ribbon, title, ruler, scroll bars, status line and help line. */
#include "window_parts.h"
#include "layout_view.h"
#include "menu.h"
#include "properties.h"
#include "screen.h"
#include "sheets.h"
#include "styles.h"
#include "view_settings.h"
#include <string.h>

enum { FIRST_PARAGRAPH_STYLE = 30, FIRST_SECTION_STYLE = 105 };
/* Places in the ribbon. The last ones are counted from the screen's right edge. */
enum { FONT_LABEL = 2, FONT_BOX = 8, ALIGNMENT_BUTTONS = 28, LOOK_BUTTONS = 14 };
enum { STYLE_LABEL = 44, NOTHING_SHOWN = -2 };

/* Writes a text, but not more letters than there is room for. */
static void write_text(int row, int column, const char *text, int room, Colors colors) {
    int length = (int)strlen(text);
    if (length > room) length = room;
    if (length > 0) screen_write(row, column, text, (size_t)length, colors);
}

/* ---- The window ---- */

#ifdef _WIN32
void fit_letters_to_paper(const Window *window) {
    enum { BESIDE_PAPER = 3 }; /* The border, the scroll bar, and the cursor behind a full line. */
    SheetSection section;
    sheet_section(&window->editor->document, window->cursor, &section);
    screen_paper_columns(section.paper_width + BESIDE_PAPER);
}
#endif

void place_bars(Window *window) {
    const int edge = view_settings.window_borders != 0;
    const int room = window->width - edge - (edge || view_settings.vertical_scroll);
    int inset, spare, row = view_settings.menu != 0, bottom = window->height - 1 - (view_settings.message_bar != 0);
#ifdef _WIN32
    fit_letters_to_paper(window);
#endif
    window->section_whole = section_whole(&window->editor->document, window->cursor);
    window->has_ribbon = view_settings.ribbon;
    window->has_ruler = view_settings.ruler;
    window->has_status_bar = view_settings.status_bar;
    window->ribbon_row = window->has_ribbon ? row++ : -1;
    window->title_row = edge ? row++ : -1;
    window->ruler_row = window->has_ruler ? row++ : -1;
    window->text_top = row;
    window->status_row = window->has_status_bar ? bottom-- : -1;
    window->row_count = bottom - row + 1 - (edge || view_settings.horizontal_scroll);
    if (window->layout) { layout_place(window); return; }
    window->page_width = widest_section(&window->editor->document);
    /* The cursor's page stands in the middle, with a column more for the cursor behind a full line. */
    inset = window->section_whole + 1 < room ? (room - window->section_whole - 1) / 2 : 0;
    /* Longer lines run into the margin. The page moves aside only if they need its room. */
    spare = room - window->section_whole - 1 - window->overflow;
    if (inset > spare) inset = spare > 0 ? spare : 0;
    window->page_width += window->overflow;
    window->text_width = window->page_width + 1 < room - inset ? window->page_width + 1 : room - inset;
    window->text_left = edge + inset;
}

int find_thumb(uint32_t total, uint32_t visible, uint32_t first, int track, int *length) {
    uint32_t hidden;
    *length = 0;
    if (total <= visible || track <= 0) return 0;
    while (total > 0xFFFFFFul) { total >>= 4; visible >>= 4; first >>= 4; } /* So that the products fit in 32 bits. */
    hidden = total - visible;
    *length = (int)(((uint32_t)track * visible + total - 1) / total);
    if (*length < 1) *length = 1;
    if (*length > track) *length = track;
    if (first > hidden) first = hidden;
    return hidden ? (int)(first * (uint32_t)(track - *length) / hidden) : 0;
}

/* Draws the horizontal bar if the page is wider than the window. */
static void paint_horizontal_bar(const Window *window) {
    const int row = window->text_top + window->row_count, track = window->width - 4;
    int length, offset;
    if (!view_settings.horizontal_scroll || window->page_width + 1 <= window->text_width) return;
    offset = find_thumb((uint32_t)window->page_width, (uint32_t)window->text_width, (uint32_t)window->first_column, track, &length);
    screen_letter(row, 1, 0x2190, color_for(COLOR_FRAME));
    screen_fill(row, 2, track, 0x2592, color_for(COLOR_FRAME));
    screen_fill(row, 2 + offset, length, ' ', color_reversed(color_for(COLOR_FRAME)));
    screen_letter(row, window->width - 2, 0x2192, color_for(COLOR_FRAME));
}

void paint_empty_window(Window *window) {
    const int bottom = window->text_top + window->row_count;
    int row;
    /* Reclaimed rows and columns may still hold an old bar or a dismissed box. */
    for (row = 0; row < window->height; ++row) screen_fill(row,0,window->width,' ',color_for(COLOR_PAGE));
    if (view_settings.menu) menu_bar_draw();
    if (view_settings.window_borders || view_settings.horizontal_scroll) screen_fill(bottom, 0, window->width, ' ', color_for(COLOR_PAGE));
    if (window->layout) layout_forget_screen(window);
    else if (view_settings.window_borders) screen_letter(bottom, 0, 0x258F, color_for(COLOR_PAGE));
    paint_horizontal_bar(window);
    if (view_settings.message_bar) screen_fill(window->height - 1, 0, window->width, ' ', color_for(COLOR_MESSAGE));
    window->shown_unsaved = window->shown_alignment = window->shown_style = window->shown_column = NOTHING_SHOWN;
    window->shown_letters = window->shown_ruler_format = window->shown_ruler_width = window->shown_thumb = NOTHING_SHOWN;
    window->shown_message_length = 0;
}

void paint_thumb(Window *window, int offset, int length) {
    const int track = window->row_count - 2, column = window->width - 1;
    int cell;
    if (offset == window->shown_thumb && length == window->shown_thumb_length) return;
    window->shown_thumb = offset;
    window->shown_thumb_length = length;
    screen_letter(window->text_top, column, 0x2191, color_for(COLOR_FRAME));
    for (cell = 0; cell < track; ++cell)
        screen_letter(window->text_top + 1 + cell, column, ' ', cell >= offset && cell < offset + length ?
                      color_reversed(color_for(COLOR_FRAME)) : color_for(COLOR_BUTTON));
    screen_letter(window->text_top + window->row_count - 1, column, 0x2193, color_for(COLOR_FRAME));
}

/* The row's bytes are what a thumb is worked out from: counting rows would mean reading the whole document. */
void paint_scroll_bars(Window *window) {
    int number = window->row_count - 1, length, offset;
    if (!view_settings.vertical_scroll) return;
    if (window->layout) { layout_paint_scroll_bar(window); return; }
    while (number && window->rows[number].is_empty) --number;
    offset = find_thumb(window->editor->document.length, window->rows[number].line.next - window->top, window->top, window->row_count - 2, &length);
    paint_thumb(window, offset, length);
}

/* Shows the document's name, with a star if it has unsaved changes. */
void paint_title(Window *window) {
    const int unsaved = edit_unsaved(window->editor);
    const Colors colors = color_for(COLOR_FRAME);
    const char *name = file_name(window->path);
    int length, column;
    if (!view_settings.window_borders) return;
    if (unsaved == window->shown_unsaved) return;
    window->shown_unsaved = unsaved;
    length = (int)strlen(name) + (unsaved ? 2 : 0);
    if (length > window->width - 8) length = window->width - 8;
    column = (window->width - length) / 2;
    screen_fill(window->title_row, 0, window->width, ' ', colors);
    write_text(window->title_row, column, name, window->width - 10, colors);
    if (unsaved) screen_letter(window->title_row, column + length - 1, '*', colors);
    screen_write(window->title_row, window->width - 4, " x ", 3, color_for(COLOR_CLOSE_MARK));
}

/* ---- The ribbon ---- */

/* The font's field is as wide as its name, but leaves the buttons their place. */
int ribbon_font_width(const Window *window, const char *name) {
    const int width = (int)strlen(name) + 2;
    int widest = window->width - 58;
    if (widest > 29) widest = 29;
    return width < widest ? width : widest;
}

/* Draws a field with the mark of a list at its end. */
static void paint_field(int row, int column, int width, const char *text) {
    screen_fill(row, column, width, ' ', color_for(COLOR_FIELD));
    write_text(row, column + 1, text, width - 3, color_for(COLOR_FIELD));
    screen_letter(row, column + width - 1, 0x25BC, color_for(COLOR_FIELD));
}

/* Draws a button, lit if it is on. */
static void paint_button(int row, int column, uint32_t letter, int is_on) {
    const Colors colors = (Colors)(is_on ? color_for(COLOR_BOX_CHOSEN) | LOOK_BOLD << LOOK_SHIFT : color_for(COLOR_BUTTON));
    screen_fill(row, column, 3, ' ', colors);
    screen_letter(row, column + 1, letter, colors);
}

/* Draws the fields with the font and its size. */
static void paint_font(Window *window, const int *values) {
    const int row = window->ribbon_row;
    char text[FONT_LABEL_ROOM];
    int width;
    font_label(text, values[FONT_NUMBER]);
    window->shown_font_width = width = ribbon_font_width(window, text);
    screen_write(row, FONT_LABEL, "Font", 4, color_for(COLOR_RIBBON));
    paint_field(row, FONT_BOX, width + 1, text);
    screen_write(row, FONT_BOX + width + 4, "Size", 4, color_for(COLOR_RIBBON));
    *text = 0;
    add_digits(text, (unsigned)values[SIZE_HALF_POINTS] / 2);
    strcat(text, values[SIZE_HALF_POINTS] % 2 ? ".5 pt" : " pt");
    paint_field(row, FONT_BOX + width + 10, 11, text);
}

void paint_ribbon(Window *window) {
    static const uint16_t alignments[] = {0x25C4, 0x2194, 0x25BA, 0x2261};
    int values[MOST_PROPERTIES], alignment, button;
    size_t length;
    const uint8_t *bytes;
    long letters;
    uint32_t from;
    if (!window->has_ribbon) return;
    from = window->is_selecting && window->anchor < window->cursor ? window->anchor : window->cursor;
    /* Of a selection, its first letter counts. */
    edit_letter_values(window->editor, from, window->is_selecting && window->anchor != window->cursor ? from + 1 : from, values);
    bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(window->editor->document.shown_sheet, window->rows[window->cursor_row].line.format), &length);
    alignment = paragraph_property(bytes, length, ALIGNMENT);
    letters = values[FONT_NUMBER] * 4096L + values[SIZE_HALF_POINTS] * 8L + values[BOLD] + values[ITALIC] * 2 +
              (values[UNDERLINE] || values[DOUBLE_UNDERLINE] ? 4 : 0);
    if (letters == window->shown_letters && alignment == window->shown_alignment) return;
    window->shown_letters = letters;
    window->shown_alignment = alignment;
    screen_fill(window->ribbon_row, 0, window->width, ' ', color_for(COLOR_RIBBON));
    paint_font(window, values);
    for (button = 0; button < 4; ++button)
        paint_button(window->ribbon_row, window->width - ALIGNMENT_BUTTONS + button * 3, alignments[button], button == alignment);
    for (button = 0; button < 3; ++button)
        paint_button(window->ribbon_row, window->width - LOOK_BUTTONS + button * 4, (unsigned char)"BIU"[button], (int)(letters >> button & 1));
}

int bar_part_under_mouse(const Window *window) {
    const int row = window->ribbon_row, width = window->shown_font_width;
    int button;
    if (window->has_status_bar && mouse_inside(window->status_row, STYLE_LABEL, 1, window->width < 100 ? 22 : 30)) return ON_STYLE;
    if (view_settings.window_borders && mouse_inside(window->title_row, window->width - 4, 1, 3)) return ON_CLOSE;
    if (!window->has_ribbon || mouse.row != row) return ON_NOTHING;
    if (mouse_inside(row, FONT_LABEL, 1, width + 7)) return ON_FONT;
    if (mouse_inside(row, FONT_BOX + width + 4, 1, 17)) return ON_SIZE;
    for (button = 0; button < 3; ++button) if (mouse_inside(row, window->width - LOOK_BUTTONS + button * 4, 1, 3)) return ON_BOLD + button;
    for (button = 0; button < 4; ++button) if (mouse_inside(row, window->width - ALIGNMENT_BUTTONS + button * 3, 1, 3)) return ON_ALIGNMENT + button;
    return ON_NOTHING;
}

/* ---- The ruler ---- */

/* The mark at a column of the ruler that is `width` columns long: an end, an inch's number, or a dot. */
static uint32_t ruler_mark(int column, int width) {
    const int inch = column / 10;
    if (!column) return '[';
    if (column == width) return ']';
    if (inch && column % 10 == 0) return (uint32_t)('0' + (inch < 10 ? inch : inch / 10 % 10));
    if (inch >= 10 && column % 10 == 1) return (uint32_t)('0' + inch % 10);
    return '.';
}

void paint_ruler(Window *window) {
    static const uint16_t stops[] = {0x2514, 0x2534, 0x2518, 'D', '|'};
    const TextLine *line = &window->rows[window->cursor_row].line;
    const int format = window->ruler_preview ? window->ruler_preview - 1 : (int)line->format;
    const ParagraphShape *shape;
    /* In Layout view the ruler stands over the cursor's column of text. */
    const int first = window->first_column - window->line_left;
    int column, number;
    if (!window->has_ruler || (window->shown_ruler_format == format && window->shown_ruler_width == line->page_width && window->shown_ruler_left == window->line_left)) return;
    window->shown_ruler_left = window->line_left;
    window->shown_ruler_format = format;
    window->shown_ruler_width = line->page_width;
    screen_fill(window->ruler_row, 0, window->width, ' ', color_for(COLOR_PAGE));
    if (view_settings.window_borders && !window->layout) screen_letter(window->ruler_row, 0, 0x258F, color_for(COLOR_PAGE));
    screen_fill(window->ruler_row, window->text_left, window->text_width, ' ', color_for(COLOR_RULER));
    for (column = first > 0 ? first : 0; column <= line->page_width && column < first + window->text_width; ++column)
        screen_letter(window->ruler_row, window->text_left + column - first, ruler_mark(column, line->page_width), color_for(COLOR_RULER));
    shape = paragraph_shape(&window->breaker, (unsigned)format);
    for (number = 0; number < shape->tab_count; ++number) {
        column = shape->tabs[number].column;
        if (column <= 0 || column >= line->page_width || shape->tabs[number].kind > TAB_BAR) continue;
        column -= first;
        if (column >= 0 && column < window->text_width)
            screen_letter(window->ruler_row, window->text_left + column, stops[shape->tabs[number].kind], color_for(COLOR_RULER));
    }
}

/* ---- The status line ---- */

/* Word 5.5's own name for a paragraph style, or for a numbered one the remark in the sheet, if that fits. */
static void name_style(char *text, size_t room, const StyleSheet *sheet, int code, int width) {
    const Style *style = style_find(sheet, code);
    char name[STYLE_NAME_ROOM];
    style_name(code, name);
    if (style && style->remark_length && style->remark_length <= width && !strncmp(name, "Paragraph ", 10)) {
        style_remark(sheet, style, text, room);
        return;
    }
    strcpy(text, *name ? name : "Style ");
    if (!*name) add_digits(text, (unsigned)code);
}

/* Draws the field with the style of the cursor's paragraph. */
static void paint_style(Window *window) {
    const int width = (window->width < 100 ? 22 : 30) - 6;
    const unsigned sheet = window->editor->document.shown_sheet;
    char text[STYLE_REMARK * 3 + 1];
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, window->rows[window->cursor_row].line.format, &length);
    int style = length ? bytes[0] >> 1 : FIRST_PARAGRAPH_STYLE;
    if (style < FIRST_PARAGRAPH_STYLE || style >= FIRST_SECTION_STYLE) style = FIRST_PARAGRAPH_STYLE; /* It names none. */
    if (style == window->shown_style && sheet == window->shown_style_sheet) return;
    window->shown_style = style;
    window->shown_style_sheet = sheet;
    name_style(text, sizeof text, styles_sheet(sheet), style, width - 3);
    screen_write(window->status_row, STYLE_LABEL, "Style", 5, color_for(COLOR_STATUS));
    paint_field(window->status_row, STYLE_LABEL + 6, width, text);
}

/* Adds a number, or a question mark while it isn't known. */
static void add_known(char *text, unsigned number) {
    if (number) add_digits(text, number); else strcat(text, "?");
}

/* Writes the printer's name at the right, or as much of it as fits behind the style. */
static void paint_printer(const Window *window) {
    const int behind_style = STYLE_LABEL + (window->width < 100 ? 22 : 30) + 1;
    const char *name = printer_name();
    int length = (int)strlen(name), column = window->width - 2 - length;
    if (column < behind_style) column = behind_style;
    if (length > window->width - 1 - column) length = window->width - 1 - column;
    if (length > 21) length = 21;
    screen_write(window->status_row, column, name, (size_t)length, color_for(COLOR_STATUS));
}

void paint_status(Window *window, int column) {
    enum { PLACE_LEFT = 1, PLACE_WIDTH = STYLE_LABEL - 2 - PLACE_LEFT };
    const Row *row = &window->rows[window->cursor_row];
    const unsigned total = window->pages.total && window->pages.total < row->page ? row->page : window->pages.total;
    char text[64];
    size_t rule;
    if (!window->has_status_bar) return;
    if (window->shown_column == NOTHING_SHOWN) {
        screen_fill(window->status_row, 0, window->width, ' ', color_for(COLOR_STATUS));
        paint_printer(window);
    }
    if (window->layout) layout_paint_status(window, column);
    else if (column != window->shown_column || row->page != window->shown_page || total != window->shown_total || row->page_line != window->shown_page_line) {
        strcpy(text, "Page ");
        add_known(text, row->page);
        strcat(text, " of ");
        add_known(text, total);
        rule = strlen(text) + 3;
        if (view_settings.line_numbers) { strcat(text, "     Line "); add_known(text, row->page_line); }
        strcat(text, "   Col ");
        add_digits(text, (unsigned)column + 1);
        while (strlen(text) < PLACE_WIDTH) strcat(text, " ");
        screen_write(window->status_row, PLACE_LEFT, text, PLACE_WIDTH, color_for(COLOR_STATUS));
        if (view_settings.line_numbers) screen_letter(window->status_row, PLACE_LEFT + (int)rule, 0x2502, color_for(COLOR_STATUS));
        window->shown_page = row->page;
        window->shown_total = total;
        window->shown_page_line = row->page_line;
        window->shown_column = column;
    }
    if (!window->has_typed_letter || window->shown_style < 0) paint_style(window);
}

/* Writes only the part that changes. */
void paint_message(Window *window, const char *text) {
    const Colors colors = color_for(COLOR_MESSAGE);
    const size_t old = window->shown_message_length;
    size_t length = strlen(text), first = 0;
    if (!view_settings.message_bar && !window->message) return;
    if (length > MESSAGE_ROOM) length = MESSAGE_ROOM;
    if (length > (size_t)window->width) length = (size_t)window->width;
    while (first < length && first < old && text[first] == window->shown_message[first]) ++first;
    if (first < length) screen_write(window->height - 1, (int)first, text + first, length - first, colors);
    if (length < old) screen_fill(window->height - 1, (int)length, (int)(old - length), ' ', colors);
    memcpy(window->shown_message, text, length);
    window->shown_message_length = length;
}
