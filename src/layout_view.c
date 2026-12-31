/* Draws sheets of paper and finds places on them. See layout_view.h. */
#include "layout_view.h"
#include "screen.h"
#include "sheets.h"
#include "view_settings.h"
#include <string.h>

enum { NOTHING_DRAWN = 0 };

/* A row of one column as it stands on the screen. */
typedef struct {
    uint32_t start, next;      /* Its line in the text. */
    uint32_t selected_from, selected_to;
    uint32_t top;              /* The upper edge of its sheet. */
    unsigned format, page;
    int16_t part, row, left, width; /* `row` and `left` are the screen's. */
    int16_t overflow;          /* How far it may run into the margin. */
    uint8_t kind, flags;
    uint8_t is_apart;          /* 1 if the frame that touches this one in the text stands elsewhere. */
    uint8_t is_on_edge;        /* 1 if it stands on the edge of the paper. */
    uint8_t must_draw, is_kept; /* What comparing the two lists says of a new row, and of an old one. */
} Tile;

struct LayoutView {
    Sheets *sheets;
    Tile *tiles, *drawn;       /* What must be on the screen, and what is. */
    size_t count, room, drawn_count, drawn_room;
    uint32_t shown_paper;      /* Stands for the sheets on the screen: see paper_sum(). */
    /* The row with the cursor. */
    SheetPiece cursor;
    unsigned cursor_sheet, page;
    uint32_t cursor_top;       /* The upper edge of its sheet. */
    uint32_t length;           /* Of the text when the rows were drawn. */
};

/* 1 if a row shows some of the text, and not only space or a frame. */
static int shows_letters(const Tile *tile) { return tile->kind == ROW_TEXT || tile->kind == ROW_PICTURE; }

/* The rows from a sheet's upper edge to the next one's. */
static uint32_t rows_of(const Sheet *sheet) { return (uint32_t)(sheet->height + SHEET_GAP); }
/* 1 for the last sheet: no text follows it. */
static int is_last(const Sheet *sheet) { return sheet->after.first.start == 0xFFFFFFFFul; }
/* The window's first column, and the one behind its last: borders and the scroll bar can be switched off. */
static int window_left(void) { return view_settings.window_borders != 0; }
static int window_end(const Window *window) { return window->width - (view_settings.vertical_scroll != 0); }

/* The columns between the window's edges. */
static int window_room(const Window *window) {
    return window->width - window_left() - (view_settings.window_borders || view_settings.vertical_scroll);
}
/* The columns that the text of a section's sheets needs, with its edges. */
static int columns_of(const Window *window, const SheetSection *section) { return section->whole + window->overflow + 2 * SHEET_EDGE; }

/* How far cell 0 of a section's sheets stands from the window's left edge, so that the paper is in the middle. */
static int inset_of(const Window *window, const SheetSection *section) {
    const int columns = columns_of(window, section), widest = window_room(window) - columns - 1;
    int left, right, inset;
    sheet_span(section, window->overflow, &left, &right);
    right = right > columns ? right - columns : 0;
    inset = (window_room(window) - columns + left - right) / 2 - left; /* Where the paper doesn't fit, each margin loses about the same. */
    if (inset > widest) inset = widest;
    return inset < 0 ? 0 : inset;
}

/* How far a section's sheets stand to the right of those that begin farthest to the left. */
static int shift_of(const Window *window, const SheetSection *section) {
    return window_left() + inset_of(window, section) - window->text_left;
}

/* The screen's column of cell 0 of a section's sheets. */
static int origin_of(const Window *window, const SheetSection *section) {
    return window->text_left - window->first_column + shift_of(window, section);
}

/* ---- Beginning and ending ---- */

int layout_begin(Window *window) {
    struct LayoutView *layout = memory_resize(NULL, sizeof *layout);
    if (!layout) return 0;
    memset(layout, 0, sizeof *layout);
    layout->sheets = sheets_begin(&window->editor->document);
    if (!layout->sheets) { memory_free(layout); return 0; }
    layout->length = window->editor->document.length;
    window->layout = layout;
    window->first_row = 0;
    window->first_column = 0;
    return 1;
}

void layout_end(Window *window) {
    struct LayoutView *layout = window->layout;
    if (!layout) return;
    sheets_free(layout->sheets);
    memory_free(layout->tiles);
    memory_free(layout->drawn);
    memory_free(layout);
    window->layout = NULL;
    window->line_left = 0;
    window->first_column = 0;
}

void layout_restart(Window *window) {
    layout_end(window);
    if (!layout_begin(window)) window->message = "There isn't enough memory for Layout view.";
}

