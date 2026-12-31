/* Draws rows of the page: text, frames, shading, breaks and pictures. In Draft view a row is as wide as the page, in Layout
   view it is one column on a sheet. */
#include "window_parts.h"
#include "view_settings.h"
#include "paper_lines.h"
#include "codepage.h"
#include "properties.h"
#include "screen.h"
#include "styles.h"
#ifdef _WIN32
#include "files.h"
#include "folder.h"
#else
#include <dirent.h>
#endif
#include <string.h>

enum { FIELD_SHADE = 10 };

/* A row while it is drawn. */
typedef struct {
    Window *window;
    const Row *row;
    int screen_row;
    int left, width;       /* The columns of the screen for the text, */
    int first;             /* and which column of the text is the first of them. */
    int page_width;        /* How wide rules are. */
    int is_column;         /* 1 in Layout view. */
} Painter;

/* ---- Drawing at the page's columns ---- */

/* Draws a letter some number of times, as far as that part of the page is visible. */
static void fill_page(const Painter *painter, int column, int count, uint32_t letter, Colors colors) {
    int hidden = painter->first - column;
    if (hidden > 0) { column += hidden; count -= hidden; }
    column -= painter->first;
    if (count > painter->width - column) count = painter->width - column;
    if (count == 1) screen_letter(painter->screen_row, painter->left + column, letter, colors);
    else if (count > 0) screen_fill(painter->screen_row, painter->left + column, count, letter, colors);
}

/* Clears the rest of a row. */
static void clear_behind(const Painter *painter, int column) {
    fill_page(painter, column, painter->first + painter->width - column, ' ', color_for(COLOR_PAGE));
}

/* Draws a text of plain letters. */
static void write_page(const Painter *painter, int column, const char *text, Colors colors) {
    for (; *text; ++text) fill_page(painter, column++, 1, (unsigned char)*text, colors);
}

/* Shades what is drawn between two columns. */
static void shade_page(const Painter *painter, int from, int to, int percent) {
    from -= painter->first;
    to -= painter->first;
    if (from < 0) from = 0;
    if (to > painter->width) to = painter->width;
    if (from < to) screen_shade(painter->screen_row, painter->left + from, to - from, percent);
}

/* Draws bytes of the document, which are all ordinary letters. */
static void put_bytes(const Painter *painter, int column, const uint8_t *bytes, unsigned count, Colors colors) {
    const int hidden = painter->first - column;
    int room;
    if (hidden > 0) {
        if ((unsigned)hidden >= count) return;
        column += hidden;
        bytes += hidden;
        count -= (unsigned)hidden;
    }
    column -= painter->first;
    room = painter->width - column;
    if (room <= 0) return;
    if (count > (unsigned)room) count = (unsigned)room;
    screen_bytes(painter->screen_row, painter->left + column, bytes, count, painter->window->editor->document.code_page, colors);
}

/* Draws the side of a frame. It may stand one column outside the page's text. */
static void put_stroke(const Painter *painter, int column, uint32_t letter, Colors colors) {
    column -= painter->first;
    if (column >= -1 && column < painter->width && (!painter->is_column || painter->left + column > 0))
        screen_letter(painter->screen_row, painter->left + column, letter, colors);
}

/* ---- Letters ---- */

/* The colors for letters with some look. A second kind of looks has no color of its own. */
static Colors look_colors(unsigned look) {
    static const struct { unsigned look; int use; } kinds[] = {
        {LOOK_ITALIC, COLOR_ITALIC}, {LOOK_DOUBLE_UNDERLINE, COLOR_DOUBLE_UNDERLINE}, {LOOK_STRIKE, COLOR_STRIKE},
        {LOOK_RAISED_OR_SMALL, COLOR_RAISED_OR_SMALL}, {LOOK_HIDDEN, COLOR_HIDDEN}
    };
    int use = COLOR_PAGE;
    unsigned kind;
    for (kind = 0; kind < sizeof kinds / sizeof *kinds; ++kind)
        if (look & kinds[kind].look) use = use == COLOR_PAGE ? kinds[kind].use : COLOR_COMBINED;
    if (use == COLOR_PAGE && (look & LOOK_BOLD)) use = COLOR_BOLD;
    else if (use == COLOR_PAGE && (look & LOOK_UNDERLINE)) use = COLOR_UNDERLINE;
    if (look & LOOK_DOUBLE_UNDERLINE) look |= LOOK_UNDERLINE;
    return (Colors)(color_for(use) | (look & 255) << LOOK_SHIFT);
}

