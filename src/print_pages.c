/* Turns the sheets of Layout view into printed pages, as described in print_pages.h: both use the same line and page breaks. */
#include "print_pages.h"
#include "codepage.h"
#include "memory.h"
#include "paper_lines.h"
#include "paragraph_extras.h"
#include "printer.h"
#include "properties.h"
#include "sheets.h"
#include "styles.h"
#include <string.h>

enum { HALF_CELL = PRINT_CELL / 2, NUMBER_HALF_POINTS = 24, MOST_ROWS_NOTED = 608, NAME_ROOM = 82 };

struct PrintPages {
    Sheets *sheets;
    int unit;              /* Twips in a column of the sheets: 1 if letters have their own widths. */
    int (*must_stop)(void); /* Asked at every row, */
    int is_stopped;        /* and 1 once that gave up. */
    const PrintOutput *output;
    const Sheet *sheet;    /* The page being handed over, */
    const SheetPiece *piece; /* a row on it, */
    TextLine line;         /* the line that belongs to, */
    ParagraphShape shape;  /* and its paragraph's. */
    int left, width;       /* Where the row's column 0 is on the paper, and its columns. */
    int32_t top;
    int border_left, border_right; /* The columns between the frame's sides. */
    PrintRun run;          /* The letters collected until now. */
    uint16_t letters[MOST_RUN_LETTERS];
    char name[NAME_ROOM];  /* Of a picture. */
    PrintRun number;       /* The page number, */
    uint8_t taken[MOST_ROWS_NOTED / 8]; /* and the rows where something is in its way. */
};

/* What breaks the lines of the pages. */
static LineBreaker *breaker_of(PrintPages *pages) { return sheets_breaker(pages->sheets); }
/* How page numbers look. */
static const PrintLook usual_look = {0, 0, 0, 0, 0, 0, NUMBER_HALF_POINTS};
/* A measurement in the units that lines are broken in. */
static int in_units(const PrintPages *pages, int32_t twips) { return (int)((twips + pages->unit / 2) / pages->unit); }

/* ---- Runs ---- */

/* Hands over the letters collected until now. */
static void flush(PrintPages *pages) {
    if (pages->run.count && pages->output->run) pages->output->run(pages->output->context, &pages->run);
    pages->run.count = 0;
}

/* 1 if two looks are the same. */
static int same_look(const PrintLook *one, const PrintLook *other) { return !memcmp(one, other, sizeof *one); }

/* Adds a letter that takes the room from one place to another. Letters that don't look the same, or have a gap between them, get a run each. */
static void add_letter(PrintPages *pages, int32_t left, int32_t width, uint32_t letter, const PrintLook *look) {
    PrintRun *run = &pages->run;
    if (run->count && (run->count == MOST_RUN_LETTERS || !same_look(look, &run->look) || run->left + run->width != left)) flush(pages);
    if (!run->count) {
        run->left = left;
        run->top = pages->top;
        run->width = 0;
        run->advance = pages->unit == 1 ? 0 : PRINT_CELL;
        run->letters = pages->letters;
        run->look = *look;
    }
    pages->letters[run->count++] = (uint16_t)letter;
    run->width += width;
}

/* Hands over some equal letters, or box-drawing ones, that stand `advance` apart. */
static void add_same(PrintPages *pages, int32_t left, int32_t width, int advance, int count, uint32_t letter, const PrintLook *look) {
    PrintRun *run = &pages->run;
    flush(pages);
    while (count > 0) {
        const int part = count < MOST_RUN_LETTERS ? count : MOST_RUN_LETTERS;
        const int32_t part_width = part == count ? width : width * part / count;
        run->left = left;
        run->top = pages->top;
        run->width = part_width;
        run->advance = advance;
        run->letters = pages->letters;
        run->look = *look;
        for (run->count = 0; run->count < part; ++run->count) pages->letters[run->count] = (uint16_t)letter;
        flush(pages);
        left += part_width;
        width -= part_width;
        count -= part;
    }
}

/* Adds one stroke of a frame around its middle. */
static void add_stroke(PrintPages *pages, int32_t middle, uint32_t stroke, const PrintLook *look) {
    add_same(pages, middle - HALF_CELL, PRINT_CELL, PRINT_CELL, 1, stroke, look);
}