void layout_place(Window *window) {
    const Document *document = &window->editor->document;
    const int room = window_room(window);
    SheetSection section;
    uint32_t place = 0;
    int first = room, end = 0; /* The columns that the text of any sheet reaches. */
    do {
        int inset;
        sheet_section(document, place, &section);
        inset = inset_of(window, &section);
        if (inset < first) first = inset;
        if (inset + columns_of(window, &section) > end) end = inset + columns_of(window, &section);
        if (section.until <= place) break;
        place = section.until;
    } while (place < document->length);
    window->page_width = end - first;
    window->text_left = window_left() + first;
    window->text_width = end - first + 1 < room ? end - first + 1 : room;
}

void layout_forget_screen(Window *window) {
    window->layout->drawn_count = 0;
    window->layout->shown_paper = NOTHING_DRAWN;
}

/* The rows that only moved with the text needn't be drawn again. */
void layout_edited(Window *window, uint32_t from, uint32_t behind, int is_typing) {
    struct LayoutView *layout = window->layout;
    const uint32_t length = window->editor->document.length;
    const uint32_t added = length - layout->length;
    const uint32_t old_end = layout->length - behind;
    uint32_t first = from; /* The first place whose line may look different. */
    size_t number;
    /* What stands behind a right or centered tab can go on in the next lines, and moves with them. */
    if (is_typing && paragraph_has_tabs(window, from)) first = window->pages.has_typed ? window->pages.typed_start : 0;
    for (number = 0; number < layout->drawn_count; ++number) {
        Tile *tile = &layout->drawn[number];
        const int is_touched = tile->next >= first && tile->start <= old_end;
        if (is_typing && is_touched && !shows_letters(tile) && tile->start <= from) continue; /* The space above and below a line stays. */
        if (!is_typing || is_touched) tile->kind = 255; /* No row is like this. */
        else if (tile->start > old_end) { tile->start += added; tile->next += added; }
    }
    layout->length = length;
    sheets_edited(layout->sheets, from, behind);
}

/* ---- Finding the cursor ---- */

/* The row that has to be visible together with a row of text: the space and the frame's edge above it, and the paper's. */
static uint32_t top_row(const Sheet *sheet, const SheetPiece *text) {
    int row = text->row, is_found = 1;
    size_t number;
    while (is_found) {
        is_found = 0;
        for (number = 0; number < sheet->count && !is_found; ++number) {
            const SheetPiece *piece = &sheet->pieces[number];
            is_found = piece->start == text->start && piece->part < text->part && piece->left == text->left && piece->row == row - 1;
        }
        if (is_found) --row;
    }
    return sheet->top + (uint32_t)(row == 1 ? 0 : row);
}

void layout_find_cursor(Window *window) {
    struct LayoutView *layout = window->layout;
    Row *row = &window->rows[window->row_count];
    const SheetPiece *piece;
    const Sheet *sheet = sheet_with(layout->sheets, window->cursor, &piece);
    uint32_t top, at;
    window->cursor_row = window->row_count;
    memset(row, 0, sizeof *row);
    if (!sheet || !piece) { /* There is no memory for the sheet. */
        row->line = line_from(&window->breaker, line_containing(&window->breaker, window->cursor));
        window->message = "There isn't enough memory for this page.";
        return;
    }
    layout->cursor = *piece;
    layout->cursor_top = sheet->top;
    layout->cursor_sheet = sheet->index;
    layout->page = row->page = sheet->number;
    window->line_left = piece->left + shift_of(window, &sheet->section);
    top = top_row(sheet, piece);
    row->line = piece_line(layout->sheets, sheet, &layout->cursor);
    window->breaker.page = layout->page;
    if (window->is_scrolled) return;
    at = layout->cursor_top + (uint32_t)layout->cursor.row;
    if (window->first_row > top) window->first_row = top;
    if (at >= window->first_row + (uint32_t)window->row_count) window->first_row = at - (uint32_t)window->row_count + 1;
}

/* 1 if a row is shown: of headers and footers in the text only the breaks among them. */
static int is_shown(const Window *window, const SheetPiece *piece) {
    int byte;
    if (!(piece->flags & PIECE_IS_SOURCE)) return 1;
    byte = text_byte((TextReader *)&window->breaker.text, piece->start);
    return byte == LETTER_BREAK;
}

int layout_shows_cursor_line(const Window *window) {
    return layout_cursor_row(window) >= 0 && is_shown(window, &window->layout->cursor);
}

int layout_cursor_row(const Window *window) {
    const uint32_t row = window->layout->cursor_top + (uint32_t)window->layout->cursor.row;
    return row >= window->first_row && row < window->first_row + (uint32_t)window->row_count ?
        window->text_top + (int)(row - window->first_row) : -1;
}

/* ---- The paper ---- */

