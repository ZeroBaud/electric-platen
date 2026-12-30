/* Lays out sheets, as described in sheets.h. */
#include "sheets.h"
#include "memory.h"
#include "paper_lines.h"
#include "scan.h"
#include "paragraph_extras.h"
#include "printer.h"
#include "store.h"
#include "styles.h"
#include <string.h>
#include <time.h>

enum { TWIPS_PER_COLUMN = 144, TWIPS_PER_ROW = 240 };
enum { FIRST_ROW = -32767 };       /* A FlowPlace that starts with its line's first row, whichever that is. */
enum { SHEETS_KEPT = 3, LINES_KEPT = 256, MOST_FRAMES = 16, MOST_WIDTH = 10000 };
enum { MOST_COLUMNS = 32000, MOST_FRAME_ROWS = 2000, MOST_PAGE_ROWS = 600 };
#define NOWHERE 0xFFFFFFFFul       /* Behind the document's last line. */

/* What the flow needs to know of a line. */
enum { IS_LAST = 1, IS_FINAL = 2, ENDS_PAGE = 4, ENDS_SECTION = 8, ENDS_COLUMN = 16, KEEPS_LINES = 32, KEEPS_NEXT = 64, IS_PICTURE = 128,
       IS_RUNNING = 256, IS_POSITIONED = 512, HAS_NOTES_RULE = 1024, HAS_ABOVE = 2048, HAS_BELOW = 4096, BEGINS = 8192 };
#define IS_MOVED 32768u            /* Only while lines move after an edit. */
enum { IS_BREAK = ENDS_PAGE | ENDS_SECTION };
typedef struct {
    uint32_t start, next;
    int16_t wanted, width;         /* The width asked for, or 0 for its own; and the real one. */
    int16_t below, left;           /* Rows below the text, and the column of its first letter. */
    uint16_t format, flags;
    uint8_t above, outside;        /* Rows above the text, and those of `below` that are outside the frame, */
    uint8_t outside_above;         /* and those of `above`. */
} FlowLine;

/* A paragraph, or several with the same position, that text runs around. */
typedef struct {
    FlowPlace first;
    uint32_t end;                  /* The text behind it. */
    uint32_t last;                 /* The start of its last paragraph. */
    int left, top, width, height, gap_across, gap_down;
    int column;                    /* The text column its first row would stand in. */
    int is_continued;              /* It began on the sheet before. */
} Frame;

/* A paragraph that isn't in the flow of the text. */
enum { MARK_POSITIONED = 128 };    /* Else the bits of Word's format: footer, odd, even, first page. */
typedef struct { uint32_t start; uint8_t kind; } Mark;

struct Sheets {
    LineBreaker breaker;
    FlowLine plain_line;           /* Shared rows and flags of an interior paragraph line. */
    int plain_left, plain_right;   /* Interior line edges, without the first-line indent. */
    int plain_after, plain_keeps;  /* Last-line outside rows and KEEP_NEXT from the paragraph shape. */
    int plain_automatic;           /* Automatic spacing is measured from the one look of a short line. */
    int plain_valid;               /* Cleared whenever another breaker operation intervenes. */
    FlowLine *lines;               /* Those found last, each at a place that depends on its start. */
    FlowLine *other_lines;         /* As many for the sheets that are only counted: they must not drive out those that are looked at. Or NULL. */
    int other_digits, are_others_old; /* What goes with them; and 1 if the text has changed since. */
    int (*must_stop)(void);        /* While sheets are counted: 1 if there is something else to do. */
    unsigned kept_lines_used;      /* Counted to look for a key now and then. */
    int is_stopped;                /* Then all that follows is worthless, and comes to an end soon. */
    SheetPoint *points;            /* Of every `every`th sheet. */
    size_t point_room, stored;     /* `stored` counts points from before an edit too. */
    unsigned known, every;         /* The number of sheets whose start is known and right. */
    unsigned total, clock;
    uint32_t length;               /* Of the text these are for. */
    uint32_t seen;                 /* How far the text was looked at for the sheet being laid out and those before. */
    unsigned section_ends, notes;  /* The number of its section breaks and footnotes. */
    int is_settled, has_failed, digits;
    int clock_fields;              /* CLOCK_ bits of the sheets that were taken over from an earlier time. */
    uint32_t narrow_from, narrow_until; /* As in Sheet, for the one being laid out, */
    Sheet *composed;               /* which is this, or NULL. */
    Mark *marks;                   /* In the order of the text, up to `marked`. */
    size_t mark_count, mark_room;
    uint32_t marked;
    Frame frames[MOST_FRAMES], found[MOST_FRAMES]; /* Those text runs around, and those met on the way. */
    int frame_count, found_count;
    int overflow;                  /* How far the longest line runs into the margin. */
    SheetSection section;          /* The one looked up last. */
    int has_section;
    Sheet kept[SHEETS_KEPT];
    SheetNotes first_notes, first_endnotes; /* Repeated frame trials must begin with the same outstanding notes. */
};

/* The document that is laid out. */
static const Document *document_of(const Sheets *sheets) { return sheets->breaker.text.document; }
/* The larger or smaller of two numbers, and of two places in the text. */
static int larger(int one, int other) { return one > other ? one : other; }
static int smaller(int one, int other) { return one < other ? one : other; }
static uint32_t larger_place(uint32_t one, uint32_t other) { return one > other ? one : other; }
static uint32_t smaller_place(uint32_t one, uint32_t other) { return one < other ? one : other; }
/* A number, or the nearest one between two limits. */
static int within(int value, int lowest, int highest) { return value < lowest ? lowest : value > highest ? highest : value; }

/* ---- Sections ---- */

/* A stored measurement as whole columns or rows. */
static int cells_from(int32_t twips, int size) {
    enum { WIDEST = 31680 }; /* Word's widest paper. */
    return size == 1 && twips > WIDEST ? WIDEST : (int)((twips + size / 2) / size);
}
/* A number of two bytes in a section's settings. */
static int32_t stored_number(const uint8_t *section, int place) { return section[place] | (int32_t)section[place + 1] << 8; }

/* Where the section around a place starts. */
static uint32_t section_from(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place + 1);
    while (number--) if (document->links[number].kind == SECTION_END) return document->links[number].place;
    return 0;
}

/* Works out the columns so that together they are no wider than the text on paper. */
static void fit_columns(SheetSection *section, const uint8_t *bytes, int unit) {
    enum { AT_COLUMN_WIDTH = 14 };
    const int32_t column = stored_number(bytes, AT_COLUMN_WIDTH), gap = section_setting(bytes, SECTION_SETTINGS, SECTION_GAP);
    int room, gaps;
    section->count = within((int)section_setting(bytes, SECTION_SETTINGS, SECTION_COLUMNS), 1, 16);
    section->gap = cells_from(gap, unit);
    section->width = larger(cells_from(column, unit), 1);
    section->text_twips = section->count * column + (section->count - 1) * gap;
    if (section->text_twips < 1) section->text_twips = 1;
    room = cells_from(section->text_twips, unit);
    if (section->count > 1 && section->gap > room / (section->count - 1)) section->gap = room / (section->count - 1);
    gaps = section->gap * (section->count - 1);
    if ((int32_t)section->width * section->count + gaps > room) section->width = larger((room - gaps) / section->count, 1);
}

/* Measures the section around a place in columns of `unit` twips. */
static void measure_section(const Document *document, uint32_t place, SheetSection *section, int unit) {
    enum { AT_TEXT_HEIGHT = 10, AT_FOOTER = 20, PLAIN_WIDTH = 65, PLAIN_MARGIN = 10 };
    const uint8_t *stored;
    uint8_t bytes[SECTION_SIZE];
    size_t length;
    memset(section, 0, sizeof *section);
    section->until = section_around(document, place, &stored, &length);
    section->from = section_from(document, place);
    section_expand(bytes, stored, length);
    fit_columns(section, bytes, unit);
    section->height = within(cells_from(stored_number(bytes, AT_TEXT_HEIGHT), TWIPS_PER_ROW), 1, MOST_PAGE_ROWS);
    section->start = (unsigned)section_setting(bytes, SECTION_SETTINGS, SECTION_START);
    section->end_notes = (int)section_setting(bytes, SECTION_SETTINGS, SECTION_END_NOTES);
    section->first_number = (uint16_t)section_setting(bytes, SECTION_SETTINGS, SECTION_FIRST_PAGE);
    section->top_margin = cells_from(section_setting(bytes, MARGIN_SETTINGS, MARGIN_TOP), TWIPS_PER_ROW);
    section->paper_height = cells_from(section_setting(bytes, MARGIN_SETTINGS, PAGE_HEIGHT), TWIPS_PER_ROW);
    section->header_row = cells_from(header_distance(bytes, 0), TWIPS_PER_ROW);
    section->footer_row = cells_from(stored_number(bytes, AT_FOOTER), TWIPS_PER_ROW);
    if (has_plain_page(document)) {
        section->width = PLAIN_WIDTH * (TWIPS_PER_COLUMN / unit);
        section->text_twips = PLAIN_WIDTH * (int32_t)TWIPS_PER_COLUMN;
    }
    section->whole = section->width * section->count + section->gap * (section->count - 1);
    section->left_twips = has_plain_page(document) ? PLAIN_MARGIN * (int32_t)TWIPS_PER_COLUMN : section_setting(bytes, MARGIN_SETTINGS, MARGIN_LEFT);
    section->paper_twips = section_setting(bytes, MARGIN_SETTINGS, PAGE_WIDTH);
    section->left_margin = has_plain_page(document) ? PLAIN_MARGIN * (TWIPS_PER_COLUMN / unit) :
        cells_from(section->left_twips * section->whole / section->text_twips, 1);
    section->paper_width = cells_from(section->paper_twips * section->whole / section->text_twips, 1);
    section->number_place = has_plain_page(document) ? 0 : (int)section_setting(bytes, NUMBER_SETTINGS, NUMBER_PLACE);
    section->number_alignment = (int)section_setting(bytes, NUMBER_SETTINGS, NUMBER_ALIGNMENT);
    section->number_style = (int)section_setting(bytes, NUMBER_SETTINGS, NUMBER_STYLE);
    section->number_left = section_setting(bytes, NUMBER_SETTINGS, NUMBER_LEFT) - section_setting(bytes, MARGIN_SETTINGS, MARGIN_LEFT);
    section->number_top = section_setting(bytes, NUMBER_SETTINGS, NUMBER_DISTANCE);
    if (section->number_place == 2) section->number_top = section_setting(bytes, MARGIN_SETTINGS, PAGE_HEIGHT) - section->number_top;
}

void sheet_section(const Document *document, uint32_t place, SheetSection *section) {
    measure_section(document, place, section, TWIPS_PER_COLUMN);
}

void sheet_span(const SheetSection *section, int overflow, int *left, int *right) {
    const int paper = SHEET_EDGE - section->left_margin;
    *left = smaller(0, paper);
    *right = larger(section->whole + 2 * SHEET_EDGE + (section->count == 1 ? overflow : 0), paper + section->paper_width);
}

int sheets_overflow(const Sheets *sheets) { return sheets->overflow; }

const SheetSection *sheets_section(Sheets *sheets, uint32_t place) {
    if (!sheets->has_section || place < sheets->section.from || place >= sheets->section.until)
        measure_section(document_of(sheets), place, &sheets->section, sheets->breaker.unit);
    sheets->has_section = 1;
    return &sheets->section;
}

/* ---- Lines ---- */

/* The stored bytes of a paragraph's format, with a style's own looks filled in. */
static const uint8_t *shown_bytes(const Sheets *sheets, unsigned format, size_t *length) {
    return format_bytes(PARAGRAPH_FORMATS, shown_paragraph(document_of(sheets)->shown_sheet, format), length);
}

/* How wide a paragraph's frame is. */
static int frame_width(Sheets *sheets, const SheetSection *section, unsigned format, uint32_t paragraph) {
    size_t length;
    const uint8_t *bytes = shown_bytes(sheets, format, &length);
    const int32_t value = paragraph_extra(bytes, length, CHANGE_POSITION, POSITION_WIDTH);
    const int widest = sheets->breaker.unit == 1 ? 30000 : 1000;
    PictureLink link;
    if (value > 0) return within(cells_from(value * section->whole / section->text_twips, 1), 1, widest);
    if (value == -91) return section->width > widest / 2 ? widest : smaller(widest, 2 * section->width + smaller(section->gap, 2000));
    if (value == -92) return smaller(widest, section->whole);
    if (value == -93 && picture_link(&sheets->breaker, paragraph, &link)) {
        const int32_t twips = link.width > 22000 ? 31680 : link.width * 144 / 100;
        return within(cells_from(twips * section->whole / section->text_twips, 1), 1, widest);
    }
    return section->width;
}

/* The columns that the paragraph around a place has by itself. */
static int own_width(Sheets *sheets, uint32_t place) {
    const SheetSection *section = sheets_section(sheets, place);
    const unsigned format = format_of_paragraph(&sheets->breaker.text, place);
    const ParagraphShape *shape = paragraph_shape(&sheets->breaker, format);
    if (shape->running) return section->whole;
    if (!shape->is_positioned) return section->width;
    return frame_width(sheets, section, format, paragraph_start(&sheets->breaker.text, place));
}

/* Breaks a line in some number of columns, or 0 for its own. */
static TextLine break_line(Sheets *sheets, uint32_t start, int width) {
    TextLine line;
    const int own = own_width(sheets, start);
    if (width || !sheets->breaker.is_same_paragraph || sheets->breaker.expected != start) sheets->plain_valid = 0;
    sheets->breaker.layout_width = width ? width : own;
    sheets->breaker.uses_screen_breaks = sheets->breaker.layout_width != own || sheets_section(sheets, start)->count > 1;
    line = line_from(&sheets->breaker, start);
    sheets->breaker.layout_width = 0;
    if (line.last) sheets->plain_valid = 0;
    return line;
}

/* Notes what the flow needs of a line. */
static void note_line(Sheets *sheets, FlowLine *line, const TextLine *text, int wanted) {
    const ParagraphShape *shape = paragraph_shape(&sheets->breaker, text->format);
    const int overflow = line_overflow(&sheets->breaker, text);
    if (overflow > sheets->overflow) sheets->overflow = overflow;
    line->start = text->start;
    line->next = text->final ? NOWHERE : text->next;
    line->wanted = (int16_t)wanted;
    line->width = (int16_t)text->page_width;
    line->below = (int16_t)rows_below(text);
    line->left = (int16_t)(text->left_edge + text->moved);
    line->format = text->format;
    line->above = (uint8_t)rows_above(text);
    line->outside = (uint8_t)text->outside_below;
    line->outside_above = (uint8_t)text->outside_above;
    line->flags = (uint16_t)((text->last ? IS_LAST : 0) | (text->final ? IS_FINAL : 0) |
        (text->break_kind == PAGE_BREAK ? ENDS_PAGE : text->break_kind == SECTION_BREAK ? ENDS_SECTION : 0) |
        (text->has_column_break ? ENDS_COLUMN : 0) | (text->keeps & KEEP_LINES ? KEEPS_LINES : 0) |
        (text->keeps & KEEP_NEXT ? KEEPS_NEXT : 0) | (text->picture_rows ? IS_PICTURE : 0) | (shape->running ? IS_RUNNING : 0) |
        (shape->is_positioned ? IS_POSITIONED : 0) | (text->has_notes_rule ? HAS_NOTES_RULE : 0) |
        (text->has_border_above ? HAS_ABOVE : 0) | (text->has_border_below ? HAS_BELOW : 0));
    if (starts_paragraph(&sheets->breaker.text, text->start)) line->flags |= BEGINS;
}

/* Remembers only paragraphs whose interior rows cannot depend on their letters.
   Each short line has one look, so automatic spacing uses exactly its size. */