/* Adds a rule that is stretched between two points. */
static void add_rule(PrintPages *pages, int32_t left, int32_t right, uint32_t stroke, const PrintLook *look) {
    int count;
    if (right <= left) return;
    count = (int)((right - left + HALF_CELL) / PRINT_CELL);
    if (count < 1) count = 1;
    add_same(pages, left, right - left, (int)((right - left) / count), count, stroke, look);
}

/* ---- Frames ---- */

/* In the order: across, side, the four corners, joints with a table's lines, and those with another row of it. */
enum { ACROSS, SIDE, TOP_LEFT, TOP_RIGHT, BOTTOM_LEFT, BOTTOM_RIGHT, JOINS_BELOW, JOINS_ABOVE, JOINS_LEFT, JOINS_RIGHT, CROSSES, STROKES };

/* The box-drawing letters of a kind of border. */
static const uint16_t *strokes_of(int style) {
    static const uint16_t strokes[3][STROKES] = {
        {0x2500, 0x2502, 0x250C, 0x2510, 0x2514, 0x2518, 0x252C, 0x2534, 0x251C, 0x2524, 0x253C},
        {0x2550, 0x2551, 0x2554, 0x2557, 0x255A, 0x255D, 0x2564, 0x2567, 0x2560, 0x2563, 0x256A},
        {0x2501, 0x2503, 0x250F, 0x2513, 0x2517, 0x251B, 0x2533, 0x253B, 0x2523, 0x252B, 0x254B}
    };
    return strokes[style == BORDER_DOUBLE ? 1 : style == BORDER_SOLID ? 2 : 0];
}

/* 1 if a paragraph has a table's line in a column. */
static int has_bar(const ParagraphShape *shape, int column) {
    int number;
    for (number = 0; number < shape->tab_count; ++number)
        if (shape->tabs[number].kind == TAB_BAR && shape->tabs[number].column == column) return 1;
    return 0;
}

/* 1 if a table's line in a column stands inside the frame. */
static int is_inside(const PrintPages *pages, int column) {
    return (pages->unit == 1 ? column > pages->border_left : column >= pages->border_left) && column < pages->border_right;
}

/* Where a column of the row is on the paper; a table's line runs through the middle of its cell. */
static int32_t twips_of(const PrintPages *pages, int column) { return ((int32_t)pages->left + column) * pages->unit; }
/* The middle of such a cell. */
static int32_t bar_middle(const PrintPages *pages, int column) { return twips_of(pages, column) + (pages->unit == 1 ? 0 : HALF_CELL); }

/* The paragraph whose frame touches this one's upper or lower line, if the next row of it stands right there on the page; or NULL. */
static const ParagraphShape *touching_frame(PrintPages *pages, int is_top) {
    const unsigned meets = is_top ? pages->line.meets_above : pages->line.meets_below;
    const SheetPiece *other = pages->piece + (is_top ? -1 : 1);
    if (!meets || other < pages->sheet->pieces || other >= pages->sheet->pieces + pages->sheet->count) return NULL;
    if (other->row != pages->piece->row + (is_top ? -1 : 1) || other->left != pages->piece->left) return NULL;
    return paragraph_shape(breaker_of(pages), meets - 1);
}