/* The surface around the paper is black where that looks different from the page. */
static Colors desk_colors(void) { return color_has_desk() ? DESK_COLORS : color_for(COLOR_PAGE); }

/* Adds a number to a sum that stands for many. */
static uint32_t add_to_sum(uint32_t sum, uint32_t number) { return (sum ^ number) * 16777619ul + 1; }

/* The first visible sheet, or NULL. */
static const Sheet *first_sheet(Window *window) { return sheet_at_row(window->layout->sheets, window->first_row); }

/* The sheet behind another if some of it is visible, or NULL. */
static const Sheet *next_sheet(Window *window, const Sheet *sheet) {
    if (is_last(sheet) || sheet->top + rows_of(sheet) >= window->first_row + (uint32_t)window->row_count) return NULL;
    return sheet_get(window->layout->sheets, sheet->index + 1);
}

/* Draws the page number on the paper's edge. */
static void paint_number(const Window *window, const Sheet *sheet, int screen_row, int left, int right) {
    const SheetSection *section = &sheet->section;
    const int whole = section->whole + window->overflow;
    char text[20] = " ";
    int length, column, cell;
    write_page_number(text + 1, sheet->number, section->number_style);
    length = (int)strlen(text) - 1;
    strcat(text, " ");
    if (section->number_alignment == 3) column = 0;
    else if (section->number_alignment == 2) column = (whole - length) / 2;
    else if (section->number_alignment == 1) column = whole - length;
    else column = (int)(section->number_left * whole / section->text_twips);
    if (column > whole - length) column = whole - length;
    if (column < 0) column = 0;
    column += origin_of(window, section) + SHEET_EDGE - 1;
    for (cell = 0; text[cell]; ++cell)
        if (column + cell >= left && column + cell < right)
            screen_letter(screen_row, column + cell, (unsigned char)text[cell], color_for(COLOR_PAGE));
}

/* Draws the paper's edge as lines, where black can't surround it. */
static void paint_edges(const Window *window, int screen_row, int row, int bottom, int left, int right) {
    const int first = left < 0 ? 0 : left, end = right < window_end(window) ? right : window_end(window);
    if (!row || row == bottom) { screen_fill(screen_row, first, end - first, 0x2500, color_for(COLOR_RULE)); return; }
    if (left >= 0) screen_letter(screen_row, left, 0x2502, color_for(COLOR_RULE));
    if (right - 1 < window_end(window)) screen_letter(screen_row, right - 1, 0x2502, color_for(COLOR_RULE));
}

/* Draws one row of the surface: a sheet's paper without its text, or what is between two sheets. */
static void paint_paper_row(const Window *window, const Sheet *sheet, int row, int screen_row) {
    const int bottom = sheet->height + 1, end = window_end(window);
    int left, right, first, last;
    sheet_span(&sheet->section, window->overflow, &left, &right);
    left += origin_of(window, &sheet->section);
    right += origin_of(window, &sheet->section);
    first = left < 0 ? 0 : left;
    last = right < end ? right : end;
    if (row > bottom) {
        screen_fill(screen_row, 0, end, ' ', color_has_desk() || is_last(sheet) ? desk_colors() : color_for(COLOR_BUTTON));
        return;
    }
    screen_fill(screen_row, 0, first, ' ', desk_colors());
    screen_fill(screen_row, first, last - first, ' ', color_for(COLOR_PAGE));
    screen_fill(screen_row, last, end - last, ' ', desk_colors());
    if (!color_has_desk()) paint_edges(window, screen_row, row, bottom, left, right);
    if (sheet->section.number_place && row == (sheet->section.number_place == 2 ? bottom : 0)) paint_number(window, sheet, screen_row, first, last);
}

/* Draws all paper in view, without text. */
static void paint_paper(Window *window) {
    const Sheet *sheet = first_sheet(window);
    int number;
    for (number = 0; number < window->row_count && sheet; ++number) {
        const uint32_t row = window->first_row + (uint32_t)number;
        if (row >= sheet->top + rows_of(sheet)) {
            const Sheet *next = is_last(sheet) ? NULL : sheet_get(window->layout->sheets, sheet->index + 1);
            if (next) sheet = next;
        }
        paint_paper_row(window, sheet, row - sheet->top > 32000 ? 32000 : (int)(row - sheet->top), window->text_top + number);
    }
}