/* How far from a place the text looks the same: in one format, and all or nothing selected. */
static uint32_t same_looks_until(const Row *row, uint32_t place, uint32_t until) {
    if (until > row->line.end) until = row->line.end;
    if (row->selected_from > place && row->selected_from < until) until = row->selected_from;
    if (row->selected_to > place && row->selected_to < until) until = row->selected_to;
    return until;
}

/* Counts the ordinary letters from a place that can be drawn together. Spaces end them if they can be wide. */
static unsigned plain_letters(const uint8_t *bytes, unsigned count, uint32_t most, int with_spaces) {
    const unsigned least = with_spaces ? ' ' : ' ' + 1;
    unsigned number;
    if (count > most) count = (unsigned)most;
    for (number = 0; number < count && bytes[number] >= least && bytes[number] != 127; ++number) {}
    return number;
}

/* Small letters look like capitals if they are formatted so. The document keeps the letters typed. */
static void put_capitals(const Painter *painter, int column, const uint8_t *bytes, unsigned count, Colors colors) {
    for (; count; --count, ++bytes, ++column) {
        const uint8_t letter = (uint8_t)(*bytes >= 'a' && *bytes <= 'z' ? *bytes - ('a' - 'A') : *bytes);
        put_bytes(painter, column, &letter, 1, colors);
    }
}

/* The letter that fills a tab's width. */
static uint32_t tab_leader(LineBreaker *breaker, unsigned format, int from, int to) {
    static const char leaders[] = " .-_";
    const ParagraphShape *shape = paragraph_shape(breaker, format);
    int number;
    for (number = 0; number < shape->tab_count; ++number) {
        const ScreenTab *tab = &shape->tabs[number];
        if (tab->kind == TAB_BAR || tab->column <= from) continue;
        return tab->column >= to ? (unsigned char)leaders[tab->leader] : ' ';
    }
    return ' ';
}

/* Draws a letter that isn't ordinary, from its own column up to the next. */
static void put_special(const Painter *painter, uint32_t place, int letter, int column, int next, Colors colors) {
    LineBreaker *breaker = &painter->window->breaker;
    const char *value;
    uint32_t shown = 0x00B7; /* A dot in the middle. */
    if (letter == ' ') {
        fill_page(painter, column, next-column, ' ', colors);
        if (view_settings.spaces) fill_page(painter, column, 1, 0x00B7, colors);
        return;
    }
    if (letter == LETTER_TAB) {
        const uint32_t leader = tab_leader(breaker, painter->row->line.format, column, next);
        fill_page(painter, column, 1, view_settings.tabs ? 0x2192 : leader, colors); /* An arrow to the right. */
        fill_page(painter, column + 1, next - column - 1, leader, colors);
        return;
    }
    value = field_value(breaker, place, letter);
    if (value) {
        write_page(painter, column, value, colors);
        if (letter <= 3) shade_page(painter, column, next, FIELD_SHADE); /* A footnote's number is raised, which is enough. */
        return;
    }
    if (letter == LETTER_COLUMN_BREAK) shown = 0x2551;
    if (letter == LETTER_SOFT_HYPHEN) shown = '-';
    fill_page(painter, column, 1, shown, colors);
}