/* Adds a frame's upper or lower line. A table's lines join it, and so do those of the row of a table that touches it. */
static void add_border_line(PrintPages *pages, int is_top, const PrintLook *look) {
    const uint16_t *strokes = strokes_of(pages->shape.border_style);
    const ParagraphShape *other = touching_frame(pages, is_top);
    const int sides = pages->shape.border_sides, others = other ? other->border_sides : 0;
    const int32_t from = twips_of(pages, pages->border_left) - (sides & SIDE_LEFT ? HALF_CELL : 0);
    const int32_t to = twips_of(pages, pages->border_right) + (sides & SIDE_RIGHT ? HALF_CELL : 0);
    int number;
    add_rule(pages, from, to, strokes[ACROSS], look);
    for (number = 0; number < pages->shape.tab_count; ++number) {
        const ScreenTab *tab = &pages->shape.tabs[number];
        if (tab->kind != TAB_BAR || !is_inside(pages, tab->column)) continue;
        add_stroke(pages, bar_middle(pages, tab->column),
                   strokes[other && has_bar(other, tab->column) ? CROSSES : is_top ? JOINS_BELOW : JOINS_ABOVE], look);
    }
    for (number = 0; other && number < other->tab_count; ++number) {
        const ScreenTab *tab = &other->tabs[number];
        if (tab->kind == TAB_BAR && is_inside(pages, tab->column) && !has_bar(&pages->shape, tab->column))
            add_stroke(pages, bar_middle(pages, tab->column), strokes[is_top ? JOINS_ABOVE : JOINS_BELOW], look);
    }
    if (sides & SIDE_LEFT) add_stroke(pages, from, strokes[others & SIDE_LEFT ? JOINS_LEFT : is_top ? TOP_LEFT : BOTTOM_LEFT], look);
    if (sides & SIDE_RIGHT) add_stroke(pages, to, strokes[others & SIDE_RIGHT ? JOINS_RIGHT : is_top ? TOP_RIGHT : BOTTOM_RIGHT], look);
}

/* Adds the parts of the paragraph's frame that belong in the row. Returns 1 if there is nothing else in it. */
static int add_frame(PrintPages *pages) {
    const int kind = pages->piece->kind;
    const uint16_t *strokes = strokes_of(pages->shape.border_style);
    PrintLook look = usual_look;
    look.bold = pages->shape.border_style == BORDER_BOLD;
    if (kind == ROW_OUTSIDE) return 1;
    if (kind == ROW_BORDER_ABOVE || kind == ROW_BORDER_BELOW) { add_border_line(pages, kind == ROW_BORDER_ABOVE, &look); return 1; }
    if (pages->shape.border_sides & SIDE_LEFT) add_stroke(pages, twips_of(pages, pages->border_left) - HALF_CELL, strokes[SIDE], &look);
    if (pages->shape.border_sides & SIDE_RIGHT) add_stroke(pages, twips_of(pages, pages->border_right) + HALF_CELL, strokes[SIDE], &look);
    return kind == ROW_BLANK;
}

/* ---- Pictures ---- */

/* The width of a letter in the usual look. */
static int usual_width(const PrintPages *pages, int letter) {
    return pages->unit == 1 ? printer_letter_width(0, 0, 0, NUMBER_HALF_POINTS, (uint32_t)letter) : PRINT_CELL;
}

/* Copies a stretch of the document's text, as much as there is room for. */
static void copy_text(PrintPages *pages, uint32_t place, unsigned length) {
    char *name = pages->name + strlen(pages->name);
    for (; length && name < pages->name + NAME_ROOM - 1; --length) *name++ = (char)text_byte(&breaker_of(pages)->text, place++);
    *name = 0;
}

/* Finds the picture's name, or its size. */
static int read_picture_text(PrintPages *pages, int is_size) {
    PictureLink link;
    if (!picture_link(breaker_of(pages), pages->line.start, &link)) return 0;
    *pages->name = 0;
    if (!is_size) { copy_text(pages, link.name, link.name_length); return 1; }
    copy_text(pages, link.sizes, link.width_length);
    copy_text(pages, link.sizes + link.width_length, 0);
    if (strlen(pages->name) + 4 < NAME_ROOM) strcat(pages->name, " x ");
    copy_text(pages, link.sizes + link.width_length + 1, link.height_length);
    return 1;
}

/* Writes the name or the size in the middle of a picture's box. */
static void add_picture_label(PrintPages *pages, int is_size, int32_t from, int32_t to) {
    int32_t width = 0, left;
    int length = 0, letter;
    if (!read_picture_text(pages, is_size)) return;
    for (; pages->name[length]; ++length) {
        const int next = usual_width(pages, (uint8_t)pages->name[length]);
        if (width + next > to - from - PRINT_CELL) break;
        width += next;
    }
    left = pages->unit == 1 ? from + (to - from - width) / 2 : (from + HALF_CELL + (to - from - PRINT_CELL - width) / 2 / PRINT_CELL * PRINT_CELL);
    for (letter = 0; letter < length; ++letter) {
        const int shown = (uint8_t)pages->name[letter], next = usual_width(pages, shown);
        const int is_cross = is_size && shown == 'x' && letter && pages->name[letter - 1] == ' ';
        add_letter(pages, left, next, is_cross ? 0xD7 : letter_from_byte((uint8_t)shown, breaker_of(pages)->text.document->code_page), &usual_look);
        left += next;
    }
    flush(pages);
}