static void remember_plain(Sheets *sheets, const FlowLine *line, const TextLine *text) {
    LineBreaker *breaker = &sheets->breaker;
    const ParagraphShape *shape = paragraph_shape(breaker, text->format);
    size_t length;
    const uint8_t *bytes;
    if (sheets->plain_valid) return;
    if (!breaker->is_paper || text->last || line->wanted ||
        shape->running || shape->is_positioned || shape->border_sides || text->picture_rows || text->has_notes_rule ||
        breaker->shows_hidden || sheets_section(sheets, text->start)->count != 1) return;
    bytes = shown_bytes(sheets, text->format, &length);
    sheets->plain_automatic = printer_breaks_active() && paragraph_property(bytes, length, LINE_SPACING) == -80;
    sheets->plain_after = shape->rows_after;
    sheets->plain_keeps = shape->keeps & KEEP_NEXT;
    sheets->plain_line = *line;
    sheets->plain_line.flags = 0;
    sheets->plain_line.above = (uint8_t)(line->above - ((line->flags & BEGINS) ? shape->rows_before : 0));
    sheets->plain_line.outside_above = 0;
    sheets->plain_line.left = 0; /* Only running text uses this column. */
    sheets->plain_left = within(shape->left, 0, text->page_width - 1);
    sheets->plain_right = text->page_width - within(shape->right, 0, text->page_width - sheets->plain_left - 1);
    sheets->plain_valid = 1;
}

/* Breaks a continuation line from ordinary common-width or table-width runs.
   Controls and width changes fall back before changing the breaker's sequence.
   Paper lines have is_printed clear, so their long-path overflow is exactly zero. */
static int plain_line_at(Sheets *sheets, FlowLine *line, uint32_t start, int wanted) {
    LineBreaker *breaker = &sheets->breaker;
    const uint8_t *bytes;
    const uint16_t *table;
    unsigned count, room, offset = 0, word = 0, remaining;
    int width, next_width, half_points, last = 0, final = 0;
    uint32_t next = 0;
    if (wanted || !sheets->plain_valid || !breaker->is_same_paragraph || breaker->expected != start ||
        start >= breaker->section_until) return 0;
    count = paper_run(breaker, start, &bytes, &width, &table);
    if (!count || (width <= 0 && !table)) return 0;
    half_points = breaker->look.half_points;
    remaining = (unsigned)(sheets->plain_right - sheets->plain_left);
    room = table ? remaining : remaining / width;
    if (!room) return 0;
    /* A line can take several runs: go on from one to the next, keeping the last
       space; reject any control or changed width before accepting the line. */
    for (;;) {
        const uint32_t measured = table ? scan_widths(bytes, table, count, remaining) : 0;
        const unsigned taken = table ? (unsigned)(measured & 65535u) : (count < room - offset ? count : room - offset);
        if (table) {
            if (!taken && !offset) return 0;
            remaining -= (unsigned)(measured >> 16);
            if (taken < count) room = offset + taken;
        }
        const unsigned space = scan_last_space(bytes, taken);
        if (space) word = offset + space;
        offset += taken;
        if (offset == room && taken < count) {
            if (bytes[taken] == ' ') {
                unsigned behind = taken;
                /* Spaces hang past the right edge. A following ordinary letter
                   proves this is not a paragraph ending or a hidden-text case. */
                for (;;) {
                    while (behind < count && bytes[behind] == ' ') { ++behind; ++offset; }
                    if (behind < count) { word = offset; break; }
                    count = paper_run(breaker, start + offset, &bytes, &next_width, &table);
                    if (!count || next_width != width || (sheets->plain_automatic && breaker->look.half_points != half_points)) return 0;
                    behind = 0;
                }
            }
            break;
        }
        count = paper_run(breaker, start + offset, &bytes, &next_width, &table);
        if (!count) {
            const int letter = text_byte(&breaker->text, start + offset);
            if (letter < 0) { next = start + offset; last = final = 1; break; }
            if (letter != LETTER_CR || text_byte(&breaker->text, start + offset + 1) != LETTER_LF) return 0;
            next = start + offset + 2;
            last = 1;
            break;
        }
        if (next_width != width || (sheets->plain_automatic && breaker->look.half_points != half_points)) return 0;
    }
    *line = sheets->plain_line;
    line->start = start;
    if (sheets->plain_automatic) {
        const int rows = (half_points * 10 + 239) / 240 - 1;
        line->above = (uint8_t)(rows > 0 ? rows : 0);
    }
    line->next = last ? next : start + (word ? word : room);
    if (last) {
        line->flags |= IS_LAST;
        line->outside = (uint8_t)sheets->plain_after;
        line->below += (int16_t)sheets->plain_after;
        if (sheets->plain_keeps) line->flags |= KEEPS_NEXT;
        if (!final) {
            const uint32_t following = paper_paragraph(breaker, next);
            if (following == NOWHERE) final = 1; else next = following;
        }
        line->next = final ? NOWHERE : next;
        if (final) line->flags |= IS_FINAL;
        sheets->plain_valid = 0;
    }
    breaker->expected = last ? next : line->next;
    breaker->is_same_paragraph = !last;
    return 1;
}

/* Where a line is kept. When letters come or go, all lines behind them move by as many slots, so none gets in another's way. */
static size_t line_slot(uint32_t start, int wanted) { return (size_t)((start + (uint32_t)wanted * 37u) % LINES_KEPT); }

/* More letters than some width has room for. With the printer's own widths several can stand in one column of the screen. */
static uint32_t letters_within(const Sheets *sheets, int width) {
    const uint32_t columns = sheets->breaker.unit == 1 ? (uint32_t)width / TWIPS_PER_COLUMN + 1 : (uint32_t)width;
    return (printer_breaks_active() ? 8u : 2u) * columns + 2;
}

/* The place up to which the text can change how a line breaks: words behind it could fit on it. */
static uint32_t line_reach(const Sheets *sheets, const FlowLine *line) {
    return line->next == NOWHERE ? NOWHERE : line->next + letters_within(sheets, line->width);
}

/* Notes that the layout of a sheet with frames depends on a line. */
static void note_tried(const Sheets *sheets, Sheet *sheet, const FlowLine *line) {
    TriedLine *tried;
    int number;
    if (sheet->tried_count > MOST_TRIED) return;
    for (number = sheet->tried_count - 1; number >= 0; --number)
        if (sheet->tried[number].start == line->start && sheet->tried[number].wanted == line->wanted) return;
    if (sheet->tried_count++ == MOST_TRIED) return;
    tried = &sheet->tried[sheet->tried_count - 1];
    tried->start = line->start;
    tried->reach = line_reach(sheets, line);
    tried->wanted = line->wanted;
}

/* Stands for any line once counting is stopped: the last one of the document, so that nothing goes on. */
static FlowLine no_line(uint32_t start) {
    FlowLine line;
    memset(&line, 0, sizeof line);
    line.start = start;
    line.next = NOWHERE;
    line.width = 1;
    line.flags = IS_LAST | IS_FINAL;
    return line;
}

/* Finds a line; `wanted` is a width or 0. */
static FlowLine line_at(Sheets *sheets, uint32_t start, int wanted) {
    FlowLine *line = &sheets->lines[line_slot(start, wanted)];
    const int is_kept = line->start == start && line->wanted == wanted;
    uint32_t reach;
    /* Going through kept lines is quick, but there can be many of them. */
    if (sheets->must_stop && !sheets->is_stopped && (!is_kept || ++sheets->kept_lines_used % 8 == 0)) sheets->is_stopped = sheets->must_stop();
    if (sheets->is_stopped) return no_line(start);
    if (!is_kept) {
        if (!plain_line_at(sheets, line, start, wanted)) {
            const TextLine text = break_line(sheets, start, wanted);
            note_line(sheets, line, &text, wanted);
            remember_plain(sheets, line, &text);
        }
    }
    reach = line_reach(sheets, line);
    if (reach > sheets->seen && (!sheets->notes || start < document_of(sheets)->main_end)) sheets->seen = reach;
    if (wanted && start < sheets->narrow_from) sheets->narrow_from = start;
    if (wanted && reach > sheets->narrow_until) sheets->narrow_until = reach;
    /* A line in its own width matters here only if it follows one in another width, or else it is on the sheet itself. */
    if (sheets->composed && start >= sheets->narrow_from && start <= sheets->narrow_until) note_tried(sheets, sheets->composed, line);
    return *line;
}

/* Forgets all lines. */
static void forget_lines(Sheets *sheets) {
    size_t slot;
    for (slot = 0; slot < LINES_KEPT; ++slot) sheets->lines[slot].start = NOWHERE;
}

/* The same as row_kind() for a noted line. */
static int kind_of_row(const FlowLine *line, int part) {
    if (!part) return line->flags & IS_PICTURE ? ROW_PICTURE : ROW_TEXT;
    if (part < 0) {
        part += line->above;
        if ((line->flags & HAS_NOTES_RULE) && !part--) return ROW_NOTES_RULE;
        if (part < line->outside_above) return ROW_OUTSIDE;
        part -= line->outside_above;
        if ((line->flags & HAS_ABOVE) && !part--) return ROW_BORDER_ABOVE;
        return (line->flags & IS_BREAK) && (line->flags & HAS_BELOW) &&
            part == line->above - line->outside_above - ((line->flags & HAS_NOTES_RULE) != 0) - ((line->flags & HAS_ABOVE) != 0) - 1 ? ROW_BORDER_BELOW : ROW_BLANK;
    }
    part = line->below - part; /* Rows that follow. */
    if (part < line->outside) return ROW_OUTSIDE;
    if ((line->flags & HAS_BELOW) && !(line->flags & IS_BREAK) && part == line->outside) return ROW_BORDER_BELOW;
    return line->flags & IS_PICTURE ? ROW_PICTURE : ROW_BLANK; /* A picture's line has no rows between it and the next. */
}

/* ---- Paragraphs outside the flow ---- */

/* 0 if a paragraph is left out because all of it is hidden. */
static int is_shown_paragraph(Sheets *sheets, uint32_t start) {
    LineBreaker *const breaker = &sheets->breaker;
    if (breaker->hides_hidden) return screen_paragraph(breaker, start) == start;
    return !breaker->is_paper || paper_paragraph(breaker, start) == start;
}

/* Finds the headers, footers and frames up to a place. */
static void find_marks(Sheets *sheets, uint32_t until) {
    TextReader *text = &sheets->breaker.text;
    const uint32_t length = document_of(sheets)->length;
    if (until > length) until = length + 1;
    /* It ends between two paragraphs: the last bytes of one, with its mark, can have another format than the first. */
    while (sheets->marked < until || (sheets->marked <= length && !starts_paragraph(text, sheets->marked))) {
        uint32_t behind = sheets->marked;
        if (sheets->must_stop && !sheets->is_stopped) sheets->is_stopped = sheets->must_stop();
        if (sheets->is_stopped) break; /* It goes on from here the next time. */
        /* Most stretches of a format have nothing special, and are passed over whole. */
        const unsigned format = sheets->marked < length ? paragraph_format_at(text, sheets->marked, &behind) : 0;
        const ParagraphShape *shape = paragraph_shape(&sheets->breaker, format);
        if (sheets->marked < length && !shape->running && !shape->is_positioned && behind < length) {
            sheets->marked = behind > sheets->marked ? behind : sheets->marked + 1;
            continue;
        }
        {
            const uint32_t start = paragraph_start(text, sheets->marked), next = paragraph_next(text, sheets->marked);
            shape = paragraph_shape(&sheets->breaker, format_of_paragraph(text, start));
            if ((shape->running || shape->is_positioned) && is_shown_paragraph(sheets, start) &&
                (!sheets->mark_count || sheets->marks[sheets->mark_count - 1].start < start)) {
                Mark mark;
                mark.start = start;
                mark.kind = (uint8_t)(shape->running ? shape->running : MARK_POSITIONED);
                if (memory_grow((void **)&sheets->marks, &sheets->mark_room, sheets->mark_count + 1, sizeof mark)) sheets->marks[sheets->mark_count++] = mark;
                else sheets->has_failed = 1;
            }
            sheets->marked = next > sheets->marked ? next : length + 1;
        }
    }
}

/* The number of the first mark at or behind a place. */
static size_t first_mark(const Sheets *sheets, uint32_t place) {
    size_t number = 0;
    while (number < sheets->mark_count && sheets->marks[number].start < place) ++number;
    return number;
}

/* ---- The flow of text ---- */

typedef struct {
    Sheets *sheets;
    Sheet *sheet;
    SheetSection section;
    const Frame *frames;
    int frame_count;
    int top, height;               /* The band: its first row, and the rows of its columns. */
    int column, row, last_column;  /* The next free row; the flow stops before the last column. */
    FlowPlace at, limit;           /* The next row of the text, and the row to stop at. */
    int free_left, free_width;     /* What frames leave of the row found last. */
    uint32_t box_until;            /* The end of the paragraph with borders that was measured last, */
    int box_column, box_left, box_width; /* and where it stands: beside a frame all its rows are as narrow as the narrowest. */
    int frame, frame_row;          /* The frame the text is in, or -1, and how many of its rows are placed. */
    uint32_t band_start;
    int is_trial, ignores_keeps;   /* A trial only finds out how far the text gets. */
    /* What came of it: */
    int is_complete, ends_page, forced_column, has_kept;
    unsigned next_start;           /* How the next section starts. */
    int has_body, bottom;          /* The first row below all text that isn't in a frame. */
    long rows;                     /* Of the text, frames left out. */
    SheetNotes notes;              /* Notes waiting below this column, in the order of their numbers. */
    SheetNotes endnotes;           /* Notes flowing after the section while its break waits. */
    int note_rows;                /* Reserved rows, including the separator; zero leaves the old layout alone. */
    int continued_notes;          /* A continued note gets a rule as wide as the column. */
    uint32_t next_number;         /* Lines before the next reference need only one comparison for notes. */
} Flow;

/* 1 if a row is at or behind a limit in the text. */
static int is_reached(const FlowPlace *place, const FlowPlace *limit) {
    return place->start > limit->start || (place->start == limit->start && place->part >= limit->part);
}
/* 1 if two rows are the same, and broken in the same width. */
static int is_same_place(const FlowPlace *one, const FlowPlace *other) {
    return one->start == other->start && one->part == other->part && (one->width == other->width || one->part == FIRST_ROW);
}

/* Puts a row on the sheet. */
static void put_piece(Flow *flow, const FlowLine *line, int part, int row, int left, int width, int flags) {
    Sheet *sheet = flow->sheet;
    SheetPiece *piece;
    if (flow->is_trial) return;
    if (sheet->count == sheet->room &&
        !memory_grow((void **)&sheet->pieces, &sheet->room, sheet->count + 1, sizeof *piece)) { flow->sheets->has_failed = 1; return; }
    piece = &sheet->pieces[sheet->count++];
    piece->start = line->start;
    piece->part = (int16_t)part;
    piece->row = (int16_t)larger(row, 0);
    piece->left = (int16_t)left;
    piece->width = (int16_t)width;
    piece->band = (int16_t)(flow->top - sheet->body_top);
    piece->kind = (uint8_t)kind_of_row(line, part);
    piece->flags = (uint8_t)(flags | (part ? 0 : PIECE_HAS_TEXT));
}

/* Goes on to the next row of the text. */
static void next_row(Flow *flow, const FlowLine *line, int part) {
    if (part < line->below) {
        flow->at.part = (int16_t)(part + 1);
        flow->at.width = line->width;
        return;
    }
    flow->at.start = line->next;
    flow->at.part = FIRST_ROW;
    flow->at.width = 0;
}