/* Draws a line's letters. Returns the column behind them. */
static int paint_letters(const Painter *painter) {
    const Row *row = painter->row;
    LineBreaker *breaker = &painter->window->breaker;
    const unsigned sheet = breaker->text.document->shown_sheet;
    const int with_spaces = !view_settings.spaces && row->line.stretch_from == row->line.stretch_to;
    uint32_t place = row->line.start;
    LineWalk walk;
    walk_begin(&walk, &row->line);
    if (breaker->hides_hidden) screen_begin_paragraph(breaker, place);
    while (place < row->line.end) {
        uint32_t until;
        size_t length;
        const unsigned format = letter_format_at(&breaker->text, place, &until);
        const uint8_t *format_text = format_bytes(LETTER_FORMATS, shown_letters(sheet, format, row->line.format), &length);
        const unsigned look = letter_look(format_text, length);
        Colors colors = look_colors(look);
        if (place >= row->selected_from && place < row->selected_to) colors = color_reversed(colors);
        until = same_looks_until(row, place, until);
        if (breaker->hides_hidden && (look & LOOK_HIDDEN)) {
            unsigned count;
            uint32_t shown = place;
            screen_text_run(breaker, &shown, &count);
            if (shown != place) { place = shown < row->line.end ? shown : row->line.end; continue; }
            if (!breaker->shows_hidden) until = place + 1; /* Only the note number survives this hidden run. */
        }
        while (place < until) {
            unsigned count;
            const int column = WALK_COLUMN(&walk);
            const uint8_t *bytes = text_run(&breaker->text, place, &count);
            if (!bytes) return column;
            count = plain_letters(bytes, count, until - place, with_spaces);
            if (count) {
                if (look & LOOK_CAPITALS) put_capitals(painter, column, bytes, count, colors);
                else put_bytes(painter, column, bytes, count, colors);
                walk.plain += (int)count;
                place += count;
            } else {
                const int letter = *bytes, next = walk_letter(breaker, &walk, place, letter);
                put_special(painter, place++, letter, column, next, colors);
            }
        }
    }
    if (row->line.next == place + 1 && !row->line.last && text_byte(&breaker->text, place) == LETTER_NEW_LINE) {
        fill_page(painter, WALK_COLUMN(&walk), 1, 0x2193, look_colors(0)); /* An arrow down for a new line in the paragraph. */
        return WALK_COLUMN(&walk) + 1;
    }
    return WALK_COLUMN(&walk);
}

/* ---- Rules ---- */

/* Adds a number to the end of a text. */
void add_digits(char *text, unsigned number) {
    char digits[6];
    int count = 0;
    text += strlen(text);
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
}

/* Draws a rule across the page with a label, near its right end or in the middle of the visible part. */
static void paint_rule(const Painter *painter, uint32_t stroke, const char *label, int in_middle, Colors colors) {
    enum { RULE_BEHIND_LABEL = 3 };
    const int length = (int)strlen(label);
    int width = painter->page_width, column;
    if (width < length + RULE_BEHIND_LABEL) width = length + RULE_BEHIND_LABEL;
    column = width - length - RULE_BEHIND_LABEL;
    if (in_middle) {
        int visible = width - painter->first;
        if (visible > painter->width) visible = painter->width;
        column = painter->first + (visible > length ? (visible - length) / 2 : 0);
    }
    fill_page(painter, 0, column, stroke, colors);
    write_page(painter, column, label, colors);
    fill_page(painter, column + length, width - column - length, stroke, colors);
    clear_behind(painter, width);
}

/* Draws a page or section break. */
static void paint_break(const Painter *painter) {
    const Row *row = painter->row;
    const Document *document = &painter->window->editor->document;
    const int is_selected = row->selected_from < row->selected_to;
    Colors colors = color_for(row->line.break_kind == SECTION_BREAK ? COLOR_SECTION_BREAK : COLOR_PAGE_BREAK);
    char label[40];
    unsigned number, columns;
    if (is_selected) colors = color_reversed(colors);
    if (row->line.break_kind == PAGE_BREAK) { paint_rule(painter, 0x2500, " page break ", 0, colors); return; }
    section_behind(document, row->line.end, &number, &columns);
    if (row->line.end >= document->length) {
        strcpy(label, " End of section ");
        add_digits(label, number - 1);
    } else {
        strcpy(label, " Section ");
        add_digits(label, number);
        strcat(label, ": ");
        add_digits(label, columns);
        strcat(label, columns == 1 ? " column" : " columns");
    }
    strcat(label, " ");
    if (painter->is_column && (int)strlen(label) + 2 > painter->page_width && strchr(label, ':')) strcpy(strchr(label, ':'), " ");
    paint_rule(painter, 0x2550, label, 1, colors);
}