/* Adds a row of the box that stands for a picture. Its strokes are on the picture's edges. */
static void add_picture_row(PrintPages *pages) {
    const uint16_t *strokes = strokes_of(BORDER_SINGLE);
    const int part = pages->piece->part, middle = pages->line.picture_rows / 2 - 1;
    const int is_top = !part, is_bottom = part == pages->line.picture_rows - 1;
    const int32_t from = twips_of(pages, pages->line.left_edge + pages->line.moved) + HALF_CELL;
    const int32_t to = from + (int32_t)pages->line.picture_width * pages->unit - PRINT_CELL;
    if (is_top || is_bottom) add_rule(pages, from, to, strokes[ACROSS], &usual_look);
    add_stroke(pages, from, strokes[is_top ? TOP_LEFT : is_bottom ? BOTTOM_LEFT : SIDE], &usual_look);
    add_stroke(pages, to, strokes[is_top ? TOP_RIGHT : is_bottom ? BOTTOM_RIGHT : SIDE], &usual_look);
    if (!is_top && !is_bottom && (part == middle || part == middle + 1)) add_picture_label(pages, part != middle, from, to);
}

/* Hands over the picture itself, to be shown over its box. */
static void hand_over_picture(PrintPages *pages) {
    PrintPicture picture;
    if (pages->piece->kind != ROW_PICTURE || !pages->output->picture || !read_picture_text(pages, 0)) return;
    picture.left = twips_of(pages, pages->line.left_edge + pages->line.moved);
    picture.top = pages->top;
    picture.width = (int32_t)pages->line.picture_width * pages->unit;
    picture.part = pages->piece->part;
    picture.parts = pages->line.picture_rows;
    picture.name = pages->name;
    pages->output->picture(pages->output->context, &picture);
}

/* ---- Words ---- */

/* How a letter prints. Returns 1 if small letters become capitals. */
static int read_look(PrintPages *pages, uint32_t place, PrintLook *look) {
    size_t length;
    const PaperLook *paper = paper_look(breaker_of(pages), place);
    const int capitals = paper->capitals || paper->small_capitals;
    const Document *document = breaker_of(pages)->text.document;
    const uint8_t *bytes = format_bytes(LETTER_FORMATS,
        shown_letters(document->shown_sheet, letter_format_at(&breaker_of(pages)->text, place, NULL), pages->line.format), &length);
    memset(look, 0, sizeof *look);
    look->bold = paper->bold;
    look->italic = paper->italic;
    look->strike = letter_property(bytes, length, STRIKE) != 0;
    look->underlines = (uint8_t)(letter_property(bytes, length, DOUBLE_UNDERLINE) ? 2 : letter_property(bytes, length, UNDERLINE) ? 1 : 0);
    look->baseline = (int8_t)letter_property(bytes, length, RAISED_HALF_POINTS);
    look->font = (uint8_t)paper->font;
    look->half_points = (uint8_t)paper->half_points;
    return capitals;
}

/* The letter that fills a tab's width. */
static int tab_leader(const PrintPages *pages, int from, int to) {
    static const char leaders[] = " .-_";
    int number;
    for (number = 0; number < pages->shape.tab_count; ++number) {
        const ScreenTab *tab = &pages->shape.tabs[number];
        if (tab->kind == TAB_BAR || tab->column <= from) continue;
        return tab->column >= to ? leaders[tab->leader] : ' ';
    }
    return ' ';
}