/* Finds a note's words and their end by their order, using the existing links rather than another index. */
static uint32_t note_text(const Document *document, unsigned wanted, uint32_t *until) {
    size_t number;
    unsigned order = 0;
    uint32_t start = NOWHERE;
    *until = document->length;
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        if (link->kind != NOTE_TEXT) continue;
        if (++order == wanted) start = link->place;
        else if (order > wanted) { *until = link->place; break; }
    }
    return start;
}

/* Whether a note belongs after its section, rather than below its reference's column. */
static int is_end_note(const Document *document, unsigned wanted) {
    size_t number;
    unsigned order = 0;
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        if (link->kind == NOTE_NUMBER && ++order == wanted) {
            const uint8_t *stored;
            uint8_t bytes[SECTION_SIZE];
            size_t length;
            section_around(document, link->place, &stored, &length);
            section_expand(bytes, stored, length);
            return (int)section_setting(bytes, SECTION_SETTINGS, SECTION_END_NOTES);
        }
    }
    return 0;
}

/* Finds a note's reference without keeping an entry for each note. */
static uint32_t note_reference(const Document *document, unsigned wanted) {
    size_t number;
    unsigned order = 0;
    for (number = 0; number < document->link_count; ++number)
        if (document->links[number].kind == NOTE_NUMBER && ++order == wanted) return document->links[number].place;
    return 0;
}

/* The last note number in a body line, or zero when the line has none. */
static unsigned line_notes(const Document *document, const FlowLine *line) {
    size_t low = 0, high = document->link_count, number;
    unsigned order = 0, found = 0;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (document->links[middle].place < line->start) low = middle + 1; else high = middle;
    }
    for (number = low; number < document->link_count && document->links[number].place < line->next; ++number)
        if (document->links[number].kind == NOTE_NUMBER) found = (unsigned)(number + 1);
    if (!found) return 0;
    for (number = 0; number < found; ++number) order += document->links[number].kind == NOTE_NUMBER;
    return order;
}

/* Finds the next reference once, so lines without one do not search the links. */
static uint32_t next_note_number(const Document *document, uint32_t from) {
    size_t low = 0, high = document->link_count;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (document->links[middle].place < from) low = middle + 1; else high = middle;
    }
    for (; low < document->link_count; ++low)
        if (document->links[low].kind == NOTE_NUMBER) return document->links[low].place;
    return NOWHERE;
}

/* Gets the next row of a note, suppressing the old separator at the document's end. */
static int note_row(Flow *flow, SheetNotes *notes, FlowLine *line, int *part) {
    const Document *document = document_of(flow->sheets);
    while (notes->next <= notes->until) {
        uint32_t until;
        const uint32_t start = note_text(document, notes->next, &until);
        if (!notes->is_endnotes && is_end_note(document, notes->next)) {
            ++notes->next;
            notes->at.start = 0;
            continue;
        }
        if (!notes->at.start) { notes->at.start = start; notes->at.part = FIRST_ROW; }
        if (start == NOWHERE || notes->at.start == NOWHERE || notes->at.start >= until) {
            ++notes->next;
            notes->at.start = 0;
            continue;
        }
        *line = line_at(flow->sheets, notes->at.start, flow->section.width);
        if (line->flags & HAS_NOTES_RULE) { --line->above; line->flags &= ~HAS_NOTES_RULE; }
        *part = notes->at.part == FIRST_ROW ? -(int)line->above : notes->at.part;
        return !flow->sheets->is_stopped;
    }
    return 0;
}

/* Advances only the small note cursor, so trials and saved sheet starts have the same continuation. */
static void advance_note(SheetNotes *notes, const FlowLine *line, int part) {
    if (part < line->below) { notes->at.part = (int16_t)(part + 1); notes->at.width = line->width; }
    else { notes->at.start = line->next; notes->at.part = FIRST_ROW; notes->at.width = 0; }
}

/* Counts no more than the available rows, and says which note's first text row fits there. */
static int measure_notes(Flow *flow, SheetNotes notes, int room, unsigned *first_fits) {
    FlowLine line;
    int part, rows = 0;
    *first_fits = 0;
    while (rows < room && note_row(flow, &notes, &line, &part)) {
        if (!part) *first_fits = notes.next;
        ++rows;
        advance_note(&notes, &line, part);
    }
    return rows;
}

/* Reserves the notes already on their way from an earlier column; these may occupy the whole column. */
static void reserve_notes(Flow *flow) {
    unsigned first;
    const int rule = flow->height > 1;
    const int rows = measure_notes(flow, flow->notes, larger(flow->height - rule, 0), &first);
    flow->note_rows = rows ? rows + rule : 0;
}

/* Puts the reserved notes at the foot, leaving unused room between the body and their rule. */
static void finish_notes(Flow *flow) {
    FlowLine line;
    int part, row = flow->top + flow->height - flow->note_rows;
    const int left = SHEET_EDGE + flow->column * (flow->section.width + flow->section.gap);
    if (!note_row(flow, &flow->notes, &line, &part) || !flow->note_rows) { flow->note_rows = 0; return; }
    if (flow->height > 1) {
        put_piece(flow, &line, part ? part : -1, row++, left, flow->continued_notes ? flow->section.width :
            smaller(flow->section.width, 2880 / flow->sheets->breaker.unit), 0);
        if (!flow->is_trial && !flow->sheets->has_failed) {
            SheetPiece *rule = &flow->sheet->pieces[flow->sheet->count - 1];
            rule->kind = ROW_NOTES_RULE;
            rule->flags = 0;
        }
    }
    while (row < flow->top + flow->height && note_row(flow, &flow->notes, &line, &part)) {
        put_piece(flow, &line, part, row++, left, line.width, 0);
        advance_note(&flow->notes, &line, part);
    }
    /* Pass a completed note's end now, even when the last row exactly filled the column. */
    note_row(flow, &flow->notes, &line, &part);
    flow->note_rows = 0;
    flow->bottom = larger(flow->bottom, row);
    flow->continued_notes = flow->notes.next <= flow->notes.until;
}

/* Admits a body line only when the first text row of each of its notes fits beside it. */
static int admit_notes(Flow *flow, const FlowLine *line) {
    SheetNotes notes = flow->notes;
    unsigned first, until;
    int rows, room;
    if (line->next <= flow->next_number) return 1;
    until = line_notes(document_of(flow->sheets), line);
    if (flow->section.end_notes || until <= notes.until) {
        flow->next_number = next_note_number(document_of(flow->sheets), line->next);
        return 1;
    }
    notes.until = until;
    room = flow->top + flow->height - flow->row - 2; /* One body row and the rule. */
    rows = measure_notes(flow, notes, larger(room, 0), &first);
    if (first < until && flow->height > 2 && (flow->row > flow->top || flow->notes.next <= flow->notes.until)) return 0;
    flow->notes = notes;
    flow->note_rows = rows ? rows + 1 : 0;
    flow->next_number = next_note_number(document_of(flow->sheets), line->next);
    return 1;
}

/* The widest stretch of a row in a column that no frame covers. */
static void find_free(Flow *flow, int row, int column) {
    const SheetSection *section = &flow->section;
    const int left = SHEET_EDGE + column * (section->width + section->gap), right = left + section->width;
    int cursor = left, number;
    flow->free_left = left;
    flow->free_width = flow->frame_count ? 0 : section->width;
    while (flow->frame_count && cursor < right) {
        int covered = cursor, next = right;
        for (number = 0; number < flow->frame_count; ++number) {
            const Frame *frame = &flow->frames[number];
            const int beside = frame->width == section->width && (frame->left - SHEET_EDGE) % (section->width + section->gap) == 0 ? 0 : 1;
            const int before = frame->left - frame->gap_across - beside, room = MOST_COLUMNS - frame->left;
            const int behind = frame->width + frame->gap_across + beside > room ? MOST_COLUMNS : frame->left + frame->width + frame->gap_across + beside;
            if (row < frame->top - frame->gap_down || row >= frame->top + frame->height + frame->gap_down) continue;
            if (behind <= cursor || before >= right) continue;
            if (before <= cursor) covered = larger(covered, behind); else next = smaller(next, before);
        }
        if (covered > cursor) { cursor = covered; continue; }
        if (next - cursor > flow->free_width) { flow->free_left = cursor; flow->free_width = next - cursor; }
        cursor = next;
    }
}

/* Finds the next row with room for text, in this column or a later one. Returns 0 if the band is full. */
static int find_row(Flow *flow) {
    if (flow->sheets->notes) {
        while (flow->column < flow->last_column) {
            if (flow->row < flow->top + flow->height - flow->note_rows) {
                find_free(flow, flow->row, flow->column);
                if (flow->free_width) return 1;
                ++flow->row;
                continue;
            }
            finish_notes(flow);
            ++flow->column;
            flow->row = flow->top;
            if (flow->column < flow->last_column) reserve_notes(flow);
        }
        return 0;
    }
    /* With no frames a positive-height band has no holes. Only crossing its
       bottom can change the column; the normal loop makes the same advance. */
    if (!flow->frame_count && flow->height > 0) {
        if (flow->row >= flow->top + flow->height) { ++flow->column; flow->row = flow->top; }
        if (flow->column >= flow->last_column) return 0;
        flow->free_left = SHEET_EDGE + flow->column * (flow->section.width + flow->section.gap);
        flow->free_width = flow->section.width;
        return 1;
    }
    for (; flow->column < flow->last_column; ++flow->column, flow->row = flow->top)
        for (; flow->row < flow->top + flow->height; ++flow->row) {
            find_free(flow, flow->row, flow->column);
            if (flow->free_width) return 1;
        }
    return 0;
}

/* Flows this section's end notes before advancing past its last line or section break. */
static int place_endnotes(Flow *flow) {
    const Document *document = document_of(flow->sheets);
    SheetNotes *notes = &flow->endnotes;
    unsigned order = 0, first = 0, last = 0;
    size_t number;
    FlowLine line;
    int part;
    if (!flow->section.end_notes) return 1;
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        if (link->kind != NOTE_NUMBER) continue;
        ++order;
        if (link->place < flow->section.from || link->place >= flow->section.until) continue;
        if (!first) first = order;
        last = order;
    }
    if (last > notes->until) {
        memset(notes, 0, sizeof *notes);
        notes->next = first;
        notes->until = last;
        notes->is_endnotes = notes->needs_rule = 1;
    }
    while (note_row(flow, notes, &line, &part)) {
        if (!find_row(flow)) return 0;
        if (notes->needs_rule) {
            put_piece(flow, &line, -1, flow->row++, flow->free_left, smaller(flow->section.width, 2880 / flow->sheets->breaker.unit), 0);
            if (!flow->is_trial && !flow->sheets->has_failed) {
                SheetPiece *rule = &flow->sheet->pieces[flow->sheet->count - 1];
                rule->kind = ROW_NOTES_RULE;
                rule->flags = 0;
            }
            notes->needs_rule = 0;
            continue;
        }
        put_piece(flow, &line, part, flow->row++, flow->free_left, line.width, 0);
        flow->has_body = 1;
        flow->bottom = larger(flow->bottom, flow->row);
        advance_note(notes, &line, part);
    }
    return 1;
}

/* The number of a line's first row: those of space above the text count below 0. */
static int first_part(const FlowLine *line) { return -(int)line->above; }

/* 1 if a row begins a paragraph that must stay together. */
static int begins_kept(const FlowLine *line, int part) {
    return (line->flags & KEEPS_LINES) && part == first_part(line) + ((line->flags & HAS_NOTES_RULE) != 0);
}

/* The place behind a row. Behind text it is the next line's: beside a frame the text can need more rows than one. */
static void row_behind(const FlowLine *line, int part, FlowPlace *end) {
    const int is_last = !part || part >= line->below;
    end->start = is_last ? line->next : line->start;
    end->part = (int16_t)(is_last ? FIRST_ROW : part + 1);
}

/* The rows that must stay together from this one on, or 1 if they are more than the band is high; and where they end. */
static int rows_together(Flow *flow, FlowLine line, int part, FlowPlace *end) {
    int rows = 0, is_whole = begins_kept(&line, part);
    const FlowLine first = line;
    const int first_row = part;
    row_behind(&first, first_row, end); /* If there are too many, only the first one counts. */
    for (;;) {
        if (!is_whole) ++rows;
        else for (;; part = first_part(&line)) {
            if (line.flags & IS_BREAK) { row_behind(&first, first_row, end); return 1; }
            rows += line.below - part + 1;
            if ((line.flags & (IS_LAST | IS_FINAL)) || rows > flow->height) break;
            line = line_at(flow->sheets, line.next, 0);
        }
        if (rows > flow->height) { row_behind(&first, first_row, end); return 1; }
        end->start = line.next;
        end->part = FIRST_ROW;
        if (!(line.flags & IS_LAST) || (line.flags & IS_FINAL) || !(line.flags & KEEPS_NEXT)) return rows;
        line = line_at(flow->sheets, line.next, 0);
        part = first_part(&line);
        if ((line.flags & HAS_NOTES_RULE) || ((line.flags & IS_BREAK) && !part)) return rows;
        is_whole = begins_kept(&line, part);
        if (is_whole) continue;
        if (rows >= flow->height) { row_behind(&first, first_row, end); return 1; }
        row_behind(&line, part, end);
        return rows + 1; /* One row of a paragraph that may be parted. */
    }
}

static void run_flow(Flow *flow);

/* Tries whether rows that must stay together fit from a row of one column on. */
static int kept_rows_fit(const Flow *flow, const FlowPlace *end, int column, int row) {
    Flow trial = *flow;
    trial.is_trial = trial.ignores_keeps = 1;
    trial.column = column;
    trial.row = row;
    trial.last_column = column + 1;
    trial.limit = *end;
    run_flow(&trial);
    return is_reached(&trial.at, end);
}

/* Goes to the next column if what follows must stay together and doesn't fit in this one. */
static void keep_together(Flow *flow, const FlowLine *line, int part) {
    FlowPlace end = flow->limit;
    const int rows = rows_together(flow, *line, part, &end), next = flow->column + 1;
    if (rows > 1) flow->has_kept = 1;
    if (!flow->frame_count) {
        if (rows <= flow->top + flow->height - flow->note_rows - flow->row) return;
    } else {
        if (is_reached(&end, &flow->limit)) end = flow->limit;
        if (kept_rows_fit(flow, &end, flow->column, flow->row)) return;
        if (next < flow->section.count && !kept_rows_fit(flow, &end, next, flow->top)) return;
    }
    if (flow->sheets->notes) finish_notes(flow);
    flow->column = next;
    flow->row = flow->top;
    if (flow->sheets->notes && next < flow->last_column) reserve_notes(flow);
}

/* The number of the frame that has a place, or -1. */
static int frame_at(const Flow *flow, uint32_t place) {
    int number;
    for (number = 0; number < flow->frame_count; ++number)
        if (place >= flow->frames[number].first.start && place < flow->frames[number].end) return number;
    return -1;
}

/* Remembers a paragraph with a position of its own, to measure its frame later. */
static void note_frame(Flow *flow, const FlowLine *line, int part, int left) {
    Sheets *sheets = flow->sheets;
    Frame *frame;
    if (flow->is_trial || part != first_part(line) || !(line->flags & BEGINS) || sheets->found_count == MOST_FRAMES) return;
    frame = &sheets->found[sheets->found_count++];
    memset(frame, 0, sizeof *frame);
    frame->first.start = frame->last = line->start;
    frame->first.part = FIRST_ROW;
    frame->column = within((left - SHEET_EDGE) / larger(flow->section.width + flow->section.gap, 1), 0, flow->section.count - 1);
}