/* ---- Frames ---- */

/* The letters that frames are made of, in the order: across, side, the four corners, joints with a table's lines,
   and those with another row of it. */
enum { ACROSS, SIDE, TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, BOTTOM_RIGHT, JOINS_BELOW, JOINS_ABOVE, JOINS_LEFT, JOINS_RIGHT, CROSSES, STROKES };
static const uint16_t frame_strokes[2][STROKES] = {
    {0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x252C, 0x2534, 0x251C, 0x2524, 0x253C},
    {0x2550, 0x2551, 0x2554, 0x2557, 0x255A, 0x255D, 0x2564, 0x2567, 0x2560, 0x2563, 0x256A}
};

/* 1 if a paragraph has a table's line in a column. */
static int has_bar(const ParagraphShape *shape, int column) {
    int number;
    for (number = 0; number < shape->tab_count; ++number)
        if (shape->tabs[number].kind == TAB_BAR && shape->tabs[number].column == column) return 1;
    return 0;
}

/* Joins a frame's upper or lower line, from one column to another, with the lines of the frame that touches it there. */
static void join_frames(const Painter *painter, const ParagraphShape *shape, int is_top, int left, int right, Colors colors) {
    const uint16_t *strokes = frame_strokes[shape->border_style == BORDER_DOUBLE];
    const unsigned meets = is_top ? painter->row->line.meets_above : painter->row->line.meets_below;
    const ParagraphShape *other;
    int number;
    if (!meets || painter->row->is_apart || shape->border_style == BORDER_SOLID) return;
    other = paragraph_shape(&painter->window->breaker, meets - 1);
    for (number = 0; number < other->tab_count; ++number) {
        const ScreenTab *tab = &other->tabs[number];
        if (tab->kind == TAB_BAR && tab->column >= left && tab->column < right)
            put_stroke(painter, tab->column, strokes[has_bar(shape, tab->column) ? CROSSES : is_top ? JOINS_ABOVE : JOINS_BELOW], colors);
    }
    if (shape->border_sides & other->border_sides & SIDE_LEFT) put_stroke(painter, left - 1, strokes[JOINS_LEFT], colors);
    if (shape->border_sides & other->border_sides & SIDE_RIGHT) put_stroke(painter, right, strokes[JOINS_RIGHT], colors);
}

/* Draws the parts of a paragraph's frame that belong in a row. */
static void paint_frame(const Painter *painter, const ParagraphShape *shape, int kind) {
    const uint16_t *strokes = frame_strokes[shape->border_style == BORDER_DOUBLE];
    const int page = painter->row->line.page_width, is_solid = shape->border_style == BORDER_SOLID;
    const int is_top = kind == ROW_BORDER_ABOVE, is_rule = is_top || kind == ROW_BORDER_BELOW;
    const Colors colors = (Colors)(color_for(COLOR_PAGE) | (shape->border_style == BORDER_BOLD ? LOOK_BOLD << LOOK_SHIFT : 0));
    int left = shape->border_left < page ? shape->border_left : page - 1, right = page - shape->border_right, number;
    if (right <= left) right = left + 1;
    if (is_rule) {
        fill_page(painter, 0, left, ' ', color_for(COLOR_PAGE));
        fill_page(painter, left, right - left, is_solid ? (is_top ? 0x2584 : 0x2580) : strokes[ACROSS], colors);
        clear_behind(painter, right);
        for (number = 0; number < shape->tab_count && !is_solid; ++number) {
            const ScreenTab *tab = &shape->tabs[number];
            if (tab->kind == TAB_BAR && tab->column >= left && tab->column < right)
                put_stroke(painter, tab->column, strokes[is_top ? JOINS_BELOW : JOINS_ABOVE], colors);
        }
    }
    if (shape->border_sides & SIDE_LEFT)
        put_stroke(painter, left - 1, is_solid ? 0x2588 : strokes[!is_rule ? SIDE : is_top ? TOP_LEFT : BOTTOM_LEFT], colors);
    if (shape->border_sides & SIDE_RIGHT)
        put_stroke(painter, right, is_solid ? 0x2588 : strokes[!is_rule ? SIDE : is_top ? TOP_RIGHT : BOTTOM_RIGHT], colors);
    if (is_rule) join_frames(painter, shape, is_top, left, right, colors);
}