/* A number that changes when the visible paper does. */
static uint32_t paper_sum(Window *window) {
    const Sheet *sheet = first_sheet(window);
    uint32_t sum = add_to_sum(2166136261ul, window->first_row);
    sum = add_to_sum(sum, (uint32_t)window->overflow);
    for (; sheet; sheet = next_sheet(window, sheet)) {
        const SheetSection *section = &sheet->section;
        sum = add_to_sum(add_to_sum(add_to_sum(sum, sheet->top), (uint32_t)sheet->height), (uint32_t)is_last(sheet));
        sum = add_to_sum(sum, (uint32_t)(origin_of(window, section) + 1000));
        sum = add_to_sum(add_to_sum(sum, (uint32_t)section->paper_width), (uint32_t)(section->left_margin + 1000));
        sum = add_to_sum(add_to_sum(sum, (uint32_t)section->whole), (uint32_t)section->number_place);
        if (section->number_place)
            sum = add_to_sum(add_to_sum(add_to_sum(sum, sheet->number), (uint32_t)section->number_alignment * 8 + (uint32_t)section->number_style), (uint32_t)section->number_left);
    }
    return sum == NOTHING_DRAWN ? 1 : sum;
}

/* ---- The text ---- */

/* 1 if a frame's upper or lower line doesn't stand right below or above the row that comes before or after it in the text. */
static int is_apart(const Sheet *sheet, size_t number) {
    const SheetPiece *piece = &sheet->pieces[number], *other;
    const int step = piece->kind == ROW_BORDER_ABOVE ? -1 : 1;
    if (piece->kind != ROW_BORDER_ABOVE && piece->kind != ROW_BORDER_BELOW) return 0;
    if (step < 0 ? !number : number + 1 == sheet->count) return 1;
    other = piece + step;
    return other->row != piece->row + step || other->left != piece->left || other->width != piece->width;
}

/* Notes the visible rows of a sheet. */
static void add_tiles(Window *window, const Sheet *sheet, uint32_t from, uint32_t to) {
    struct LayoutView *layout = window->layout;
    const int origin = origin_of(window, &sheet->section);
    size_t number;
    for (number = 0; number < sheet->count; ++number) {
        const SheetPiece *piece = &sheet->pieces[number];
        const uint32_t row = sheet->top + (uint32_t)piece->row;
        const int left = origin + piece->left;
        Tile *tile;
        if (row < window->first_row || row >= window->first_row + (uint32_t)window->row_count) continue;
        if (left + piece->width < window_left() || left >= window_end(window) || !is_shown(window, piece)) continue;
        if (!memory_grow((void **)&layout->tiles, &layout->room, layout->count + 1, sizeof *tile)) return;
        tile = &layout->tiles[layout->count++];
        memset(tile, 0, sizeof *tile);
        tile->start = piece->start;
        piece_facts(layout->sheets, sheet, piece, &tile->next, &tile->format);
        tile->part = piece->part;
        tile->row = (int16_t)(window->text_top + (int)(row - window->first_row));
        tile->left = (int16_t)left;
        tile->width = piece->width;
        tile->overflow = (int16_t)(sheet->section.count == 1 ? window->overflow : 0);
        tile->kind = piece->kind;
        tile->flags = piece->flags;
        tile->page = sheet->number;
        tile->is_apart = (uint8_t)is_apart(sheet, number);
        tile->top = sheet->top;
        tile->is_on_edge = !piece->row || piece->row > sheet->height;
        tile->selected_from = from > tile->start ? from : tile->start;
        tile->selected_to = to < tile->next ? to : tile->next;
        if (tile->selected_from >= tile->selected_to || (piece->part && piece->kind != ROW_PICTURE)) tile->selected_from = tile->selected_to = 0;
    }
}

/* 1 if two rows look the same and stand in the same place. Where a line ends matters only for its letters. */
static int is_same_tile(const Tile *one, const Tile *other) {
    return one->start == other->start && (one->next == other->next || !shows_letters(one)) && one->part == other->part && one->row == other->row &&
        one->left == other->left && one->width == other->width && one->format == other->format && one->page == other->page &&
        one->kind == other->kind && one->flags == other->flags && one->is_apart == other->is_apart &&
        one->selected_from == other->selected_from && one->selected_to == other->selected_to;
}

/* 1 if two rows share a cell, with the one on each side that belongs to a frame. */
static int touches(const Tile *one, const Tile *other) {
    return one->row == other->row && one->left - 1 <= other->left + other->width + other->overflow &&
        other->left - 1 <= one->left + one->width + one->overflow;
}

/* Finds a row among those drawn, beginning at a likely place. Returns its number, or their count. */
static size_t find_drawn(const struct LayoutView *layout, const Tile *tile, size_t likely) {
    size_t tried;
    for (tried = 0; tried < layout->drawn_count; ++tried, ++likely) {
        if (likely >= layout->drawn_count) likely = 0;
        if (is_same_tile(&layout->drawn[likely], tile)) return likely;
    }
    return layout->drawn_count;
}