/* Places a row of a frame. Returns 0 if it is below the sheet. */
static int place_in_frame(Flow *flow, const FlowLine *line, int part, int number) {
    const Frame *frame = &flow->frames[number];
    int row;
    if (flow->frame != number) flow->frame_row = 0;
    flow->frame = number;
    row = frame->top + flow->frame_row;
    if (row > flow->sheet->height && flow->frame_row) return 0;
    ++flow->frame_row;
    note_frame(flow, line, part, frame->left);
    put_piece(flow, line, part, smaller(row, flow->sheet->height), frame->left, line->width, PIECE_IN_FRAME);
    next_row(flow, line, part);
    return 1;
}

/* Places a page or section break, which ends the flow. */
static void place_break(Flow *flow, const FlowLine *line) {
    int number, is_fixed = 0;
    /* A section made of frames alone has no rows to end. Its break stands at the foot of the lowest frame. */
    if (!flow->has_body) for (number = 0; number < flow->frame_count; ++number) {
        const Frame *frame = &flow->frames[number];
        if (frame->first.start >= line->start || frame->end <= flow->band_start) continue;
        flow->row = larger(flow->row, smaller(flow->sheet->height, frame->top + frame->height - 1));
        is_fixed = 1;
    }
    if (!is_fixed && flow->row >= flow->top + flow->height && flow->column + 1 < flow->section.count) { ++flow->column; flow->row = flow->top; }
    put_piece(flow, line, 0, flow->sheets->notes ? smaller(flow->row, flow->top + flow->height - 1) : flow->row,
        SHEET_EDGE + flow->column * (flow->section.width + flow->section.gap), flow->section.width, 0);
    ++flow->row;
    ++flow->rows;
    if (!(line->flags & IS_POSITIONED)) flow->bottom = larger(flow->bottom, flow->row);
    next_row(flow, line, line->below);
    if (!(line->flags & ENDS_SECTION)) { flow->ends_page = 1; return; }
    flow->is_complete = 1;
    if (flow->at.start != NOWHERE) flow->next_start = sheets_section(flow->sheets, flow->at.start)->start;
}

/* Counts the rows of a paragraph with borders from one of them on, for some width, as far as the band goes. Paragraphs that
   share the frame count with it. Finds where the text behind them starts. */
static int box_rows(Flow *flow, FlowLine line, int part, int width, uint32_t *until) {
    const int most = flow->top + flow->height - flow->row, wanted = width == flow->section.width ? 0 : width;
    int rows = 0;
    for (;;) {
        if (part <= 0 && !(line.flags & IS_PICTURE)) line = line_at(flow->sheets, line.start, wanted);
        rows += line.below - part + 1;
        *until = line.next;
        if (line.next == NOWHERE || (line.flags & IS_BREAK)) return rows - line.outside;
        if ((line.flags & IS_LAST) && ((line.flags & HAS_BELOW) ||
            !(paragraph_shape(&flow->sheets->breaker, line.format)->border_sides & SIDE_BELOW))) return rows - line.outside;
        if (rows >= most) return most;
        line = line_at(flow->sheets, line.next, wanted);
        part = first_part(&line);
    }
}

/* Finds the columns that frames leave free along a whole paragraph with borders. */
static void measure_box(Flow *flow, const FlowLine *line, int part) {
    const int row = flow->row, outside = part == first_part(line) ? line->outside_above + ((line->flags & HAS_NOTES_RULE) != 0) : 0;
    int left = flow->free_left, right = left + flow->free_width, width;
    do {
        int rows = box_rows(flow, *line, part, width = right - left, &flow->box_until) - outside, scan = row + outside;
        for (; rows > 0 && scan < flow->top + flow->height; ++scan) {
            find_free(flow, scan, flow->column);
            if (!flow->free_width) continue; /* The text goes on below such a row. */
            --rows;
            if (larger(left, flow->free_left) >= smaller(right, flow->free_left + flow->free_width)) continue; /* On the frame's other side. */
            left = larger(left, flow->free_left);
            right = smaller(right, flow->free_left + flow->free_width);
        }
    } while (right - left < width); /* Narrower, it has more rows, and those can meet another frame. */
    flow->box_column = flow->column;
    flow->box_left = left;
    flow->box_width = right - left;
    find_free(flow, row, flow->column);
}

/* Gives a row of a paragraph with borders the width of all its rows. */
static void fit_box(Flow *flow, const FlowLine *line, int part) {
    if (!flow->frame_count || !paragraph_shape(&flow->sheets->breaker, line->format)->border_sides) return;
    if (line->start >= flow->box_until || flow->box_column != flow->column) measure_box(flow, line, part);
    if (flow->box_left < flow->free_left || flow->box_left + flow->box_width > flow->free_left + flow->free_width) return;
    flow->free_left = flow->box_left;
    flow->free_width = flow->box_width;
}

/* Places a row of ordinary text in the free part of a row. */
static void place_body(Flow *flow, FlowLine *line, int part) {
    const uint32_t whole_next = line->next;
    if (!part && !(line->flags & IS_PICTURE) && flow->free_width != flow->section.width) *line = line_at(flow->sheets, line->start, flow->free_width);
    if (line->flags & IS_POSITIONED) note_frame(flow, line, part, flow->free_left);
    put_piece(flow, line, part, flow->row, flow->free_left, part || (line->flags & IS_PICTURE) ? flow->free_width : line->width, 0);
    ++flow->row;
    ++flow->rows;
    flow->has_body = 1;
    if (!(line->flags & IS_POSITIONED)) flow->bottom = larger(flow->bottom, flow->row);
    next_row(flow, line, part);
    if (!part && line->wanted && line->next != whole_next && flow->at.part == FIRST_ROW && !(line->flags & IS_LAST) && printer_breaks_active()) {
        flow->at.part = 0; /* The rows for tall letters stand above the whole line, not above each part of it. */
        flow->at.width = 0;
    }
    if (!part && (line->flags & ENDS_COLUMN)) { flow->forced_column = 1; flow->row = flow->top + flow->height; }
}

/* Places rows until the band is full, a break comes, or the text ends. */
static void run_plain_flow(Flow *flow) {
    while (!is_reached(&flow->at, &flow->limit)) {
        FlowLine line = line_at(flow->sheets, flow->at.start, flow->at.part == FIRST_ROW ? 0 : flow->at.width);
        const int part = flow->at.part == FIRST_ROW ? first_part(&line) : flow->at.part;
        int is_break, frame;
        /* Without frames every row inside the band is free. An interior plain
           line has no keep, box or break work; place_body advances it identically. */
        if (!part && !line.flags && !flow->frame_count && flow->section.count == 1 &&
            !flow->is_trial && flow->row < flow->top + flow->height && flow->column < flow->last_column) {
            flow->free_left = SHEET_EDGE;
            flow->free_width = flow->section.width;
            /* This is place_body's ordinary-row case. No frame, narrowing,
               position or column break can change its advance. */
            put_piece(flow, &line, 0, flow->row, SHEET_EDGE, line.width, 0);
            ++flow->row;
            ++flow->rows;
            flow->has_body = 1;
            if (flow->row > flow->bottom) flow->bottom = flow->row;
            if (line.below > 0) { flow->at.part = 1; flow->at.width = line.width; }
            else { flow->at.start = line.next; flow->at.part = FIRST_ROW; flow->at.width = 0; }
            continue;
        }
        is_break = (line.flags & IS_BREAK) && !part;
        frame = flow->frame_count ? frame_at(flow, line.start) : -1;
        if ((line.flags & IS_RUNNING) && !is_break) {
            if (!part) put_piece(flow, &line, part, 0, SHEET_EDGE, line.width, PIECE_IS_SOURCE);
            next_row(flow, &line, part);
            continue;
        }
        if (is_break) { place_break(flow, &line); break; }
        if (frame >= 0) {
            if (!place_in_frame(flow, &line, part, frame)) break;
            continue;
        }
        if (!find_row(flow)) break;
        if (!flow->ignores_keeps && (begins_kept(&line, part) || ((line.flags & KEEPS_NEXT) && part == line.below))) {
            keep_together(flow, &line, part);
            if (!find_row(flow)) break;
        }
        fit_box(flow, &line, part);
        place_body(flow, &line, part);
    }
    if (flow->at.start == NOWHERE) flow->is_complete = 1;
}

/* Fills a column while reserving its notes, or resumes notes that came from the sheet before. */
static void run_noted_flow(Flow *flow) {
    while (!is_reached(&flow->at, &flow->limit)) {
        if (flow->sheets->notes && flow->at.start >= document_of(flow->sheets)->main_end) {
            if (!place_endnotes(flow)) break;
            flow->at.start = NOWHERE;
            break;
        }
        FlowLine line = line_at(flow->sheets, flow->at.start, flow->at.part == FIRST_ROW ? 0 : flow->at.width);
        const int part = flow->at.part == FIRST_ROW ? first_part(&line) : flow->at.part;
        int is_break, frame;
        is_break = (line.flags & IS_BREAK) && !part;
        frame = flow->frame_count ? frame_at(flow, line.start) : -1;
        if ((line.flags & IS_RUNNING) && !is_break) {
            if (flow->sheets->notes && !part && !admit_notes(flow, &line)) {
                flow->row = flow->top + flow->height;
                if (!find_row(flow)) break;
                continue;
            }
            if (!part) put_piece(flow, &line, part, 0, SHEET_EDGE, line.width, PIECE_IS_SOURCE);
            next_row(flow, &line, part);
            continue;
        }
        if (is_break) {
            if (flow->sheets->notes && (line.flags & ENDS_SECTION) && !place_endnotes(flow)) break;
            place_break(flow, &line); break;
        }
        if (frame >= 0) {
            if (flow->sheets->notes && !part && !admit_notes(flow, &line)) {
                flow->row = flow->top + flow->height;
                if (!find_row(flow)) break;
                continue;
            }
            if (!place_in_frame(flow, &line, part, frame)) break;
            continue;
        }
        if (!find_row(flow)) break;
        if (!flow->ignores_keeps && (begins_kept(&line, part) || ((line.flags & KEEPS_NEXT) && part == line.below))) {
            keep_together(flow, &line, part);
            if (!find_row(flow)) break;
        }
        fit_box(flow, &line, part);
        if (flow->sheets->notes && !part && !admit_notes(flow, &line)) {
            flow->row = flow->top + flow->height;
            continue;
        }
        place_body(flow, &line, part);
    }
    if (flow->sheets->notes) {
        if (flow->column < flow->last_column) finish_notes(flow);
        if (flow->at.start == NOWHERE && flow->notes.next <= flow->notes.until) {
            flow->at.start = document_of(flow->sheets)->main_end;
            flow->ends_page = 1;
        }
    }
    if (flow->at.start == NOWHERE) flow->is_complete = 1;
}

/* Documents without notes keep their original flow, including its ordinary-line fast path. */
static void run_flow(Flow *flow) {
    if (flow->sheets->notes) run_noted_flow(flow); else run_plain_flow(flow);
}

/* ---- Bands ---- */

/* Begins a flow at the sheet's next row of text. */
static void begin_flow(Flow *flow, Sheets *sheets, Sheet *sheet, const FlowPlace *limit, int top, int column, int height) {
    memset(flow, 0, sizeof *flow);
    flow->sheets = sheets;
    flow->sheet = sheet;
    flow->section = *sheets_section(sheets, sheet->after.first.start);
    flow->frames = sheets->frames;
    flow->frame_count = sheets->frame_count;
    flow->top = flow->row = flow->bottom = top;
    flow->height = height;
    flow->column = column;
    flow->last_column = flow->section.count;
    flow->at = sheet->after.first;
    flow->limit = *limit;
    flow->frame = -1;
    flow->band_start = flow->at.start;
    flow->notes = sheet->after.notes;
    flow->endnotes = sheet->after.endnotes;
    if (sheets->notes) {
        flow->next_number = next_note_number(document_of(sheets), flow->at.start);
        flow->continued_notes = flow->notes.next <= flow->notes.until;
        reserve_notes(flow);
    }
}

/* 1 if a frame that belongs to text elsewhere narrows some rows of a band only partly; else counts its free rows. */
static int is_narrowed(Flow *flow, int wanted, int *height) {
    int row, column, found = 0;
    for (row = flow->top; row < flow->top + flow->height; ++row) {
        int whole = 0, columns = flow->last_column - flow->column;
        for (column = flow->column; column < flow->last_column; ++column) {
            find_free(flow, row, column);
            if (flow->free_width && flow->free_width != flow->section.width) return 1;
            whole += flow->free_width != 0;
        }
        if (whole && whole != columns) return 1;
        if (whole && ++found == wanted) { *height = row - flow->top + 1; return 0; }
    }
    return 1;
}

/* The height at which a plain section divides evenly over its columns, from the number of its rows; or 0 if only laying it
   out can tell. */
static int counted_height(Flow *flow) {
    const int columns = flow->last_column - flow->column;
    FlowPlace at = flow->at;
    long rows = 0;
    int number, height = 0, has_break = 0;
    if (flow->sheets->notes) return 0; /* Notes need the reservations made by the real flow. */
    while (!has_break && at.start != NOWHERE) {
        FlowLine line;
        if (is_reached(&at, &flow->limit)) return 0;
        line = line_at(flow->sheets, at.start, at.part == FIRST_ROW ? 0 : at.width);
        if ((line.flags & (ENDS_PAGE | ENDS_COLUMN | KEEPS_LINES | KEEPS_NEXT)) || frame_at(flow, line.start) >= 0) return 0;
        if (line.flags & ENDS_SECTION) {
            if (line.next != NOWHERE && sheets_section(flow->sheets, line.next)->start) return 0;
            has_break = 1;
            rows += line.above;
        } else if (!(line.flags & IS_RUNNING)) rows += line.below - (at.part == FIRST_ROW ? first_part(&line) : at.part) + 1;
        if (rows > (long)columns * flow->height) return 0;
        at.start = line.next;
        at.part = FIRST_ROW;
    }
    /* Beside frames the break may stand below the last column; without them it has a row of its own. */
    if (!flow->frame_count && has_break) ++rows;
    number = within((int)((rows + columns - 1) / columns), 1, flow->height);
    if (!flow->frame_count) return number;
    return is_narrowed(flow, number, &height) ? 0 : height;
}

/* Runs a copy of a flow in a lower band, to see whether it gets as far. */
static int is_enough(const Flow *begin, int height, const FlowPlace *target) {
    Flow trial = *begin;
    trial.is_trial = 1;
    trial.height = height;
    run_flow(&trial);
    return is_same_place(&trial.at, target);
}

/* Fills a band, in columns of equal length if its section ends in it. */
static void fill_band(Flow *flow) {
    Sheet *sheet = flow->sheet;
    Flow begin = *flow;
    const size_t pieces = sheet->count;
    const int found = flow->sheets->found_count, columns = flow->last_column - flow->column;
    int shortest = 1, longest = flow->height;
    if (columns > 1 && (shortest = counted_height(flow)) != 0) {
        *flow = begin;
        flow->height = shortest;
        run_flow(flow);
        return;
    }
    *flow = begin;
    run_flow(flow);
    if (flow->sheets->notes && (flow->notes.until != begin.notes.until || begin.notes.next <= begin.notes.until ||
        flow->endnotes.until != begin.endnotes.until || begin.endnotes.next <= begin.endnotes.until)) return;
    if (columns == 1 || !flow->is_complete || flow->ends_page || flow->forced_column || flow->has_kept || flow->next_start) return;
    if (!flow->frame_count && begin.at.part == FIRST_ROW) shortest = longest = within((int)((flow->rows + columns - 1) / columns), 1, longest);
    for (shortest = larger(shortest, 1); shortest < longest; ) {
        const int height = shortest + (longest - shortest) / 2;
        if (is_enough(&begin, height, &flow->at)) longest = height; else shortest = height + 1;
    }
    sheet->count = pieces;
    flow->sheets->found_count = found;
    *flow = begin;
    flow->height = shortest;
    run_flow(flow);
}