/* Adds a space or a tab. With real widths, only its leader and the lines under or through it leave ink. */
static void add_gap(PrintPages *pages, uint32_t place, int letter, int from, int to, const PrintLook *look) {
    const int leader = letter == LETTER_TAB ? tab_leader(pages, from, to) : ' ';
    const int32_t left = twips_of(pages, from), right = twips_of(pages, to);
    if (pages->unit != 1) {
        for (; from < to; ++from) add_letter(pages, twips_of(pages, from), PRINT_CELL, (uint32_t)leader, look);
        return;
    }
    flush(pages);
    if (leader != ' ') { /* As many as fit, ending at the stop so that they line up. */
        const int width = paper_letter_width(breaker_of(pages), place, leader);
        const int count = (int)((right - left) / width);
        if (count) add_same(pages, right - (int32_t)count * width, (int32_t)count * width, 0, count, (uint32_t)leader, look);
    } else if (look->underlines || look->strike) add_same(pages, left, right - left, 0, 1, ' ', look);
}

/* Adds what a letter stands for: a page's or a note's number, the date or the time. */
static void add_field(PrintPages *pages, uint32_t place, const char *value, int from, const PrintLook *look) {
    char text[20];
    const char *letter = text;
    strcpy(text, value); /* Measuring its letters could change it. */
    for (; *letter; ++letter) {
        const int width = pages->unit == 1 ? paper_letter_width(breaker_of(pages), place, *letter) : 1;
        add_letter(pages, twips_of(pages, from), (int32_t)width * pages->unit, (uint8_t)*letter, look);
        from += width;
    }
}

/* Adds a line's letters. */
static void add_words(PrintPages *pages) {
    LineBreaker *breaker = breaker_of(pages);
    const TextLine *line = &pages->line;
    uint32_t place = line->start, end = line->end, look_until = 0;
    PrintLook look = usual_look;
    LineWalk walk;
    int letter, capitals = 0;
    /* Spaces that the line was wrapped at hang past the edge and leave no ink. */
    while (end > place && ((letter = text_byte(&breaker->text, end - 1)) == ' ' || paper_leaves_out(breaker, end - 1, letter))) --end;
    walk_begin(&walk, line);
    for (; place < end; ++place) {
        const int from = WALK_COLUMN(&walk);
        int to;
        const char *value;
        PrintLook own;
        letter = text_byte(&breaker->text, place);
        if (paper_leaves_out(breaker, place, letter)) continue;
        to = walk_letter(breaker, &walk, place, letter);
        if (place >= look_until) {
            capitals = read_look(pages, place, &look);
            look_until = paper_look(breaker, place)->until;
        }
        value = field_value(breaker, place, letter);
        if (value) { add_field(pages, place, value, from, &look); continue; }
        if (letter == ' ' || letter == LETTER_TAB) { add_gap(pages, place, letter, from, to, &look); continue; }
        if (letter < ' ' || letter == 127) { /* Line ends and other marks leave no ink. */
            if (pages->unit != 1) add_gap(pages, place, ' ', from, to, &look);
            continue;
        }
        own = look;
        if (capitals && letter >= 'a' && letter <= 'z') {
            letter -= 'a' - 'A';
            if (pages->unit == 1 && paper_look(breaker, place)->small_capitals) own.half_points = (uint8_t)small_capital_size(look.half_points);
        }
        add_letter(pages, twips_of(pages, from), ((int32_t)to - from) * pages->unit,
                   letter_from_byte((uint8_t)letter, breaker->text.document->code_page), &own);
    }
    flush(pages);
}

/* ---- Rows ---- */

/* 1 if a header or footer is measured from the edge of the paper. */
static int is_from_edge(PrintPages *pages) {
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,
        shown_paragraph(breaker_of(pages)->text.document->shown_sheet, pages->line.format), &length);
    return paragraph_extra(bytes, length, CHANGE_HEADER, HEADER_FROM_EDGE) != 0;
}

/* Rows of the paper above a sheet's row 0. Layout view shows only one row of the top margin where that is empty. */
static int hidden_margin(const Sheet *sheet) { return sheet->body_top == 1 ? sheet->section.top_margin - 1 : 0; }

/* 1 if a line is in the part of the page that is asked for. */
static int is_wanted(const PrintOutput *output, int32_t top) { return !output->until || (top < output->until && top + PRINT_ROW > output->from); }