/* Finds the wanted row that is a drawn one in another place, beginning at a likely one. Returns its number, or their count. */
static size_t find_moved(const struct LayoutView *layout, const Tile *old, size_t likely) {
    size_t tried;
    for (tried = 0; tried < layout->count; ++tried, ++likely) {
        const Tile *tile;
        if (likely >= layout->count) likely = 0;
        tile = &layout->tiles[likely];
        if (tile->must_draw && tile->start == old->start && tile->part == old->part && tile->top == old->top && !tile->is_on_edge) {
            Tile moved = *old;
            moved.row = tile->row;
            if (is_same_tile(&moved, tile)) return likely;
        }
    }
    return layout->count;
}

/* Moves drawn rows that stand below each other, the first of which is `first`, on the screen. What stood in their new place is gone.
   Returns 0 if the screen can't do that, or something beside them would be moved too. */
static int move_group(struct LayoutView *layout, const Window *window, size_t first, size_t count, int distance) {
    Tile *const group = &layout->drawn[first];
    const int left = group->left - 1, width = group->width + 2, row = group->row, height = (int)count;
    const int top = distance > 0 ? row : row + distance, bottom = distance > 0 ? row + height + distance : row + height;
    size_t number;
    int empty;
    if (left < window_left() || left + width > window_end(window)) return 0;
    for (number = 0; number < layout->drawn_count; ++number) {
        const Tile *other = &layout->drawn[number];
        if ((number >= first && number < first + count) || other->row < top || other->row >= bottom) continue;
        if (other->left == group->left && other->width == group->width && !other->overflow) continue;
        if (other->left - 1 < left + width && left < other->left + other->width + other->overflow + 1) return 0;
    }
    if (!screen_move_rows(top, left, bottom - top, width, distance)) return 0;
    for (number = 0; number < layout->drawn_count; ++number) {
        Tile *other = &layout->drawn[number];
        if ((number >= first && number < first + count) || other->left != group->left || other->width != group->width) continue;
        if (other->row >= row + distance && other->row < row + distance + height) {
            other->row = -1;
            other->is_kept = 1; /* There is nothing left to clear. */
        }
    }
    for (number = 0; number < count; ++number) {
        group[number].row += (int16_t)distance;
        group[number].is_kept = 1;
    }
    for (empty = row; empty < row + height; ++empty)
        if (empty < row + distance || empty >= row + distance + height) screen_fill(empty, left, width, ' ', color_for(COLOR_PAGE));
    return 1;
}

/* Rows that only went up or down, as those below a new line do, are moved on the screen: finding and drawing them again takes
   a slow PC long. Those that go down are moved from the last one on, so that none is lost. */
static void move_tiles(struct LayoutView *layout, const Window *window) {
    int goes_down;
    for (goes_down = 0; goes_down < 2; ++goes_down) {
        const int step = goes_down ? -1 : 1;
        size_t done = 0, likely = goes_down && layout->count ? layout->count - 1 : 0;
        while (done < layout->drawn_count) {
            const size_t number = goes_down ? layout->drawn_count - 1 - done : done;
            const Tile *old = &layout->drawn[number];
            size_t found, count = 1;
            int distance;
            ++done;
            if (old->is_kept || old->kind == 255 || old->overflow || old->is_on_edge) continue;
            found = find_moved(layout, old, likely);
            if (found == layout->count) continue;
            distance = layout->tiles[found].row - old->row;
            likely = found;
            if (!distance || (distance > 0) != goes_down) continue;
            while (done < layout->drawn_count && (goes_down ? found >= count : found + count < layout->count)) {
                const Tile *next = goes_down ? old - count : old + count;
                if (next->is_kept || next->kind == 255 || next->overflow || next->is_on_edge || next->left != old->left || next->width != old->width || next->row != old->row + step * (int)count) break;
                if (find_moved(layout, next, goes_down ? found - count : found + count) != (goes_down ? found - count : found + count) ||
                    layout->tiles[goes_down ? found - count : found + count].row != next->row + distance) break;
                ++count;
                ++done;
            }
            if (!move_group(layout, window, goes_down ? number + 1 - count : number, count, distance)) continue;
            for (; count; --count) layout->tiles[goes_down ? found + 1 - count : found + count - 1].must_draw = 0;
        }
    }
}

/* Finds out which rows must be drawn, and clears the cells of old ones that are gone. Returns 0 if one of those stood on
   the paper's edge, so that all must be drawn. */