/* Places the sections of a sheet from its first row on, up to a limit. */
static void compose_sections(Sheets *sheets, Sheet *sheet, const FlowPlace *first, const FlowPlace *limit) {
    int top = sheet->body_top, column = 0;
    Flow flow;
    sheet->after.first = *first;
    sheet->after.notes = sheets->first_notes;
    sheet->after.endnotes = sheets->first_endnotes;
    sheet->after.starts_section = sheet->after.is_empty = 0;
    sheet->count = 0;
    sheets->found_count = 0;
    while (!is_reached(&sheet->after.first, limit) && top < sheet->body_top + sheet->body_height) {
        const SheetSection *section = sheets_section(sheets, sheet->after.first.start);
        const int room = smaller(sheet->body_height, section->height) - (top - sheet->body_top);
        if (column >= section->count || room <= 0) break;
        begin_flow(&flow, sheets, sheet, limit, top, column, room);
        fill_band(&flow);
        sheet->after.first = flow.at;
        sheet->after.notes = flow.notes;
        sheet->after.endnotes = flow.endnotes;
        sheet->after.starts_section = flow.is_complete && flow.at.start != NOWHERE;
        if (flow.ends_page || !flow.is_complete || flow.next_start >= 2) break;
        if (flow.next_start == 1) column = flow.column + 1;
        else { top = flow.bottom; column = 0; }
    }
}

/* ---- Frames ---- */

/* Where a frame stands on one axis: a distance, or one of Word's codes. */
static int axis_place(int32_t value, int start, int extent, int size, int32_t scale, int32_t divisor, int middle) {
    if (value >= 0) return start + (int)(value * scale / (divisor < 1 ? 1 : divisor));
    if (value == middle) return start + (extent - size) / 2;
    if (value == middle - 1) return start + extent - size;
    return start;
}

/* Counts the rows of a paragraph from one of them on, and finds its end. */
static int count_rows(Sheets *sheets, const FlowPlace *first, uint32_t *end) {
    FlowPlace at = *first;
    int rows = 0;
    for (;;) {
        const FlowLine line = line_at(sheets, at.start, at.part == FIRST_ROW ? 0 : at.width);
        rows += line.below - (at.part == FIRST_ROW ? first_part(&line) : at.part) + 1;
        *end = line.next;
        if ((line.flags & IS_LAST) || line.next == NOWHERE) return rows;
        if (rows > MOST_FRAME_ROWS) { *end = paragraph_next(&sheets->breaker.text, line.start); return rows; }
        at.start = line.next;
        at.part = FIRST_ROW;
    }
}

/* The position settings of the paragraph at a place. */
static void read_position(Sheets *sheets, uint32_t place, int *values) {
    size_t length;
    int value;
    const uint8_t *bytes = shown_bytes(sheets, format_of_paragraph(&sheets->breaker.text, place), &length);
    for (value = 0; value < POSITION_VALUES; ++value) values[value] = paragraph_extra(bytes, length, CHANGE_POSITION, value);
}

/* 1 if two paragraphs, one behind the other, have the same place on the page. */
static int share_position(Sheets *sheets, uint32_t one, uint32_t other) {
    int first[POSITION_VALUES], second[POSITION_VALUES];
    if (text_byte(&sheets->breaker.text, other - 1) == LETTER_BREAK) return 0;
    if (!paragraph_shape(&sheets->breaker, format_of_paragraph(&sheets->breaker.text, one))->is_positioned) return 0;
    read_position(sheets, one, first);
    read_position(sheets, other, second);
    return !memcmp(first, second, sizeof first);
}

/* Works out a frame's place on the sheet, for the rows it has. */
static void measure_frame(Sheets *sheets, const Sheet *sheet, const FlowPlace *sheet_first, Frame *frame) {
    const SheetSection *section = sheets_section(sheets, frame->first.start);
    const unsigned format = format_of_paragraph(&sheets->breaker.text, frame->first.start);
    const int column = SHEET_EDGE + frame->column * (section->width + section->gap);
    int position[POSITION_VALUES], across, start, extent, is_page;
    read_position(sheets, frame->first.start, position);
    frame->width = frame_width(sheets, section, format, frame->first.start);
    section = sheets_section(sheets, frame->first.start);
    across = position[POSITION_ACROSS];
    /* Odd pages lie on the right: their inside edge is the left one. */
    if (across == -83 || across == -84) across = (across == -83) == (sheet->number % 2 == 1) ? -80 : -82;
    start = position[POSITION_ACROSS_FROM] == 2 ? SHEET_EDGE - section->left_margin : position[POSITION_ACROSS_FROM] == 1 ? SHEET_EDGE : column;
    extent = position[POSITION_ACROSS_FROM] == 2 ? section->paper_width : position[POSITION_ACROSS_FROM] == 1 ? section->whole : section->width;
    frame->left = within(axis_place(across, start, extent, frame->width, section->whole, section->text_twips, -81), SHEET_EDGE, SHEET_EDGE + section->whole - 1);
    is_page = position[POSITION_DOWN_FROM] == 1;
    frame->top = axis_place(position[POSITION_DOWN], is_page ? 0 : section->top_margin, is_page ? section->paper_height : section->height,
                            frame->height, 1, TWIPS_PER_ROW, -72);
    if (frame->first.start == sheet_first->start && sheet_first->part == FIRST_ROW && frame->first.start) {
        const uint32_t above = sheets->breaker.hides_hidden ? screen_place_above(&sheets->breaker, frame->first.start) :
            sheets->breaker.is_paper ? paper_place_above(&sheets->breaker, frame->first.start) : frame->first.start - 1;
        if (above != NOWHERE && share_position(sheets, above, frame->first.start)) frame->top = sheet->body_top;
    }
    frame->top = within(frame->top, 0, sheet->height);
    frame->gap_across = position[POSITION_DISTANCE] > 0 ? (int)(((int32_t)position[POSITION_DISTANCE] * section->whole + section->text_twips - 1) / section->text_twips) : 0;
    frame->gap_down = position[POSITION_DISTANCE] > 0 ? (position[POSITION_DISTANCE] + TWIPS_PER_ROW - 1) / TWIPS_PER_ROW : 0;
}

/* Adds the rest of a frame that began on the sheet before; it goes on at the top. */
static void find_continued_frame(Sheets *sheets, const Sheet *sheet, const FlowPlace *first) {
    const FlowLine line = line_at(sheets, first->start, first->part == FIRST_ROW ? 0 : first->width);
    Frame *frame;
    if (!(line.flags & IS_POSITIONED) || ((line.flags & BEGINS) && (first->part == FIRST_ROW || first->part == first_part(&line)))) return;
    if (sheets->found_count == MOST_FRAMES) --sheets->found_count;
    memmove(sheets->found + 1, sheets->found, (size_t)sheets->found_count * sizeof *sheets->found);
    ++sheets->found_count;
    frame = &sheets->found[0];
    memset(frame, 0, sizeof *frame);
    frame->first = *first;
    frame->last = first->start;
    frame->is_continued = 1;
    frame->left = SHEET_EDGE;
    frame->top = sheet->body_top;
    frame->width = line.width;
}

/* Measures the frames met on a sheet, and joins neighbours with the same position. */
static void measure_frames(Sheets *sheets, const Sheet *sheet, const FlowPlace *first) {
    int number, count = 0;
    find_continued_frame(sheets, sheet, first);
    for (number = 0; number < sheets->found_count; ++number) {
        Frame frame = sheets->found[number], *before = count ? &sheets->found[count - 1] : NULL;
        frame.height = count_rows(sheets, &frame.first, &frame.end);
        if (before && before->end == frame.first.start && share_position(sheets, before->last, frame.first.start)) {
            const int top = before->top;
            before->height += frame.height;
            before->end = frame.end;
            before->last = frame.first.start;
            measure_frame(sheets, sheet, first, before);
            if (before->is_continued) before->top = top;
            continue;
        }
        if (!frame.is_continued) measure_frame(sheets, sheet, first, &frame);
        sheets->found[count++] = frame;
    }
    sheets->found_count = count;
}

/* Takes over frames that weren't known, or have grown. Returns 1 if there were any. */
static int add_frames(Sheets *sheets) {
    int number, is_new = 0;
    for (number = 0; number < sheets->found_count; ++number) {
        const Frame *found = &sheets->found[number];
        int place = 0;
        while (place < sheets->frame_count && sheets->frames[place].first.start < found->first.start) ++place;
        if (place < sheets->frame_count && sheets->frames[place].first.start == found->first.start) {
            Frame *known = &sheets->frames[place];
            if (found->end <= known->end) continue;
            known->end = found->end;
            known->height = found->height;
            known->last = found->last;
        } else {
            if (sheets->frame_count == MOST_FRAMES) continue;
            memmove(&sheets->frames[place + 1], &sheets->frames[place], (size_t)(sheets->frame_count - place) * sizeof *sheets->frames);
            sheets->frames[place] = *found;
            ++sheets->frame_count;
        }
        is_new = 1;
    }
    return is_new;
}

/* Lays a sheet out again until all frames on it are known and text runs around them. */
static void resolve_frames(Sheets *sheets, Sheet *sheet, const FlowPlace *first) {
    FlowPlace limit;
    int tries, number;
    limit.start = NOWHERE;
    limit.part = FIRST_ROW;
    limit.width = 0;
    measure_frames(sheets, sheet, first);
    add_frames(sheets);
    for (tries = 0; tries <= MOST_FRAMES + 1; ++tries) {
        int is_cut = 0;
        compose_sections(sheets, sheet, first, &limit);
        /* A frame can push its own paragraph to the next sheet. The text is only ever cut earlier, so this comes to an end. */
        for (number = 0; number < sheets->frame_count; ++number)
            if (is_reached(&sheets->frames[number].first, &sheet->after.first) && sheets->frames[number].first.start < limit.start) {
                limit = sheets->frames[number].first;
                is_cut = 1;
            }
        if (is_cut) {
            while (sheets->frame_count && is_reached(&sheets->frames[sheets->frame_count - 1].first, &limit)) --sheets->frame_count;
            continue;
        }
        measure_frames(sheets, sheet, first);
        if (!add_frames(sheets)) return;
    }
}

/* ---- Headers and footers ---- */

/* How far a header moves out if it is measured from the edge of the paper. */
static int header_shift(Sheets *sheets, const SheetSection *section, uint32_t start) {
    size_t length;
    const uint8_t *bytes = shown_bytes(sheets, format_of_paragraph(&sheets->breaker.text, start), &length);
    int shift = section->left_margin;
    if (!paragraph_extra(bytes, length, CHANGE_HEADER, HEADER_FROM_EDGE)) return 0;
    for (;;) {
        const FlowLine line = line_at(sheets, start, 0);
        shift = smaller(shift, line.left);
        if ((line.flags & IS_LAST) || line.next == NOWHERE) return shift;
        start = line.next;
    }
}

/* Puts the rows of a header or footer on a sheet. Returns how many there are. */
static int copy_running(Sheets *sheets, Sheet *sheet, uint32_t start, int top) {
    const int shift = header_shift(sheets, &sheet->section, start);
    int rows = 0;
    Flow flow;
    memset(&flow, 0, sizeof flow);
    flow.sheets = sheets;
    flow.sheet = sheet;
    flow.top = sheet->body_top - 1; /* Band -1. */
    for (;;) {
        const FlowLine line = line_at(sheets, start, 0);
        int part;
        for (part = first_part(&line); part <= line.below && rows < MOST_PAGE_ROWS; ++part, ++rows)
            if (part || !(line.flags & IS_BREAK))
                put_piece(&flow, &line, part, within(top + rows, 0, sheet->height), SHEET_EDGE - shift, line.width, PIECE_IS_COPY);
        if ((line.flags & IS_LAST) || line.next == NOWHERE || rows >= MOST_PAGE_ROWS) return rows;
        start = line.next;
    }
}

/* Goes through the headers and footers of a sheet. The first time it measures the room they take; then it places them. */
static void add_running(Sheets *sheets, Sheet *sheet, int starts_section, int is_measuring) {
    enum { FOOTER = 1, ODD = 2, EVEN = 4, FIRST = 8 };
    int header_rows = 0, footer_rows = 0, bottom, old_top = sheet->body_top;
    size_t number = first_mark(sheets, sheet->section.from);
    const size_t pieces = sheet->count;
    for (; number < sheets->mark_count && sheets->marks[number].start < sheet->section.until; ++number) {
        const Mark mark = sheets->marks[number];
        int *used = mark.kind & FOOTER ? &footer_rows : &header_rows;
        if ((mark.kind & MARK_POSITIONED) || !(mark.kind & (starts_section ? FIRST : sheet->number % 2 ? ODD : EVEN))) continue;
        *used += copy_running(sheets, sheet, mark.start, (mark.kind & FOOTER ? sheet->section.footer_row : sheet->section.header_row) + *used);
    }
    if (!is_measuring) return;
    sheet->count = pieces;
    if (!header_rows && !footer_rows) return;
    bottom = smaller(old_top + sheet->section.height, footer_rows ? sheet->section.footer_row : sheet->height);
    if (header_rows) sheet->body_top = larger(old_top, sheet->section.header_row + header_rows);
    sheet->body_height = larger(bottom - sheet->body_top, 1);
}

/* Gives the headers' and footers' own places in the text those of their copies, or the row where they would stand. */
static void place_sources(const Sheets *sheets, Sheet *sheet) {
    size_t number, copy;
    for (number = 0; number < sheet->count; ++number) {
        SheetPiece *piece = &sheet->pieces[number];
        if (!(piece->flags & PIECE_IS_SOURCE)) continue;
        copy = first_mark(sheets, piece->start + 1);
        piece->row = (int16_t)within(copy && (sheets->marks[copy - 1].kind & 1) ? sheet->section.footer_row : sheet->section.header_row, 0, sheet->height);
        for (copy = 0; copy < sheet->count; ++copy) {
            const SheetPiece *other = &sheet->pieces[copy];
            if (!(other->flags & PIECE_IS_COPY) || other->start != piece->start || other->part != piece->part) continue;
            piece->row = other->row;
            piece->left = other->left;
            piece->band = other->band;
            break;
        }
    }
}

/* ---- Sheets ---- */

/* 1 if there is a header, footer or frame in the section around the top of a sheet. */
static int needs_margins(Sheets *sheets, const SheetSection *section) {
    size_t number;
    find_marks(sheets, section->until);
    number = first_mark(sheets, section->from);
    return number < sheets->mark_count && sheets->marks[number].start < section->until;
}

/* Works out what follows a sheet, if its last section must start on an odd or even page. */
static void begin_next_sheet(Sheets *sheets, Sheet *sheet) {
    SheetPoint *after = &sheet->after;
    after->top = sheet->top + (uint32_t)sheet->height + SHEET_GAP;
    after->number = (uint16_t)sheet->number;
    after->is_empty = 0;
    if (after->starts_section && after->first.start != NOWHERE) {
        const unsigned start = sheets_section(sheets, after->first.start)->start, page = sheet->index + 2;
        after->is_empty = ((start == 3 && page % 2 == 0) || (start == 4 && page % 2));
    }
}

/* Page numbers can take more room now, or less. */
static void follow_digits(Sheets *sheets, unsigned number) {
    const int digits = 1 + (number >= 10) + (number >= 100) + (number >= 1000) + (number >= 10000);
    sheets->breaker.page = number;
    if (digits != sheets->digits) forget_lines(sheets);
    sheets->digits = digits;
}