/* Prepares for handing over a row. Returns 0 if nothing of it is printed. */
static int begin_row(PrintPages *pages, const SheetPiece *piece) {
    const Sheet *sheet = pages->sheet;
    const int row = piece->row + hidden_margin(sheet);
    int right;
    if ((piece->flags & PIECE_IS_SOURCE) || row < 0) return 0;
    pages->piece = piece;
    pages->line = piece_line(pages->sheets, sheet, piece);
    if (pages->line.break_kind && !piece->part) return 0;
    pages->shape = *paragraph_shape(breaker_of(pages), pages->line.format);
    pages->top = (int32_t)row * PRINT_ROW;
    pages->left = (piece->flags & PIECE_IS_COPY) && is_from_edge(pages) ? 0 : piece->left - SHEET_EDGE + in_units(pages, sheet->section.left_twips);
    pages->width = piece->width;
    pages->border_left = pages->shape.border_left < pages->width ? pages->shape.border_left : pages->width - 1;
    if (pages->border_left < 0) pages->border_left = 0;
    right = pages->width - pages->shape.border_right;
    pages->border_right = right > pages->border_left ? right : pages->border_left + 1;
    return 1;
}

/* Hands over the gray area behind a row. It reaches to the frame's lines, which run through the middle of their cells. */
static void hand_over_shade(PrintPages *pages) {
    const int kind = pages->piece->kind, sides = pages->shape.border_sides, is_line = kind == ROW_BORDER_ABOVE || kind == ROW_BORDER_BELOW;
    PrintShade shade;
    if (!pages->shape.shading || kind == ROW_OUTSIDE || kind == ROW_NOTES_RULE || !pages->output->shade) return;
    shade.left = twips_of(pages, pages->border_left) - (sides & SIDE_LEFT ? HALF_CELL : 0);
    shade.width = twips_of(pages, pages->border_right) + (sides & SIDE_RIGHT ? HALF_CELL : 0) - shade.left;
    shade.top = pages->top + (kind == ROW_BORDER_ABOVE ? PRINT_ROW / 2 : 0);
    shade.height = is_line ? PRINT_ROW / 2 : PRINT_ROW;
    shade.percent = pages->shape.shading;
    pages->output->shade(pages->output->context, &shade);
}

/* Hands over the letters and lines of a row. */
static void hand_over_letters(PrintPages *pages) {
    int number;
    if (pages->piece->kind == ROW_NOTES_RULE) {
        add_rule(pages, twips_of(pages, 0), twips_of(pages, 0) + (int32_t)pages->piece->width * pages->unit, 0x2500, &usual_look);
        return;
    }
    if (add_frame(pages)) return;
    if (pages->piece->kind == ROW_PICTURE) { add_picture_row(pages); return; }
    add_words(pages);
    /* Last, because the gap a tab leaves would cover them. */
    for (number = 0; number < pages->shape.tab_count; ++number)
        if (pages->shape.tabs[number].kind == TAB_BAR && pages->shape.tabs[number].column < pages->width)
            add_stroke(pages, bar_middle(pages, pages->shape.tabs[number].column), 0x2502, &usual_look);
}

/* ---- The page number ---- */

/* Notes a row where something is in the page number's way. */
static void note_taken(void *context, const PrintRun *run) {
    PrintPages *pages = context;
    const int32_t row = run->top / PRINT_ROW;
    if (row < MOST_ROWS_NOTED && run->left < pages->number.left + pages->number.width && run->left + run->width > pages->number.left)
        pages->taken[row >> 3] |= (uint8_t)(1 << (row & 7));
}
/* 1 if something is in the page number's way in a row. */
static int is_taken(const PrintPages *pages, int row) { return row < MOST_ROWS_NOTED && pages->taken[row >> 3] >> (row & 7) & 1; }