static int compare_tiles(struct LayoutView *layout, const Window *window) {
    size_t number, likely = 0;
    int is_changed = 0;
    for (number = 0; number < layout->count; ++number) {
        const size_t found = find_drawn(layout, &layout->tiles[number], likely);
        layout->tiles[number].must_draw = found == layout->drawn_count;
        if (found == layout->drawn_count) { is_changed = 1; continue; }
        layout->drawn[found].is_kept = 1;
        likely = found + 1;
    }
    if (is_changed) move_tiles(layout, window);
    for (number = 0; number < layout->drawn_count; ++number) {
        const Tile *old = &layout->drawn[number];
        const int left = old->left - 1 < window_left() ? window_left() : old->left - 1;
        const int right = old->left + old->width + 1 > window_end(window) ? window_end(window) : old->left + old->width + 1;
        size_t other;
        if (old->is_kept) continue;
        if (old->is_on_edge) return 0;
        screen_fill(old->row, left, right - left, ' ', color_for(COLOR_PAGE));
        for (other = 0; other < layout->count; ++other) if (touches(old, &layout->tiles[other])) layout->tiles[other].must_draw = 1;
    }
    return 1;
}

/* Draws the rows of a sheet that need it. `number` is that of its first row in the list. Returns that of the next sheet's. */
static size_t paint_tiles(Window *window, const Sheet *sheet, size_t number, uint32_t from, uint32_t to) {
    struct LayoutView *layout = window->layout;
    const int origin = origin_of(window, &sheet->section);
    size_t scan = 0;
    for (; number < layout->count && layout->tiles[number].top == sheet->top; ++number) {
        const Tile *tile = &layout->tiles[number];
        Row row;
        if (!tile->must_draw) continue;
        while (scan < sheet->count && (sheet->pieces[scan].start != tile->start || sheet->pieces[scan].part != tile->part ||
               sheet->pieces[scan].flags != tile->flags || sheet->pieces[scan].left + origin != tile->left)) ++scan;
        if (scan == sheet->count) return number;
        memset(&row, 0, sizeof row);
        row.line = piece_line(layout->sheets, sheet, &sheet->pieces[scan]);
        row.line.page_width = tile->width;
        row.part = tile->part;
        row.page = tile->page;
        row.is_apart = tile->is_apart;
        select_in_row(&row, from, to);
        paint_column_row(window, &row, tile->kind, tile->row, tile->left, tile->overflow);
    }
    return number;
}

void layout_paint(Window *window) {
    struct LayoutView *layout = window->layout;
    const uint32_t paper = paper_sum(window);
    const Sheet *sheet;
    uint32_t from, to;
    size_t number;
    int is_all = paper != layout->shown_paper;
    selection_range(window, &from, &to);
    layout->count = 0;
    for (sheet = first_sheet(window); sheet; sheet = next_sheet(window, sheet)) add_tiles(window, sheet, from, to);
    if (is_all || !compare_tiles(layout, window)) {
        is_all = 1;
        paint_paper(window);
        for (number = 0; number < layout->count; ++number) layout->tiles[number].must_draw = 1;
    }
    for (number = 0, sheet = first_sheet(window); sheet; sheet = next_sheet(window, sheet)) number = paint_tiles(window, sheet, number, from, to);
    layout->shown_paper = paper;
    sheets_expect_edit(layout->sheets, layout->cursor_sheet, window->cursor);
    { /* What is wanted now is what is drawn the next time. */
        Tile *const tiles = layout->tiles;
        const size_t room = layout->room;
        layout->tiles = layout->drawn;
        layout->room = layout->drawn_room;
        layout->drawn = tiles;
        layout->drawn_room = room;
        layout->drawn_count = layout->count;
        layout->count = 0;
    }
}

/* ---- The bars ---- */

/* How many rows there are, as far as is known. */
static uint32_t all_rows(Window *window) {
    const Sheet *sheet = first_sheet(window);
    uint32_t until, known;
    if (!sheet) return 1;
    until = sheet->top + rows_of(sheet);
    known = sheets_known(window->layout->sheets) * rows_of(sheet);
    return known > until ? known : until;
}

void layout_paint_scroll_bar(Window *window) {
    int length;
    const int offset = find_thumb(all_rows(window), (uint32_t)window->row_count, window->first_row, window->row_count - 2, &length);
    paint_thumb(window, offset, length);
}

void layout_paint_status(Window *window, int column) {
    enum { PLACE_WIDTH = 41 };
    struct LayoutView *layout = window->layout;
    const unsigned known = sheets_known(layout->sheets), total = known > layout->page ? known : layout->page;
    char text[64];
    if (!window->has_status_bar) return;
    if (column == window->shown_column && layout->page == window->shown_page && total == window->shown_total &&
        layout->cursor.row == (int)window->shown_page_line) return;
    strcpy(text, "Page ");
    add_digits(text, layout->page);
    strcat(text, " of ");
    add_digits(text, total);
    strcat(text, "   Line ");
    add_digits(text, (unsigned)layout->cursor.row);
    strcat(text, "   Col ");
    add_digits(text, (unsigned)column + 1);
    strcat(text, "   Layout");
    while (strlen(text) < PLACE_WIDTH) strcat(text, " ");
    screen_write(window->status_row, 1, text, strlen(text) < 43 ? strlen(text) : 42, color_for(COLOR_STATUS));
    window->shown_page = layout->page;
    window->shown_total = total;
    window->shown_page_line = (unsigned)layout->cursor.row;
    window->shown_column = column;
}