/* Draws the lines between a table's columns. */
static void paint_bar_tabs(const Painter *painter, const ParagraphShape *shape) {
    int number;
    for (number = 0; number < shape->tab_count; ++number)
        if (shape->tabs[number].kind == TAB_BAR) fill_page(painter, shape->tabs[number].column, 1, 0x2502, color_for(COLOR_PAGE));
}

/* ---- Pictures ---- */

#ifndef _WIN32
/* Compares two file names as DOS does. */
static int same_name(const char *name, const char *other) {
    for (; *name && *other; ++name, ++other) {
        const char letter = (char)(*name >= 'a' && *name <= 'z' ? *name - 32 : *name);
        if (letter != (*other >= 'a' && *other <= 'z' ? *other - 32 : *other)) return 0;
    }
    return *name == *other;
}
#endif

/* Looks for a picture's file: in the folder the link names, counted from the document's own. */
static int look_for_file(const char *document, const char *name) {
    char folder[200];
    const char *scan, *file;
    size_t length = 0;
#ifndef _WIN32
    struct dirent *entry;
    DIR *files;
    int is_found = 0;
#endif
    if (*name != '/' && *name != '\\' && name[1] != ':')
        for (scan = document; *scan; ++scan) if (*scan == '/' || *scan == '\\' || *scan == ':') length = (size_t)(scan - document) + 1;
    if (length + strlen(name) + 2 > sizeof folder) return 0;
    memcpy(folder, document, length);
    strcpy(folder + length, name);
    for (file = scan = folder; *scan; ++scan) {
        if (*scan == '\\') folder[scan - folder] = '/';
        if (*scan == '/' || *scan == ':') file = scan + 1;
    }
#ifdef _WIN32
    return *file && access(folder, F_OK) == 0 && !folder_exists(folder); /* Windows itself doesn't mind capitals. */
#else
    {
        char wanted[80];
        if (strlen(file) >= sizeof wanted) return 0;
        strcpy(wanted, file);
        strcpy(folder + (file - folder), ".");
        files = opendir(folder);
        if (!files) return 0;
        while (!is_found && (entry = readdir(files)) != NULL) is_found = same_name(entry->d_name, wanted);
        closedir(files);
    }
    return is_found;
#endif
}

/* The same, but remembers the last answer: a folder is slow to read on a floppy. */
static int has_picture_file(const char *document, const char *name) {
    static char known_name[80];
    static const char *known_document;
    static int known_answer;
    if (known_document == document && !strcmp(known_name, name)) return known_answer;
    known_answer = look_for_file(document, name);
    known_document = strlen(name) < sizeof known_name ? document : NULL;
    if (known_document) strcpy(known_name, name);
    return known_answer;
}

/* Copies a stretch of the document's text. */
static void copy_text(LineBreaker *breaker, uint32_t place, unsigned length, char *text) {
    for (; length; --length) *text++ = (char)text_byte(&breaker->text, place++);
    *text = 0;
}