/* Works out how wide the page number is and where it stands across the page. */
static void measure_number(PrintPages *pages, const char *text) {
    const SheetSection *section = &pages->sheet->section;
    PrintRun *number = &pages->number;
    int32_t room, inside;
    number->width = 0;
    for (; *text; ++text) number->width += usual_width(pages, *text);
    if (pages->unit == 1) {
        room = section->text_twips - number->width;
        inside = section->number_alignment == 1 ? room : section->number_alignment == 2 ? room / 2 : section->number_alignment == 3 ? 0 : section->number_left;
        if (inside > room) inside = room;
        number->left = section->left_twips + (inside > 0 ? inside : 0);
    } else {
        const int length = (int)(number->width / PRINT_CELL);
        room = section->whole - length;
        inside = section->number_alignment == 1 ? room : section->number_alignment == 2 ? room / 2 : section->number_alignment == 3 ? 0 :
            section->number_left * section->whole / section->text_twips;
        if (inside > room) inside = room;
        number->left = ((inside > 0 ? inside : 0) + in_units(pages, section->left_twips)) * PRINT_CELL;
    }
}

/* The row for the page number. Rounded to whole lines, it can land on a header or footer a half line away: then it moves to the
   next free line towards the paper's edge. */
static int free_number_row(PrintPages *pages) {
    const SheetSection *section = &pages->sheet->section;
    const int step = section->number_place == 2 ? 1 : -1;
    int row = (int)((section->number_top + PRINT_ROW / 2) / PRINT_ROW), wanted;
    PrintOutput notes;
    size_t number;
    if (row >= section->paper_height) row = section->paper_height - 1;
    if (row < 0) row = 0;
    wanted = row;
    memset(&notes, 0, sizeof notes);
    notes.context = pages;
    notes.run = note_taken;
    memset(pages->taken, 0, sizeof pages->taken);
    pages->output = &notes;
    for (number = 0; number < pages->sheet->count; ++number) {
        const SheetPiece *piece = &pages->sheet->pieces[number];
        const int at = piece->row + hidden_margin(pages->sheet);
        if ((step > 0 ? at >= wanted : at <= wanted) && begin_row(pages, piece)) hand_over_letters(pages);
    }
    while (is_taken(pages, row) && row + step >= 0 && row + step < section->paper_height) row += step;
    return is_taken(pages, row) ? wanted : row;
}

/* Hands over the page number. */
static void add_number(PrintPages *pages) {
    const PrintOutput *output = pages->output;
    char text[20];
    const char *letter;
    int32_t left;
    if (!pages->sheet->section.number_place || !output->run) return;
    write_page_number(text, pages->sheet->number, pages->sheet->section.number_style);
    if (!*text) return;
    measure_number(pages, text);
    pages->top = (int32_t)free_number_row(pages) * PRINT_ROW;
    pages->output = output;
    if (!is_wanted(output, pages->top)) return;
    left = pages->number.left;
    for (letter = text; *letter; ++letter) {
        add_letter(pages, left, usual_width(pages, *letter), (uint8_t)*letter, &usual_look);
        left += usual_width(pages, *letter);
    }
    flush(pages);
}

/* ---- Pages ---- */

/* A paper's size, rounded to whole columns and lines. */
static void paper_size(const SheetSection *section, int32_t *width, int32_t *height) {
    *width = (section->paper_twips + HALF_CELL) / PRINT_CELL * PRINT_CELL;
    *height = (int32_t)section->paper_height * PRINT_ROW;
}

PrintPages *print_begin(const Document *document) { return print_begin_kept(document, NULL); }

PrintPages *print_begin_kept(const Document *document, const KeptSheets *kept) {
    PrintPages *pages = memory_resize(NULL, sizeof *pages);
    if (!pages) return NULL;
    memset(pages, 0, sizeof *pages);
    pages->unit = printer_breaks_active() ? 1 : PRINT_CELL;
    pages->sheets = sheets_begin_kept(document, pages->unit, kept);
    if (!pages->sheets) { memory_free(pages); return NULL; }
    return pages;
}

void print_watch(PrintPages *pages, int (*must_stop)(void)) {
    pages->must_stop = must_stop;
    sheets_watch(pages->sheets, must_stop);
}

int print_stopped(const PrintPages *pages) { return pages->is_stopped || sheets_stopped(pages->sheets); }

void print_keep(PrintPages *pages, KeptSheets *kept) { sheets_keep(pages->sheets, kept); }