/* ---- Moving ---- */

/* Compares two rows of a sheet in reading order: group of columns, column, row. Negative if the first comes first. */
static int compare_pieces(struct LayoutView *layout, const SheetPiece *one, const SheetPiece *other) {
    const SheetSection *section;
    int column, other_column;
    if (one->band != other->band) return one->band < other->band ? -1 : 1;
    section = sheets_section(layout->sheets, one->start);
    column = (one->left - SHEET_EDGE) / (section->width + section->gap);
    section = sheets_section(layout->sheets, other->start);
    other_column = (other->left - SHEET_EDGE) / (section->width + section->gap);
    if (column != other_column) return column < other_column ? -1 : 1;
    if (one->row != other->row) return one->row < other->row ? -1 : 1;
    return one->left < other->left ? -1 : one->left > other->left;
}

/* 1 if the cursor can stand in a row. */
static int takes_cursor(const SheetPiece *piece) { return (piece->flags & (PIECE_HAS_TEXT | PIECE_IS_COPY)) == PIECE_HAS_TEXT; }

/* The next row before or behind another in reading order; without another, the last or first one. NULL if there is none. */
static const SheetPiece *neighbor(struct LayoutView *layout, const Sheet *sheet, const SheetPiece *from, int is_up) {
    const SheetPiece *best = NULL;
    size_t number;
    for (number = 0; number < sheet->count; ++number) {
        const SheetPiece *piece = &sheet->pieces[number];
        if (!takes_cursor(piece)) continue;
        if (from && (is_up ? compare_pieces(layout, piece, from) >= 0 : compare_pieces(layout, piece, from) <= 0)) continue;
        if (!best || (is_up ? compare_pieces(layout, piece, best) > 0 : compare_pieces(layout, piece, best) < 0)) best = piece;
    }
    return best;
}

/* Puts the cursor in a row, at the column it wants to be in. */
static void go_to_piece(Window *window, const Sheet *sheet, const SheetPiece *piece, int column) {
    const SheetPiece target = *piece;
    const TextLine line = piece_line(window->layout->sheets, sheet, &target);
    window->breaker.page = sheet->number;
    window->cursor = place_at_column(window, &line, column);
}

/* Moves the cursor to the row above or below, if need be on another sheet. */
void layout_move_by_line(Window *window, int is_up) {
    struct LayoutView *layout = window->layout;
    unsigned index = layout->cursor_sheet;
    const Sheet *sheet = sheet_get(layout->sheets, index);
    const SheetPiece *piece = sheet ? neighbor(layout, sheet, &layout->cursor, is_up) : NULL;
    while (sheet && !piece) {
        if (is_up ? !index : is_last(sheet)) return;
        index += is_up ? -1u : 1u;
        sheet = sheet_get(layout->sheets, index);
        if (sheet) piece = neighbor(layout, sheet, NULL, is_up);
    }
    if (piece) go_to_piece(window, sheet, piece, window->wanted_column);
}

/* The last row that can be the first visible one, as far as it is known near a row. */
static uint32_t last_first_row(Window *window, uint32_t wanted) {
    const Sheet *sheet = sheet_at_row(window->layout->sheets, wanted + (uint32_t)window->row_count);
    uint32_t until;
    if (!sheet || !is_last(sheet)) return 0xFFFFFFFFul;
    until = sheet->top + rows_of(sheet);
    return until > (uint32_t)window->row_count ? until - (uint32_t)window->row_count : 0;
}

/* Moves the sheets by some rows, as far as there are any. */
static void move_sheets(Window *window, int rows) {
    if (rows < 0) window->first_row = window->first_row > (uint32_t)-rows ? window->first_row - (uint32_t)-rows : 0;
    else {
        const uint32_t wanted = window->first_row + (uint32_t)rows, last = last_first_row(window, wanted);
        if (window->first_row < last) window->first_row = wanted < last ? wanted : last;
    }
}

int layout_overflow(Window *window) {
    const Sheet *sheet;
    for (sheet = first_sheet(window); sheet; ) sheet = next_sheet(window, sheet); /* Those in view get known. */
    return sheets_overflow(window->layout->sheets);
}