/* Writes one of the texts in a picture's box: its name, its size, or that there is no such file. */
static int paint_picture_text(const Painter *painter, int which, int left, int width, Colors colors) {
    LineBreaker *breaker = &painter->window->breaker;
    PictureLink link;
    char text[82];
    int length, column;
    if (!picture_link(breaker, painter->row->line.start, &link)) return 0;
    if (link.name_length > 78) link.name_length = 78;
    if (link.width_length + link.height_length > 70) return 0;
    if (which == 1) {
        copy_text(breaker, link.sizes, link.width_length, text);
        strcat(text, " x ");
        copy_text(breaker, link.sizes + link.width_length + 1, link.height_length, text + strlen(text));
    } else copy_text(breaker, link.name, link.name_length, text);
    if (which == 2) {
        if (has_picture_file(painter->window->path, text)) return 0;
        strcpy(text, "file not found");
    }
    length = (int)strlen(text) + (which ? 0 : 2);
    if (length > width - 2) { length = width - 2; text[length > (which ? 0 : 2) ? length - (which ? 0 : 2) : 0] = 0; }
    column = left + (width - length) / 2;
    if (!which) {
        fill_page(painter, column, 1, 0x00AB, colors);
        fill_page(painter, column + length - 1, 1, 0x00BB, colors);
        ++column;
    }
    put_bytes(painter, column, (const uint8_t *)text, (unsigned)strlen(text), colors);
    if (which == 1 && length > (int)link.width_length + 1) fill_page(painter, column + (int)link.width_length + 1, 1, 0x00D7, colors);
    return length;
}

/* Draws a row of the box that stands for a picture. */
static void paint_picture(const Painter *painter) {
    const Row *row = painter->row;
    const int left = row->line.left_edge + row->line.moved, width = row->line.picture_width, right = left + width - 1;
    const int is_top = !row->part, is_bottom = row->part == row->line.picture_rows - 1, middle = row->line.picture_rows / 2 - 1;
    const uint16_t *strokes = frame_strokes[0];
    Colors colors = color_for(COLOR_PAGE);
    fill_page(painter, 0, left, ' ', colors);
    clear_behind(painter, right + 1);
    if (row->selected_from < row->selected_to) colors = color_reversed(colors);
    fill_page(painter, left, width, is_top || is_bottom ? strokes[ACROSS] : ' ', colors);
    fill_page(painter, left, 1, strokes[is_top ? TOP_LEFT : is_bottom ? BOTTOM_LEFT : SIDE], colors);
    fill_page(painter, right, 1, strokes[is_top ? TOP_RIGHT : is_bottom ? BOTTOM_RIGHT : SIDE], colors);
    if (!is_top && !is_bottom && row->part >= middle && row->part < middle + 3)
        paint_picture_text(painter, row->part - middle, left, width, colors);
}

/* ---- Rows ---- */

/* Shades a row of a paragraph as far as its frame reaches, sides included. */
static void paint_shading(const Painter *painter, const ParagraphShape *shape) {
    const int page = painter->row->line.page_width;
    int left = shape->border_left < page ? shape->border_left : page - 1, right = page - shape->border_right;
    if (right <= left) right = left + 1;
    if (shape->border_sides & SIDE_LEFT) --left;
    if (shape->border_sides & SIDE_RIGHT) ++right;
    shade_page(painter, left, right, shape->shading);
}

/* Draws a row with text, or an empty one. */
static void paint_text(const Painter *painter, int kind) {
    const Row *row = painter->row;
    const Colors empty = color_for(COLOR_PAGE);
    const int first = row->line.left_edge + row->line.moved;
    int column = 0;
    if (kind == ROW_TEXT) {
        fill_page(painter, 0, first, ' ', empty);
        column = paint_letters(painter);
        if (row->line.last && view_settings.paragraph_marks)
            fill_page(painter, column++, 1, 0x00B6, row->selected_mark ? color_reversed(empty) : empty);
        else if (row->selected_mark) fill_page(painter, column++, 1, ' ', color_reversed(empty));
    }
    clear_behind(painter, column);
}