void print_end(PrintPages *pages) {
    if (!pages) return;
    sheets_free(pages->sheets);
    memory_free(pages);
}

int print_count_on(PrintPages *pages) { return sheets_settle(pages->sheets, NULL); }
unsigned print_known(const PrintPages *pages) { return sheets_certain(pages->sheets); }
int print_all_known(const PrintPages *pages) { return sheets_all_certain(pages->sheets); }
int print_failed(const PrintPages *pages) { return sheets_failed(pages->sheets); }

unsigned print_page_with(PrintPages *pages, uint32_t place) {
    const SheetPiece *piece;
    const Sheet *sheet = sheet_with(pages->sheets, place, &piece);
    return sheet ? sheet->index : 0;
}

int print_paper(PrintPages *pages, unsigned page, int32_t *width, int32_t *height) {
    const SheetSection *section = sheet_paper(pages->sheets, page);
    if (!section) return 0;
    paper_size(section, width, height);
    return 1;
}

void print_largest_paper(PrintPages *pages, int32_t *width, int32_t *height) {
    const Document *document = breaker_of(pages)->text.document;
    SheetSection section;
    uint32_t place = 0;
    int32_t across, down;
    *width = *height = 1;
    do {
        sheet_section(document, place, &section);
        paper_size(&section, &across, &down);
        if (across > *width) *width = across;
        if (down > *height) *height = down;
        if (section.until <= place) break;
        place = section.until;
    } while (place < document->length);
}

int print_reaches(PrintPages *pages, uint32_t place) { return sheets_reach(pages->sheets, place); }

int print_page(PrintPages *pages, unsigned page, const PrintOutput *output) {
    enum { SHADES, LETTERS, PICTURES, PASSES };
    size_t number;
    int pass;
    pages->sheet = sheet_get(pages->sheets, page);
    if (!pages->sheet) return 0;
    pages->output = output;
    for (pass = 0; pass < PASSES; ++pass) {
        if (!(pass == SHADES ? output->shade != NULL : pass == LETTERS ? output->run != NULL : output->picture != NULL)) continue;
        for (number = 0; number < pages->sheet->count; ++number) {
            if (pass == PICTURES && pages->sheet->pieces[number].kind != ROW_PICTURE) continue;
            if (!is_wanted(output, (int32_t)(pages->sheet->pieces[number].row + hidden_margin(pages->sheet)) * PRINT_ROW)) continue;
            if (pages->must_stop && pages->must_stop()) { pages->is_stopped = 1; return 0; }
            if (pass == SHADES) {
                LineBreaker *breaker = breaker_of(pages);
                /* Only shaded paragraphs need their lines worked out in this pass. */
                if (!paragraph_shape(breaker, format_of_paragraph(&breaker->text, pages->sheet->pieces[number].start))->shading) continue;
            }
            if (!begin_row(pages, &pages->sheet->pieces[number])) continue;
            if (pass == SHADES) hand_over_shade(pages);
            else if (pass == LETTERS) hand_over_letters(pages);
            else hand_over_picture(pages);
        }
        if (pass == LETTERS) add_number(pages);
    }
    return 1;
}

int print_usual_letter(PrintPages *pages) {
    enum { PARTS = 8, PART_LETTERS = 150 }; /* Parts from all over a long document: measuring all of its letters would take long. */
    LineBreaker *breaker = breaker_of(pages);
    const uint32_t length = breaker->text.document->length;
    const unsigned parts = length > (uint32_t)PARTS * PART_LETTERS ? PARTS : 1;
    uint32_t total = 0, count = 0;
    unsigned part;
    int letter;
    if (pages->unit != 1) return PRINT_CELL;
    for (part = 0; part < parts; ++part) {
        uint32_t place = length / PARTS * part, until = parts == 1 ? length : place + PART_LETTERS;
        for (; place < until && (letter = text_byte(&breaker->text, place)) >= 0; ++place) {
            if (letter < ' ' || paper_leaves_out(breaker, place, letter)) continue;
            total += (uint32_t)paper_letter_width(breaker, place, letter);
            ++count;
        }
    }
    return count ? (int)(total / count) : PRINT_CELL;
}