/* Lays out the sheet that starts at a point. */
static void compose_sheet(Sheets *sheets, Sheet *sheet, unsigned index, SheetPoint point) {
    FlowPlace limit;
    sheets->seen = point.seen;
    sheets->narrow_from = NOWHERE;
    sheets->narrow_until = 0;
    sheet->tried_count = 0;
    sheet->index = index;
    sheet->top = point.top;
    sheet->count = 0;
    sheet->number = point.number + 1u;
    sheet->section = *sheets_section(sheets, point.first.start);
    sheet->height = sheet->body_height = sheet->section.height;
    sheet->body_top = 1;
    sheet->after = point;
    sheets->first_notes = point.notes;
    sheets->first_endnotes = point.endnotes;
    if (point.is_empty) { /* Nothing is printed on it, and the section still begins. */
        sheet->section.number_place = 0;
        begin_next_sheet(sheets, sheet);
        sheet->after.is_empty = 0;
        return;
    }
    if (point.starts_section && sheet->section.first_number != 65535u) sheet->number = sheet->section.first_number;
    follow_digits(sheets, sheet->number);
    if (needs_margins(sheets, &sheet->section)) {
        sheet->body_top = larger(sheet->section.top_margin, 1);
        sheet->height = larger(sheet->section.paper_height, sheet->section.height + sheet->body_top);
        add_running(sheets, sheet, point.starts_section, 1);
    }
    limit.start = NOWHERE;
    limit.part = FIRST_ROW;
    limit.width = 0;
    sheets->frame_count = 0;
    compose_sections(sheets, sheet, &point.first, &limit);
    find_continued_frame(sheets, sheet, &point.first);
    if (sheets->found_count) {
        if (sheets->found[0].is_continued) { /* It is found once more there. */
            --sheets->found_count;
            memmove(sheets->found, sheets->found + 1, (size_t)sheets->found_count * sizeof *sheets->found);
        }
        resolve_frames(sheets, sheet, &point.first);
    }
    add_running(sheets, sheet, point.starts_section, 0);
    find_marks(sheets, sheet->after.first.start); /* Another section can begin on this sheet, with headers of its own. */
    place_sources(sheets, sheet);
    sheet->after.seen = sheets->seen;
    sheet->narrow_from = sheets->narrow_from;
    sheet->narrow_until = sheets->narrow_until;
    begin_next_sheet(sheets, sheet);
}

/* Finds a kept sheet, or NULL. */
static Sheet *kept_sheet(Sheets *sheets, unsigned index) {
    int number;
    for (number = 0; number < SHEETS_KEPT; ++number)
        if (sheets->kept[number].is_known && sheets->kept[number].index == index) return &sheets->kept[number];
    return NULL;
}

/* Lays out a sheet in the place of the one that wasn't used for the longest time. */
static Sheet *new_sheet(Sheets *sheets, unsigned index, SheetPoint point) {
    Sheet *sheet = &sheets->kept[0];
    int number;
    for (number = 1; number < SHEETS_KEPT; ++number)
        if (!sheets->kept[number].is_known || (sheet->is_known && sheets->kept[number].used < sheet->used)) sheet = &sheets->kept[number];
    sheet->is_known = 1;
    sheet->used = ++sheets->clock;
    sheets->composed = sheet;
    compose_sheet(sheets, sheet, index, point);
    sheets->composed = NULL;
    if (sheets->is_stopped) sheet->is_known = 0;
    return sheet;
}

/* Drops every second point, so that there is room again. */
static void thin_out(Sheets *sheets) {
    size_t number;
    for (number = 0; number * 2 < sheets->stored; ++number) {
        const unsigned is_unsure = number && sheets->points[number * 2 - 1].is_unsure;
        sheets->points[number] = sheets->points[number * 2];
        sheets->points[number].is_unsure |= is_unsure;
    }
    sheets->stored = number;
    sheets->every *= 2;
}

/* Remembers where a sheet starts. */
static void add_point(Sheets *sheets, unsigned index, const SheetPoint *point) {
    enum { FEWEST_POINTS = 16 };
    size_t number;
    if (index % sheets->every) return;
    number = index / sheets->every;
    /* A larger point with note cursors must still fit in the allotted scratch pages. */
    if (number == MOST_POINTS || number == MOST_POINT_PAGES * (STORE_PAGE / sizeof *point)) {
        thin_out(sheets);
        if (index % sheets->every) return;
        number = index / sheets->every;
    }
    if (number >= sheets->stored) {
        if (!memory_grow((void **)&sheets->points, &sheets->point_room, number + 1, sizeof *point)) {
            if (number < FEWEST_POINTS) { sheets->has_failed = 1; return; }
            thin_out(sheets); /* Going back to a sheet then takes longer, but all of them can still be reached. */
            if (index % sheets->every) return;
            number = index / sheets->every;
        }
        sheets->stored = number + 1;
    }
    sheets->points[number] = *point;
}

/* 1 if the sheet behind a new one starts as it did before the last edit: then so do all others. */
static int meets_old_sheets(const Sheets *sheets, unsigned index, const SheetPoint *point) {
    const SheetPoint *old;
    if (index % sheets->every || index / sheets->every >= sheets->stored) return 0;
    old = &sheets->points[index / sheets->every];
    return is_same_place(&old->first, &point->first) && !memcmp(&old->notes, &point->notes, sizeof old->notes) &&
        !memcmp(&old->endnotes, &point->endnotes, sizeof old->endnotes) && old->top == point->top && old->number == point->number &&
        old->starts_section == point->starts_section && old->is_empty == point->is_empty;
}

/* Trusts the points again from one on, up to the next that an edit made unsure. */
static void trust_points(Sheets *sheets, size_t number) {
    sheets->points[number].is_unsure = 0;
    while (number + 1 < sheets->stored && !sheets->points[number + 1].is_unsure) ++number;
    sheets->known = (unsigned)number * sheets->every + 1;
}

/* Takes notice of a sheet whose end wasn't known. */
static void learn_from(Sheets *sheets, const Sheet *sheet) {
    const unsigned next = sheet->index + 1;
    if (next < sheets->known || sheets->is_settled) return;
    if (sheet->after.first.start == NOWHERE) {
        sheets->is_settled = 1;
        sheets->known = sheets->total = next;
        sheets->stored = (next - 1) / sheets->every + 1;
        return;
    }
    if (meets_old_sheets(sheets, next, &sheet->after)) {
        trust_points(sheets, next / sheets->every);
        return;
    }
    add_point(sheets, next, &sheet->after);
    /* The old point behind it followed from the one that was replaced. */
    if (next / sheets->every + 1 < sheets->stored) sheets->points[next / sheets->every + 1].is_unsure = 1;
    sheets->known = next + 1;
    if (sheets->total < sheets->known) sheets->total = sheets->known;
}

const Sheet *sheet_get(Sheets *sheets, unsigned index) {
    Sheet *sheet = kept_sheet(sheets, index);
    unsigned number;
    if (sheet) { sheet->used = ++sheets->clock; return sheet; }
    if (sheets->is_settled && index >= sheets->known) return NULL;
    number = index < sheets->known ? index : sheets->known - 1;
    /* Goes on from the last sheet before it whose start is known. */
    for (sheet = NULL; number % sheets->every && !sheet; ) if ((sheet = kept_sheet(sheets, --number)) != NULL) break;
    if (!sheet) sheet = kept_sheet(sheets, number);
    if (!sheet) sheet = new_sheet(sheets, number, sheets->points[number / sheets->every]);
    for (;;) {
        if (sheets->is_stopped) return NULL;
        learn_from(sheets, sheet);
        if (number == index) break;
        if (sheet->after.first.start == NOWHERE) return NULL;
        ++number;
        { Sheet *next = kept_sheet(sheets, number); sheet = next ? next : new_sheet(sheets, number, sheet->after); }
    }
    sheet->used = ++sheets->clock;
    return sheet;
}

unsigned sheets_skip_to(const Sheets *sheets, unsigned index, unsigned number, unsigned *largest) {
    while (index % sheets->every == 0 && index + sheets->every < sheets->known) {
        const SheetPoint *point = &sheets->points[index / sheets->every];
        const unsigned before = point->number, last = point[1].number;
        if (last != before + sheets->every) break; /* A section begins its numbers anew somewhere in between. */
        if (number > before && number <= last) break;
        if (*largest < last) *largest = last;
        index += sheets->every;
    }
    return index;
}

/* Let foreground navigation stop even while a previously counted page is being laid out again. */
const Sheet *sheet_get_stoppable(Sheets *sheets, unsigned index, int (*must_stop)(void)) {
    const Sheet *sheet;
    int (*saved_stop)(void) = sheets->must_stop;
    sheets->must_stop = must_stop;
    sheets->is_stopped = 0;
    sheet = sheet_get(sheets, index);
    if (sheets->is_stopped) sheet = NULL;
    sheets->must_stop = saved_stop;
    sheets->is_stopped = 0;
    return sheet;
}

void sheets_watch(Sheets *sheets, int (*must_stop)(void)) { sheets->must_stop = must_stop; }
int sheets_stopped(const Sheets *sheets) { return sheets->is_stopped; }

/* Changes to the other list of lines, or back. */
static void change_lines(Sheets *sheets) {
    FlowLine *const lines = sheets->lines;
    const int digits = sheets->digits;
    if (!sheets->other_lines) return;
    sheets->lines = sheets->other_lines;
    sheets->digits = sheets->other_digits;
    sheets->other_lines = lines;
    sheets->other_digits = digits;
}

int sheets_settle(Sheets *sheets, int (*must_stop)(void)) {
    if (sheets->is_settled) return 1;
    if (!sheets->other_lines) {
        sheets->other_lines = memory_resize(NULL, LINES_KEPT * sizeof *sheets->lines);
        sheets->are_others_old = 1;
    }
    change_lines(sheets);
    if (sheets->are_others_old && sheets->other_lines) forget_lines(sheets);
    sheets->are_others_old = 0;
    sheets->must_stop = must_stop;
    sheet_get(sheets, sheets->known - 1);
    sheets->must_stop = NULL;
    sheets->is_stopped = 0;
    change_lines(sheets);
    if (sheets->is_settled) {
        memory_free(sheets->other_lines);
        sheets->other_lines = NULL;
    }
    return sheets->is_settled;
}

unsigned sheets_known(const Sheets *sheets) { return sheets->total; }
unsigned sheets_certain(const Sheets *sheets) { return sheets->known; }
int sheets_all_certain(const Sheets *sheets) { return sheets->is_settled; }
int sheets_failed(const Sheets *sheets) { return sheets->has_failed; }
LineBreaker *sheets_breaker(Sheets *sheets) { sheets->plain_valid = 0; return &sheets->breaker; }

/* The last known sheet that starts at or before a row, or whose text starts at or before a place. */
static unsigned known_before(const Sheets *sheets, uint32_t wanted, int is_row) {
    size_t low = 0, high = (sheets->known - 1) / sheets->every + 1;
    while (high - low > 1) {
        const size_t middle = low + (high - low) / 2;
        if ((is_row ? sheets->points[middle].top : sheets->points[middle].first.start) <= wanted) low = middle; else high = middle;
    }
    return (unsigned)low * sheets->every;
}

const Sheet *sheet_at_row(Sheets *sheets, uint32_t row) {
    unsigned index = known_before(sheets, row, 1);
    const Sheet *sheet = sheet_get(sheets, index);
    while (sheet && row >= sheet->after.top) {
        const Sheet *next = sheet_get(sheets, ++index);
        if (!next) return sheet_get(sheets, index - 1);
        sheet = next;
    }
    return sheet;
}

int sheets_reach(Sheets *sheets, uint32_t place) {
    const Sheet *last;
    if (sheets->is_settled || sheets->points[(sheets->known - 1) / sheets->every].first.start > place) return 1;
    last = sheet_get(sheets, sheets->known - 1);
    return !last || place < last->after.first.start;
}

const SheetSection *sheet_paper(Sheets *sheets, unsigned index) {
    const Sheet *sheet = kept_sheet(sheets, index);
    if (!sheet && index < sheets->known) {
        const unsigned before = index / sheets->every, behind = before + (index % sheets->every != 0);
        const SheetSection *section = sheets_section(sheets, sheets->points[before].first.start);
        if (behind == before || (behind * sheets->every < sheets->known && sheets->points[behind].first.start < section->until)) return section;
    }
    if (!sheet) sheet = sheet_get(sheets, index);
    return sheet ? &sheet->section : NULL;
}

/* The row on a sheet whose text has a place, or NULL. */
static const SheetPiece *find_piece(const Sheet *sheet, uint32_t place) {
    const SheetPiece *best = NULL;
    size_t number;
    for (number = 0; number < sheet->count; ++number) {
        const SheetPiece *piece = &sheet->pieces[number];
        if ((piece->flags & PIECE_IS_COPY) || piece->start > place) continue;
        if ((piece->flags & PIECE_HAS_TEXT) && (!best || piece->start > best->start)) best = piece;
    }
    return best;
}

const Sheet *sheet_with(Sheets *sheets, uint32_t place, const SheetPiece **piece) {
    if (sheets->notes && place >= document_of(sheets)->main_end) {
        const Document *document = document_of(sheets);
        size_t link;
        unsigned index, order = 0;
        uint32_t reference;
        const SheetPiece *number_piece;
        const Sheet *number_sheet;
        for (link = 0; link < document->link_count && document->links[link].place <= place; ++link)
            order += document->links[link].kind == NOTE_TEXT;
        reference = note_reference(document, order);
        number_sheet = reference < document->main_end ? sheet_with(sheets, reference, &number_piece) : NULL;
        for (index = number_sheet ? number_sheet->index : 0; ; ++index) {
            const Sheet *sheet = sheet_get(sheets, index);
            size_t number;
            *piece = NULL;
            if (!sheet) return NULL;
            for (number = 0; number < sheet->count; ++number) {
                const SheetPiece *candidate = &sheet->pieces[number];
                uint32_t next;
                unsigned format;
                if (!(candidate->flags & PIECE_HAS_TEXT) || (candidate->flags & PIECE_IS_COPY) ||
                    candidate->start < document_of(sheets)->main_end || candidate->start > place) continue;
                piece_facts(sheets, sheet, candidate, &next, &format);
                if (next > place) { *piece = candidate; return sheet; }
            }
        }
    }
    unsigned index = known_before(sheets, place, 0);
    const Sheet *sheet = sheet_get(sheets, index);
    while (sheet && sheet->after.first.start <= place) {
        const Sheet *next = sheet_get(sheets, ++index);
        if (!next) { sheet = sheet_get(sheets, --index); break; }
        sheet = next;
    }
    for (*piece = NULL; sheet; sheet = index ? sheet_get(sheets, --index) : NULL) {
        *piece = find_piece(sheet, place);
        if (*piece || !index) return sheet; /* Else it starts with rows below the text of the line, or is empty. */
    }
    return NULL;
}

void sheets_find_numbers(Sheets *sheets, const uint32_t *places, uint16_t *numbers, uint8_t *styles, int count) {
    int number;
    for (number = 0; number < count; ++number) {
        const SheetPiece *piece;
        const Sheet *sheet = sheet_with(sheets, places[number], &piece);
        numbers[number] = (uint16_t)(sheet ? sheet->number : 0);
        styles[number] = (uint8_t)(sheet ? sheet->section.number_style : 0);
        if (!sheet) sheets->has_failed = 1;
    }
}

TextLine piece_line(Sheets *sheets, const Sheet *sheet, const SheetPiece *piece) {
    follow_digits(sheets, sheet->number);
    return break_line(sheets, piece->start, piece->part || piece->kind != ROW_TEXT ? 0 : piece->width);
}

void piece_facts(Sheets *sheets, const Sheet *sheet, const SheetPiece *piece, uint32_t *next, unsigned *format) {
    FlowLine line = sheets->lines[line_slot(piece->start, 0)]; /* Usually the line was broken in its own width. */
    follow_digits(sheets, sheet->number);
    if (line.start != piece->start || line.wanted || line.width != piece->width) line = line_at(sheets, piece->start, piece->part || piece->kind != ROW_TEXT ? 0 : piece->width);
    *next = line.next;
    *format = line.format;
}