/* Draws the window's left edge, and clears what is outside the page. */
static void paint_margins(const Window *window, const Row *row, int screen_row, int running) {
    const Colors empty = color_for(COLOR_PAGE);
    const int right = window->text_left + window->text_width;
    if (view_settings.window_borders) screen_letter(screen_row, 0, row->is_empty || !running ? 0x258F : running & 1 ? 'F' : 'H', empty);
    screen_fill(screen_row, view_settings.window_borders != 0, window->text_left - (view_settings.window_borders != 0), ' ', empty);
    screen_fill(screen_row, right, window->width - (view_settings.window_borders || view_settings.vertical_scroll) - right, ' ', empty);
}

/* Draws the parts of a row that belong to its text. */
static void paint_parts(const Painter *painter, const ParagraphShape *shape, int kind) {
    if (kind == ROW_NOTES_RULE) {
        if (painter->is_column) fill_page(painter, 0, painter->page_width, 0x2500, color_for(COLOR_RULE));
        else paint_rule(painter, 0x2500, " Footnotes ", 1, color_for(COLOR_RULE));
        return;
    }
    if (kind == ROW_TEXT && painter->row->line.break_kind) { paint_break(painter); return; }
    if (kind == ROW_PICTURE) paint_picture(painter);
    else if (kind != ROW_BORDER_ABOVE && kind != ROW_BORDER_BELOW) paint_text(painter, kind);
    if (kind != ROW_OUTSIDE && shape->border_sides) paint_frame(painter, shape, kind);
    if (kind == ROW_TEXT) paint_bar_tabs(painter, shape);
    if (kind != ROW_OUTSIDE && shape->shading) paint_shading(painter, shape);
}

void paint_row(Window *window, const Row *row, int screen_row) {
    const int kind = row->is_empty ? ROW_OUTSIDE : row_kind(&row->line, row->part);
    ParagraphShape shape;
    Painter painter;
    memset(&painter, 0, sizeof painter);
    painter.window = window;
    painter.row = row;
    painter.screen_row = screen_row;
    painter.left = window->text_left;
    painter.width = window->text_width;
    painter.first = window->first_column;
    painter.page_width = window->page_width - window->overflow;
    if (row->is_empty) {
        paint_margins(window, row, screen_row, 0);
        screen_fill(screen_row, window->text_left, window->text_width, ' ', color_for(COLOR_PAGE));
        return;
    }
    window->breaker.page = row->page;
    if (row->is_page_rule) {
        char label[16];
        strcpy(label, " page ");
        add_digits(label, row->page);
        strcat(label, " ");
        paint_margins(window, row, screen_row, 0);
        paint_rule(&painter, 0x2500, label, 0, color_for(COLOR_RULE));
        return;
    }
    shape = *paragraph_shape(&window->breaker, row->line.format);
    paint_margins(window, row, screen_row, shape.running);
    paint_parts(&painter, &shape, kind);
}

void paint_column_row(Window *window, const Row *row, int kind, int screen_row, int left, int overflow) {
    const int window_end = window->width - 1; /* The scroll bar's column. */
    ParagraphShape shape;
    Painter painter;
    int right = left + row->line.page_width + 1 + overflow;
    memset(&painter, 0, sizeof painter);
    painter.window = window;
    painter.row = row;
    painter.screen_row = screen_row;
    painter.page_width = row->line.page_width;
    painter.is_column = 1;
    if (right > window_end) right = window_end;
    painter.first = left < 1 ? 1 - left : 0;
    painter.left = left + painter.first;
    painter.width = right - painter.left;
    if (painter.width <= 0) return;
    window->breaker.page = row->page;
    shape = *paragraph_shape(&window->breaker, row->line.format);
    if (painter.left > 1) screen_fill(screen_row, painter.left - 1, 1, ' ', color_for(COLOR_PAGE)); /* For the side of a frame. */
    paint_parts(&painter, &shape, kind);
}