/* The visible row of text nearest to a row of the document, in the cursor's column if possible. */
static const SheetPiece *nearest_piece(Window *window, uint32_t row, const Sheet **found) {
    const struct LayoutView *layout = window->layout;
    const uint32_t behind = window->first_row + (uint32_t)window->row_count;
    const SheetPiece *best = NULL;
    const Sheet *sheet;
    long best_distance = 0;
    size_t number;
    for (sheet = first_sheet(window); sheet; sheet = next_sheet(window, sheet)) {
        for (number = 0; number < sheet->count; ++number) {
            const SheetPiece *piece = &sheet->pieces[number];
            const uint32_t at = sheet->top + (uint32_t)piece->row;
            const int aside = piece->left - layout->cursor.left;
            const long distance = (long)(at > row ? at - row : row - at) * 4096 + (aside < 0 ? -aside : aside);
            if (!takes_cursor(piece) || at < window->first_row || at >= behind || (best && distance >= best_distance)) continue;
            best = piece;
            best_distance = distance;
            *found = sheet;
        }
    }
    return best;
}

/* As in Draft view the text moves by a screen, of which two rows stay visible, and the cursor stays where it is on the
   screen. Screens without any text, as on a sheet that is mostly empty, are passed over: the cursor can't stand there. */
void layout_move_by_screen(Window *window, int is_up) {
    enum { ROWS_KEPT = 2 };
    const uint32_t old = window->first_row, at = window->layout->cursor_top + (uint32_t)window->layout->cursor.row;
    const int rows = is_up ? ROWS_KEPT - window->row_count : window->row_count - ROWS_KEPT;
    const SheetPiece *piece = NULL;
    const Sheet *sheet = NULL;
    uint32_t row = at > old ? at - old : 0, before;
    do {
        before = window->first_row;
        move_sheets(window, rows);
        if (window->first_row != before) piece = nearest_piece(window, window->first_row + row, &sheet);
    } while (!piece && window->first_row != before);
    if (!piece) { /* There is no more text that way, so the cursor goes to the last of what is in view. */
        window->first_row = old;
        row = is_up ? 0 : (uint32_t)window->row_count - 1;
        piece = nearest_piece(window, old + row, &sheet);
    }
    if (piece) go_to_piece(window, sheet, piece, window->wanted_column);
}

/* Moves the sheets by some rows. The cursor stays where it is in the text. */
void layout_scroll(Window *window, int rows) {
    begin_scrolling(window);
    move_sheets(window, rows);
}

/* Shows the part of the document that the scroll bar's thumb was dragged to. */
void layout_scroll_to_thumb(Window *window, int thumb) {
    const uint32_t total = all_rows(window), travel = (uint32_t)(window->row_count - 2 - window->shown_thumb_length);
    const uint32_t hidden = total > (uint32_t)window->row_count ? total - (uint32_t)window->row_count : 0;
    begin_scrolling(window);
    if (!travel) return;
    window->first_row = (uint32_t)thumb >= travel ? hidden : hidden / travel * (uint32_t)thumb + hidden % travel * (uint32_t)thumb / travel;
    move_sheets(window, 0);
}

/* The column of text under the mouse counts first, and then the nearest row in it. */
uint32_t layout_place_under_mouse(Window *window) {
    int column, number = mouse.row - window->text_top;
    const SheetPiece *best = NULL;
    const Sheet *sheet;
    uint32_t row, best_distance = 0, kept = window->cursor, place;
    size_t scan;
    if (number < 0) number = 0;
    if (number >= window->row_count) number = window->row_count - 1;
    row = window->first_row + (uint32_t)number;
    sheet = sheet_at_row(window->layout->sheets, row);
    if (!sheet) return window->cursor;
    column = mouse.column - origin_of(window, &sheet->section);
    for (scan = 0; scan < sheet->count; ++scan) {
        const SheetPiece *piece = &sheet->pieces[scan];
        const uint32_t at = sheet->top + (uint32_t)piece->row;
        const int aside = column < piece->left ? piece->left - column : column - piece->left - piece->width;
        const uint32_t distance = (uint32_t)(aside > 0 ? aside : 0) * 100000ul + (at > row ? at - row : row - at);
        if ((!(piece->flags & PIECE_HAS_TEXT) && piece->kind != ROW_PICTURE) || !is_shown(window, piece) || (best && distance >= best_distance)) continue;
        best = piece;
        best_distance = distance;
    }
    if (!best) return window->cursor;
    go_to_piece(window, sheet, best, column > best->left ? column - best->left : 0);
    place = window->cursor;
    window->cursor = kept;
    return place;
}

int layout_is_counted(const Window *window) { return sheets_all_certain(window->layout->sheets); }

int layout_count(Window *window) {
    const int is_done = sheets_settle(window->layout->sheets, screen_key_waiting);
    sheets_expect_edit(window->layout->sheets, window->layout->cursor_sheet, window->cursor);
    return is_done;
}

Sheets *layout_sheets(Window *window) { return window->layout->sheets; }