/* ---- Page numbers ---- */

/* Writes a number in digits. */
static void put_digits(char *text, unsigned number) {
    char digits[6];
    int count = 0;
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
}

void write_page_number(char *text, unsigned number, int style) {
    static const struct { uint16_t value; char letters[3]; } numerals[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"},
        {90, "xc"}, {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
    char *scan = text;
    unsigned kind;
    *text = 0;
    if ((style == 1 || style == 2) && number && number < 4000) {
        for (kind = 0; kind < sizeof numerals / sizeof *numerals; ++kind)
            for (; number >= numerals[kind].value; number -= numerals[kind].value) strcat(text, numerals[kind].letters);
    } else if ((style == 3 || style == 4) && number && number <= 260) {
        for (kind = 0; kind <= (number - 1) / 26; ++kind) text[kind] = (char)('a' + (number - 1) % 26); /* After z comes aa. */
        text[kind] = 0;
    } else put_digits(text, number);
    if (style == 1 || style == 3) for (; *scan; ++scan) if (*scan >= 'a' && *scan <= 'z') *scan = (char)(*scan - 32);
}

/* ---- Beginning, and after an edit ---- */

/* 1 if there is a header, footer or frame in a stretch of the text. */
static int has_mark(const Sheets *sheets, uint32_t from, uint32_t to) {
    const size_t number = first_mark(sheets, from);
    return number < sheets->mark_count && sheets->marks[number].start <= to;
}

/* 1 if there is a header or footer in a stretch of the text: other sheets show it too. */
static int has_running(const Sheets *sheets, uint32_t from, uint32_t to) {
    size_t number = first_mark(sheets, from);
    for (; number < sheets->mark_count && sheets->marks[number].start <= to; ++number) if (!(sheets->marks[number].kind & MARK_POSITIONED)) return 1;
    return 0;
}

/* Counts the footnotes. */
static unsigned count_notes(const Document *document) {
    size_t number;
    unsigned found = 0;
    for (number = 0; number < document->link_count; ++number) found += document->links[number].kind == NOTE_NUMBER;
    return found;
}

/* Begins breaking lines in a document as it is now. */
static void begin_lines(Sheets *sheets, const Document *document, int unit) {
    sheets->plain_valid = 0;
    if (unit) lines_begin_paper(&sheets->breaker, document, unit); else lines_begin(&sheets->breaker, document);
    sheets->notes = count_notes(document);
    sheets->has_section = 0;
    sheets->length = document->length;
    sheets->section_ends = document->section_ends;
}

/* Begins sheets for the screen, or for paper if there is a unit. */
static Sheets *begin_sheets(const Document *document, int unit) {
    Sheets *sheets = memory_resize(NULL, sizeof *sheets);
    SheetPoint first;
    if (!sheets) return NULL;
    memset(sheets, 0, sizeof *sheets);
    memset(&first, 0, sizeof first);
    first.first.part = FIRST_ROW;
    first.notes.next = 1;
    first.endnotes.next = 1;
    first.starts_section = 1;
    sheets->every = 1;
    sheets->lines = memory_resize(NULL, LINES_KEPT * sizeof *sheets->lines);
    if (!sheets->lines) { memory_free(sheets); return NULL; }
    begin_lines(sheets, document, unit);
    forget_lines(sheets);
    if (unit) first.first.start = paper_paragraph(&sheets->breaker, 0);
    else if (sheets->breaker.hides_hidden) first.first.start = screen_paragraph(&sheets->breaker, 0);
    if (first.first.start == NOWHERE) first.first.start = 0; /* All is hidden: one empty line stays. */
    add_point(sheets, 0, &first);
    sheets->known = sheets->total = 1;
    if (sheets->has_failed) { sheets_free(sheets); return NULL; }
    return sheets;
}

Sheets *sheets_begin(const Document *document) { return begin_sheets(document, 0); }
Sheets *sheets_begin_paper(const Document *document, int unit) { return begin_sheets(document, unit); }

void sheets_free(Sheets *sheets) {
    int number;
    if (!sheets) return;
    for (number = 0; number < SHEETS_KEPT; ++number) memory_free(sheets->kept[number].pieces);
    memory_free(sheets->lines);
    memory_free(sheets->other_lines);
    memory_free(sheets->points);
    memory_free(sheets->marks);
    memory_free(sheets);
}

/* Finds the headers, footers and frames in a changed stretch again, and moves those behind it along. */
static void renew_marks(Sheets *sheets, uint32_t from, uint32_t old_end, uint32_t added) {
    const uint32_t start = paragraph_start(&sheets->breaker.text, from);
    const size_t first = first_mark(sheets, start);
    size_t last = first, count;
    const uint32_t marked = sheets->marked;
    Mark *later = NULL;
    if (marked <= start) return;
    while (last < sheets->mark_count && sheets->marks[last].start <= old_end) ++last;
    count = sheets->mark_count - last;
    if (count) later = memory_resize(NULL, count * sizeof *later);
    if (count && !later) count = 0;
    if (count) memcpy(later, sheets->marks + last, count * sizeof *later);
    sheets->mark_count = first;
    sheets->marked = start;
    if (marked > old_end && (count || last == sheets->mark_count)) {
        find_marks(sheets, old_end + added + 1);
        for (last = 0; last < count; ++last) {
            Mark mark = later[last];
            mark.start += added;
            if (sheets->mark_count && sheets->marks[sheets->mark_count - 1].start >= mark.start) continue;
            if (memory_grow((void **)&sheets->marks, &sheets->mark_room, sheets->mark_count + 1, sizeof mark)) sheets->marks[sheets->mark_count++] = mark;
        }
        if (marked + added > sheets->marked) sheets->marked = marked + added;
    }
    memory_free(later);
}

/* 1 if an edit from a place on leaves an earlier line as it was. A line depends on its paragraph's format, which can come from
   another one if the two were joined, and on the text up to a line's length behind it. */
static int is_untouched(const Sheets *sheets, const FlowLine *line, uint32_t paragraph, unsigned format, uint32_t from) {
    if (line->next == NOWHERE) return 0;
    if (line->next < paragraph) return 1;
    return line->start >= paragraph && line->format == format && line_reach(sheets, line) < from;
}

/* The kept lines that an edit moves or can change. There are few near the end of a text, and a slow PC takes long to look at all. */
typedef struct { uint8_t slots[LINES_KEPT]; int count; } NearLines;

/* Finds those lines, in the order in which they can be moved: so most slots are empty before a line moves there. */
static void find_near_lines(const Sheets *sheets, NearLines *near_lines, uint32_t paragraph, unsigned format, uint32_t from, int is_more) {
    const FlowLine *line = is_more ? sheets->lines + LINES_KEPT - 1 : sheets->lines;
    const int step = is_more ? -1 : 1;
    int slot = is_more ? LINES_KEPT - 1 : 0, left;
    near_lines->count = 0;
    for (left = LINES_KEPT; left; --left, slot += step, line += step)
        if (line->start != NOWHERE && !is_untouched(sheets, line, paragraph, format, from)) near_lines->slots[near_lines->count++] = (uint8_t)slot;
}

/* Moves those that start behind a place along with the text, and forgets the others. */
static void move_near_lines(Sheets *sheets, const NearLines *near_lines, uint32_t place, uint32_t added) {
    uint8_t moved[LINES_KEPT];
    int number, count = 0;
    for (number = 0; number < near_lines->count; ++number) {
        FlowLine *const old = &sheets->lines[near_lines->slots[number]];
        FlowLine line;
        size_t slot;
        if (old->flags & IS_MOVED) continue; /* Another line has come here. */
        line = *old;
        old->start = NOWHERE;
        if (line.start == NOWHERE || line.start <= place) continue;
        line.start += added;
        if (line.next != NOWHERE) line.next += added;
        line.flags |= IS_MOVED;
        slot = line_slot(line.start, line.wanted);
        sheets->lines[slot] = line;
        moved[count++] = (uint8_t)slot;
    }
    while (count) sheets->lines[moved[--count]].flags &= (uint16_t)~IS_MOVED;
}

/* Moves the kept lines behind an edit along, and forgets those it can have changed: from the last line of the paragraph
   before, whose frame can go on in the next, to the first of the one behind. `start` is where the edited paragraph starts. */
static void renew_lines(Sheets *sheets, uint32_t start, uint32_t from, uint32_t old_end, uint32_t added) {
    TextReader *text = &sheets->breaker.text;
    const uint32_t last = paragraph_next(text, old_end + added) - added;
    NearLines near_lines;
    find_near_lines(sheets, &near_lines, start, format_of_paragraph(text, start), from, (int32_t)added > 0);
    move_near_lines(sheets, &near_lines, last >= old_end ? last : old_end - 1, added);
}

/* 1 if an edit certainly left the format of the paragraph around it alone. Only a kept line still tells what it was. */
static int has_same_format(Sheets *sheets, uint32_t place) {
    const unsigned format = format_of_paragraph(&sheets->breaker.text, place);
    size_t slot;
    for (slot = 0; slot < LINES_KEPT; ++slot) {
        const FlowLine *line = &sheets->lines[slot];
        if (line->start != NOWHERE && line->start <= place && line->next > place) return line->format == format;
    }
    return 0;
}

/* The last known sheet whose start doesn't depend on the text from a place on. */
static unsigned unchanged_before(const Sheets *sheets, uint32_t place) {
    size_t number = 0;
    while ((number + 1) * sheets->every < sheets->known && sheets->points[number + 1].seen < place) ++number;
    return (unsigned)number * sheets->every;
}

/* ---- Edits that leave all lines where they are ---- */

/* The new place of an old one outside the edited text: the start of a line there stays. */
static uint32_t moved_place(uint32_t place, uint32_t from, uint32_t added) {
    return place <= from || place == NOWHERE ? place : place + added;
}

/* 1 if a line on a sheet can have been changed by an edit; `next` is where the following one starts. */
static int is_near(const SheetPiece *piece, uint32_t next, uint32_t from) {
    return piece->start <= from && (next == NOWHERE || next + 2u * (uint32_t)piece->width + 2 >= from);
}

/* Where the line behind a piece starts, by the pieces that follow. */
static uint32_t next_start(const Sheet *sheet, size_t number) {
    const uint32_t start = sheet->pieces[number].start;
    for (; number < sheet->count && !(sheet->pieces[number].flags & PIECE_IS_COPY); ++number)
        if (sheet->pieces[number].start != start) return sheet->pieces[number].start;
    return sheet->after.first.start;
}

/* 1 if text is among lines that were tried in several widths, and those were too many to follow them through an edit. */
static int is_beside_frame(const Sheet *sheet, uint32_t from, uint32_t to) {
    return sheet->tried_count > MOST_TRIED && from <= sheet->narrow_until && to >= sheet->narrow_from;
}

/* The line that starts at a place, if it was broken before in this width and is still kept; or NULL. */
static const FlowLine *kept_line(const Sheets *sheets, uint32_t start, int wanted) {
    const FlowLine *line = &sheets->lines[line_slot(start, wanted)];
    return line->start == start && line->wanted == wanted ? line : NULL;
}

/* 1 if an edit at a place can change a line that was tried. */
static int is_tried_near(const TriedLine *tried, uint32_t place) { return tried->start <= place && tried->reach >= place; }

/* 1 if all lines that were tried around an edited stretch are kept, and none of them starts within it. */
static int has_tried_lines(const Sheets *sheets, const Sheet *sheet, uint32_t from, uint32_t old_end) {
    int number;
    for (number = 0; number < sheet->tried_count && number < MOST_TRIED; ++number) {
        const TriedLine *tried = &sheet->tried[number];
        if (tried->start > from && tried->start < old_end) return 0;
        if (is_tried_near(tried, from) && !kept_line(sheets, tried->start, tried->wanted)) return 0;
    }
    return 1;
}

void sheets_expect_edit(Sheets *sheets, unsigned index, uint32_t place) {
    const Sheet *sheet = kept_sheet(sheets, index);
    size_t number;
    int tried;
    if (!sheet || is_beside_frame(sheet, place, place)) return;
    for (tried = 0; tried < sheet->tried_count && tried < MOST_TRIED; ++tried) {
        const TriedLine *line = &sheet->tried[tried];
        if (!is_tried_near(line, place) || kept_line(sheets, line->start, line->wanted)) continue;
        follow_digits(sheets, sheet->number);
        line_at(sheets, line->start, line->wanted);
    }
    for (number = 0; number < sheet->count; ++number) {
        const SheetPiece *piece = &sheet->pieces[number];
        if (piece->part || (piece->flags & PIECE_IS_COPY) || piece->start > place || kept_line(sheets, piece->start, 0)) continue;
        if (is_near(piece, next_start(sheet, number), place)) {
            follow_digits(sheets, sheet->number);
            line_at(sheets, piece->start, 0);
        }
    }
}

/* The kept sheet with an edited place, if no other sheet's layout can depend on the text there and all lines around it are kept. */
static const Sheet *edited_sheet(const Sheets *sheets, uint32_t from, uint32_t old_end) {
    const Sheet *sheet = NULL;
    size_t number;
    int kept;
    if (sheets->every != 1) return NULL;
    for (kept = 0; kept < SHEETS_KEPT && !sheet; ++kept) {
        sheet = &sheets->kept[kept];
        if (!sheet->is_known || sheet->index >= sheets->known || is_beside_frame(sheet, from, old_end) || sheet->after.first.start <= from ||
            sheet->after.first.start < old_end || (sheet->index && sheets->points[sheet->index].seen >= from)) sheet = NULL;
    }
    for (number = 0; sheet && number < sheet->count; ++number) {
        const SheetPiece *piece = &sheet->pieces[number];
        if (piece->start > from && piece->start < old_end) return NULL;
        if (!piece->part && !(piece->flags & PIECE_IS_COPY) && piece->start <= from && is_near(piece, next_start(sheet, number), from) && !kept_line(sheets, piece->start, 0)) return NULL;
    }
    return sheet && has_tried_lines(sheets, sheet, from, old_end) ? sheet : NULL;
}

/* Moves all that is known of the text behind an edit. */
static void move_places(Sheets *sheets, uint32_t from, uint32_t added) {
    size_t number;
    int kept, tried;
    for (number = 0; number < sheets->stored; ++number) {
        SheetPoint *point = &sheets->points[number];
        point->first.start = moved_place(point->first.start, from, added);
        point->seen = moved_place(point->seen, from, added);
    }
    for (number = 0; number < sheets->mark_count; ++number) sheets->marks[number].start = moved_place(sheets->marks[number].start, from, added);
    sheets->marked = moved_place(sheets->marked, from, added);
    for (kept = 0; kept < SHEETS_KEPT; ++kept) {
        Sheet *sheet = &sheets->kept[kept];
        if (!sheet->is_known) continue;
        sheet->section.from = moved_place(sheet->section.from, from, added);
        sheet->section.until = moved_place(sheet->section.until, from, added);
        sheet->after.first.start = moved_place(sheet->after.first.start, from, added);
        sheet->after.seen = moved_place(sheet->after.seen, from, added);
        sheet->narrow_from = moved_place(sheet->narrow_from, from, added);
        sheet->narrow_until = moved_place(sheet->narrow_until, from, added);
        for (number = 0; number < sheet->count; ++number) sheet->pieces[number].start = moved_place(sheet->pieces[number].start, from, added);
        for (tried = 0; tried < sheet->tried_count && tried < MOST_TRIED; ++tried) {
            sheet->tried[tried].start = moved_place(sheet->tried[tried].start, from, added);
            sheet->tried[tried].reach = moved_place(sheet->tried[tried].reach, from, added);
        }
    }
}

/* Most letters typed change no line's end or height. Then all sheets stay as they are, and only places in the text move.
   The lines around the edit are broken again to find that out. Returns ALL_MOVED if it is so, LINES_MOVED if only the kept
   lines were moved, and else 0. */
enum { LINES_MOVED = 1, ALL_MOVED };
static int move_only(Sheets *sheets, uint32_t from, uint32_t old_end, uint32_t added, uint32_t behind) {
    enum { MOST_CHANGED = 24 };
    TextReader *text = &sheets->breaker.text;
    const uint32_t start = paragraph_start(text, from);
    const unsigned format = format_of_paragraph(text, start);
    NearLines near_lines;
    FlowLine changed[MOST_CHANGED];
    int count = 0, number;
    if (!edited_sheet(sheets, from, old_end) || has_running(sheets, start, old_end)) return 0;
    if (!behind && from <= start) return 0; /* The last paragraph can get its first letter, or lose it. */
    find_near_lines(sheets, &near_lines, start, format, from, (int32_t)added > 0);
    for (number = 0; number < near_lines.count; ++number) {
        const FlowLine *line = &sheets->lines[near_lines.slots[number]];
        if (line->start >= larger_place(old_end, from + 1)) continue;
        if (line->start > from || count == MOST_CHANGED) return 0;
        changed[count++] = *line;
    }
    move_near_lines(sheets, &near_lines, from, added);
    for (number = 0; number < count; ++number) {
        const FlowLine *old = &changed[number], line = line_at(sheets, old->start, old->wanted);
        if (line.next != moved_place(old->next, from, added) || line.width != old->width || line.below != old->below || line.above != old->above ||
            line.outside != old->outside || line.format != old->format || line.flags != old->flags) return LINES_MOVED;
    }
    move_places(sheets, from, added);
    return ALL_MOVED;
}

/* Moves one place along behind an edit; 0 means that its note hasn't begun. */
static void move_note(SheetNotes *notes, uint32_t old_end, uint32_t added) {
    if (notes->at.start && notes->at.start != NOWHERE && notes->at.start >= old_end) notes->at.start += added;
}

/* Moves the places where unfinished notes go on, after an edit in the body before them. The kept sheets' own are needed too, since
   a sheet can stay as it is. */
static void move_notes(Sheets *sheets, uint32_t old_end, uint32_t added) {
    size_t number;
    for (number = 0; number < sheets->stored; ++number) {
        move_note(&sheets->points[number].notes, old_end, added);
        move_note(&sheets->points[number].endnotes, old_end, added);
    }
    for (number = 0; number < SHEETS_KEPT; ++number) {
        move_note(&sheets->kept[number].after.notes, old_end, added);
        move_note(&sheets->kept[number].after.endnotes, old_end, added);
    }
}

void sheets_edited(Sheets *sheets, uint32_t from, uint32_t behind) {
    const Document *document = document_of(sheets);
    const uint32_t old_end = sheets->length - behind, added = document->length - sheets->length;
    const unsigned section_ends = sheets->section_ends, notes = sheets->notes;
    uint32_t start, changed_from, unchanged_from;
    size_t number;
    unsigned index;
    int is_changed = 1, changes_section, is_line_moved = 0;
    begin_lines(sheets, document, sheets->breaker.is_paper ? sheets->breaker.unit : 0);
    sheets->are_others_old = 1;
    /* Letters in the body only push the words of the notes along; all else about notes stays as it is. */
    if (notes && notes == sheets->notes && from <= document->main_end && behind >= document->length - document->main_end)
        move_notes(sheets, old_end, added);
    else if (notes || sheets->notes) {
        SheetPoint first;
        if (notes == sheets->notes && from > document->main_end) {
            unsigned order = 0;
            uint32_t reference = 0;
            for (number = 0; number < document->link_count; ++number) {
                const Link *link = &document->links[number];
                if (link->kind != NOTE_TEXT) continue;
                if (link->place > from) break;
                ++order;
            }
            if (order) reference = note_reference(document, order);
            index = unchanged_before(sheets, reference);
            sheets->known = index + 1;
            sheets->stored = index / sheets->every + 1;
            sheets->is_settled = 0;
            forget_lines(sheets);
            for (number = 0; number < SHEETS_KEPT; ++number)
                if (sheets->kept[number].index >= index) sheets->kept[number].is_known = 0;
            return;
        }
        memset(&first, 0, sizeof first);
        first.first.part = FIRST_ROW;
        first.notes.next = 1;
        first.endnotes.next = 1;
        first.starts_section = 1;
        if (sheets->breaker.is_paper) first.first.start = paper_paragraph(&sheets->breaker, 0);
        else if (sheets->breaker.hides_hidden) first.first.start = screen_paragraph(&sheets->breaker, 0);
        if (first.first.start == NOWHERE) first.first.start = 0;
        sheets->points[0] = first;
        sheets->known = sheets->total = sheets->stored = 1;
        sheets->mark_count = 0;
        sheets->marked = 0;
        sheets->is_settled = 0;
        forget_lines(sheets);
        for (number = 0; number < SHEETS_KEPT; ++number) sheets->kept[number].is_known = 0;
        return;
    }
    if (section_ends == sheets->section_ends && notes == sheets->notes) {
        const int result = move_only(sheets, from, old_end, added, behind);
        if (result == ALL_MOVED) return;
        is_line_moved = result == LINES_MOVED;
    }
    /* At the end of the text the paragraph before can become the last one, or cease to be. */
    start = paragraph_start(&sheets->breaker.text, behind || !from ? from : from - 1);
    /* A new format changes the whole paragraph. */
    changed_from = has_same_format(sheets, behind || !from ? from : from - 1) ? from : start;
    changes_section = has_mark(sheets, start, old_end);
    renew_marks(sheets, from, old_end, added);
    if (notes == sheets->notes) renew_lines(sheets, start, from, is_line_moved ? old_end + added : old_end, is_line_moved ? 0 : added);
    changes_section = changes_section || section_ends != sheets->section_ends || has_mark(sheets, start, old_end + added);
    if (changes_section || notes != sheets->notes) forget_lines(sheets);
    index = unchanged_before(sheets, changed_from);
    if (changes_section) { /* A break or a header changes its whole section, and how the one before ends. */
        const unsigned first = known_before(sheets, section_from(document, start), 0);
        if (index > (first ? first - 1 : 0)) index = first ? first - 1 : 0;
        index -= index % sheets->every;
    }
    sheets->known = index + 1;
    sheets->is_settled = 0;
    unchanged_from = changes_section ? sheets_section(sheets, smaller_place(old_end + added, document->length))->until : old_end + added;
    for (number = index / sheets->every + 1; number < sheets->stored; ++number) {
        uint32_t *first = &sheets->points[number].first.start, *seen = &sheets->points[number].seen;
        /* Sheets that start in the changed text can't be met again, and the first one behind it has to be. */
        if (is_changed) sheets->points[number].is_unsure = 1;
        is_changed = *first < old_end || *first == NOWHERE || *first + added < unchanged_from;
        if (*seen != NOWHERE) *seen += added;
        *first = *first < old_end || *first == NOWHERE || *first + added < unchanged_from ? NOWHERE : *first + added;
    }
    for (number = 0; number < SHEETS_KEPT; ++number) sheets->kept[number].is_known = 0;
}

/* ---- What is kept while there are no sheets ---- */

/* A sum of what decides about the pages besides the text and its formats. The numbers of notes and lists follow from the links. */
static uint32_t sum_of_settings(const Document *document) {
    uint32_t sum = document->shown_sheet;
    size_t number;
    sum = sum * 31 + document->final_section;
    sum = sum * 31 + (unsigned)document->code_page;
    sum = sum * 31 + document->text_form;
    sum = sum * 31 + (document->options[4] | (unsigned)document->options[5] << 8);
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        sum = sum * 31 + link->kind;
        sum = sum * 31 + link->value;
        sum = sum * 31 + link->name;
        sum = sum * 31 + link->action;
    }
    return sum;
}

/* Checks note positions as well as settings when no recorded edit explains their movement. */
static uint32_t sum_of_notes(const Document *document) {
    uint32_t sum = 0;
    size_t number;
    for (number = 0; number < document->link_count; ++number) {
        const Link *link = &document->links[number];
        if (link->kind == NOTE_NUMBER || link->kind == NOTE_TEXT) sum = sum * 31 + link->place;
    }
    return sum;
}

/* The day of the year. */
static int present_day(void) {
    const time_t now = time(NULL);
    const struct tm *clock = localtime(&now);
    return clock ? clock->tm_yday : -1;
}

/* 1 if what was kept can still be used, after its edits are followed. */
static int is_still_good(const KeptSheets *kept, const Document *document, int unit) {
    return kept->is_valid && kept->unit == unit && !strcmp(kept->printer, printer_file()) && (kept->has_edits || kept->length == document->length) &&
        (!kept->clock_fields || kept->day == present_day()) && kept->sum == sum_of_settings(document) &&
        (kept->has_edits || kept->note_sum == sum_of_notes(document));
}

/* Writes a list to pages of the scratch file, as many items to each as fit whole. Pages that are right already stay as they
   are, so that the disk has less to do. Returns 0 if there is no room. */
static int keep_list(uint32_t *pages, unsigned *page_count, unsigned most_pages, const void *items, size_t count, size_t item_size) {
    const size_t on_page = STORE_PAGE / item_size;
    const uint8_t *bytes = items;
    unsigned number;
    for (number = 0; count; ++number) {
        const size_t taken = count < on_page ? count : on_page, length = taken * item_size;
        size_t available;
        const uint8_t *old;
        if (number == most_pages) return 0;
        if (number == *page_count) {
            const uint32_t page = store_new_page();
            if (page == NO_ROOM) return 0;
            pages[(*page_count)++] = page;
        }
        old = store_view(SCRATCH, pages[number], &available);
        if ((!old || available < length || memcmp(old, bytes, length)) && !store_write(pages[number], bytes, length)) return 0;
        bytes += length;
        count -= taken;
    }
    return 1;
}

/* Reads such a list again. */
static int take_list(const uint32_t *pages, void *items, size_t count, size_t item_size) {
    const size_t on_page = STORE_PAGE / item_size;
    uint8_t *bytes = items;
    for (; count; ++pages) {
        const size_t taken = count < on_page ? count : on_page;
        if (!store_read(SCRATCH, *pages, bytes, taken * item_size)) return 0;
        bytes += taken * item_size;
        count -= taken;
    }
    return 1;
}

/* Takes over what was kept. Returns 0 if it can't be read or there is no memory. */
static int take_kept(Sheets *sheets, const KeptSheets *kept) {
    if (!memory_grow((void **)&sheets->points, &sheets->point_room, kept->stored, sizeof *sheets->points)) return 0;
    if (kept->mark_count && !memory_grow((void **)&sheets->marks, &sheets->mark_room, kept->mark_count, sizeof *sheets->marks)) return 0;
    if (!take_list(kept->point_pages, sheets->points, kept->stored, sizeof *sheets->points) ||
        !take_list(kept->mark_pages, sheets->marks, kept->mark_count, sizeof *sheets->marks)) return 0;
    sheets->stored = kept->stored;
    sheets->mark_count = kept->mark_count;
    sheets->marked = kept->marked;
    sheets->known = kept->known;
    sheets->every = kept->every;
    sheets->total = kept->total;
    sheets->is_settled = kept->is_settled;
    sheets->clock_fields = kept->clock_fields;
    return 1;
}

/* Follows all edits since the sheets were kept, as if they were one. No lines are kept, so sheets_edited() goes back to the start
   of the first edited paragraph: that also covers words behind long hidden text, which line_reach() knows nothing about. */
static void follow_kept_edits(Sheets *sheets, const KeptSheets *kept) {
    const uint32_t length = document_of(sheets)->length;
    const uint32_t from = smaller_place(kept->from, smaller_place(kept->length, length));
    const uint32_t behind = smaller_place(kept->behind, smaller_place(kept->length, length) - from);
    uint32_t start;
    sheets->length = kept->length;
    sheets_edited(sheets, from, behind);
    start = paper_paragraph(&sheets->breaker, 0); /* The first paragraphs can be hidden now, or shown. */
    sheets->points[0].first.start = start == NOWHERE ? 0 : start;
}

Sheets *sheets_begin_kept(const Document *document, int unit, const KeptSheets *kept) {
    Sheets *sheets = sheets_begin_paper(document, unit);
    if (!sheets || !kept || !is_still_good(kept, document, unit)) return sheets;
    if (!take_kept(sheets, kept)) {
        sheets_free(sheets);
        return sheets_begin_paper(document, unit);
    }
    if (kept->has_edits) follow_kept_edits(sheets, kept);
    return sheets;
}

void sheets_keep(Sheets *sheets, KeptSheets *kept) {
    const Document *document = document_of(sheets);
    kept->is_valid = kept->has_edits = 0;
    kept->clock_fields = sheets->clock_fields | sheets->breaker.clock_fields;
    if (kept->clock_fields & CLOCK_TIME) kept->is_useless = 1; /* In a minute lines may break elsewhere. */
    if (sheets->has_failed || kept->is_useless) return;
    if (!keep_list(kept->point_pages, &kept->point_page_count, MOST_POINT_PAGES, sheets->points, sheets->stored, sizeof *sheets->points) ||
        !keep_list(kept->mark_pages, &kept->mark_page_count, MOST_MARK_PAGES, sheets->marks, sheets->mark_count, sizeof *sheets->marks)) {
        kept->is_useless = 1;
        return;
    }
    strcpy(kept->printer, printer_file());
    kept->unit = sheets->breaker.unit;
    if (kept->clock_fields) kept->day = present_day();
    kept->length = document->length;
    kept->sum = sum_of_settings(document);
    kept->note_sum = sum_of_notes(document);
    kept->known = sheets->known;
    kept->every = sheets->every;
    kept->total = sheets->total;
    kept->stored = sheets->stored;
    kept->mark_count = sheets->mark_count;
    kept->marked = sheets->marked;
    kept->is_settled = sheets->is_settled;
    kept->is_valid = 1;
}

/* Lays out one sheet after another, until all are known or a key waits. */
static void settle_ahead(Sheets *sheets, int (*must_stop)(void)) {
    sheets->must_stop = must_stop;
    while (!sheets->is_settled && !sheets->has_failed && !sheets->is_stopped) {
        sheet_get(sheets, sheets->known - 1);
        if (!sheets->is_stopped) sheets->is_stopped = must_stop();
    }
    sheets->must_stop = NULL;
    sheets->is_stopped = 0;
}

void sheets_work_ahead(const Document *document, KeptSheets *kept, int (*must_stop)(void)) {
    const int is_measured = printer_is_measured(), unit = is_measured ? 1 : TWIPS_PER_COLUMN, was_active = printer_breaks_active();
    Sheets *sheets;
    if (kept->is_useless || (kept->is_settled && !kept->has_edits && is_still_good(kept, document, unit))) return;
    if (!store_has_plenty()) {
        if (!was_active) printer_breaks(0); /* Widths that were loaded ahead. */
        return;
    }
    if (must_stop()) return; /* On DOS this code may just have been read from the disk. */
    if (is_measured && !printer_load_widths(must_stop)) {
        if (!must_stop()) kept->is_useless = 1; /* Print Preview will say what is wrong. */
        return;
    }
    printer_use_widths(1);
    sheets = sheets_begin_kept(document, unit, kept);
    if (sheets) {
        settle_ahead(sheets, must_stop);
        if (sheets->has_failed) kept->is_useless = 1;
        sheets_keep(sheets, kept);
        sheets_free(sheets);
    }
    printer_use_widths(was_active);
}
