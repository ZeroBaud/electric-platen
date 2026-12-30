/* Breaks text into screen lines for Draft view, as the C++ version did.
 * Where a line starts depends on all lines before it in the paragraph. In a very long paragraph, going back to its
 * beginning would mean reading it all, so there the lines are counted from a place not far before. Lines that start at
 * different words soon come to break at the same ones, so this hardly shows. */
#include "lines.h"
#include "lines_parts.h"
#include "paper_lines.h"
#include "scan.h"
#include "properties.h"
#include "styles.h"
#include "printer.h"
#include "codepage.h"
#include "view_settings.h"
#include <string.h>

/* Word measures in twips, 1440 to the inch. */
enum { TWIPS_PER_COLUMN = 144, TWIPS_PER_ROW = 240, USUAL_WIDTH = 8640, HALF_INCH = 720 };
/* How far back a paragraph's start is looked for, and where else to begin. */
enum { FAR_BACK = 3200, NEAR_BACK = 2048, BACK_STEP = 1024, LONGEST_WORD = 80, MOST_KEPT = 64 };
enum { MOST_ROWS = 6000 };
/* Letters that stand for a value if their format marks them as special. */
enum { FIELD_PAGE = 1, FIELD_DATE, FIELD_TIME, FIELD_ANNOTATION, FIELD_NOTE };
#define NEVER 0xFFFFFFFFul

enum { REMEMBERED_LINES = 24 };
int (*lines_hidden_progress)(uint32_t place); /* No calls on the ordinary visible-text path. */
int lines_hidden_cancelled;
static LineBreaker *remembering; /* Only the Draft window may reuse these lines. */
static TextLine remembered_lines[REMEMBERED_LINES]; /* Complete results, indexed by their start. */
static unsigned remembered_count, remembered_next; /* Valid entries, and which one is replaced next. Forgotten when the text, the view or page numbers change. */

/* Enables bounded reuse for the Draft window, forgetting all earlier results. */
void lines_remember(LineBreaker *breaker) {
    remembering = breaker;
    remembered_count = remembered_next = 0;
}

/* Gets ready to break a document's lines for the screen. */
void lines_begin(LineBreaker *breaker, const Document *document) {
    unsigned tab = document->options[4] | (unsigned)document->options[5] << 8;
    if (remembering == breaker) remembered_count = remembered_next = 0;
    memset(breaker, 0, sizeof *breaker);
    breaker->unit = TWIPS_PER_COLUMN;
    breaker->hides_hidden = !view_settings.hidden_text;
    if (!tab) tab = HALF_INCH;
    breaker->tab_columns = (int)((tab + TWIPS_PER_COLUMN / 2u) / TWIPS_PER_COLUMN);
    if (breaker->tab_columns < 1) breaker->tab_columns = 1;
    reader_begin(&breaker->text, document, 0);
}

void lines_begin_paper(LineBreaker *breaker, const Document *document, int unit) {
    enum { WIDEST_TAB = 31680 };
    unsigned tab = document->options[4] | (unsigned)document->options[5] << 8;
    lines_begin(breaker, document);
    breaker->is_paper = 1;
    breaker->hides_hidden = 0;
    breaker->unit = unit;
    if (!tab) tab = HALF_INCH;
    if (unit == 1) breaker->tab_columns = tab > WIDEST_TAB ? WIDEST_TAB : (int)tab;
}

/* A number, or the nearest one between two limits. */
static int within(int value, int lowest, int highest) { return value < lowest ? lowest : value > highest ? highest : value; }

const uint8_t *letters_shown_at(LineBreaker *breaker, uint32_t place, size_t *length) {
    const unsigned sheet = breaker->text.document->shown_sheet, format = letter_format_at(&breaker->text, place, NULL);
    const unsigned paragraph = sheet && !format ? format_of_paragraph(&breaker->text, place) : 0;
    return format_bytes(LETTER_FORMATS, shown_letters(sheet, format, paragraph), length);
}

/* ---- Sections ---- */

/* Twips to the nearest whole column or row. Nothing is wider than Word's widest paper, of 22 inches. */
static int cells_from(long twips, int size) {
    enum { WIDEST = 31680 };
    if (twips > WIDEST && size == 1) return WIDEST;
    return (int)(twips < 0 ? -((-twips + size / 2) / size) : (twips + size / 2) / size);
}

/* A number of 16 bits in a section's format, or what Word takes if the format is shorter. */
static unsigned section_value(const Document *document, unsigned format, size_t place, size_t size, unsigned usual) {
    size_t length;
    const uint8_t *bytes = format_bytes(SECTION_FORMATS, shown_section(document->shown_sheet, format), &length);
    if (length < place + size) return usual;
    return size == 1 ? bytes[place] : bytes[place] | (unsigned)bytes[place + 1] << 8;
}

enum { TEXT_COLUMNS = 65 }; /* The width of a plain text, which stores none: 6.5 inches. */

int has_plain_page(const Document *document) {
    return document->text_form && !(document->text_form & TEXT_FROM_WORD) && !document->final_section;
}

/* The width of a section's column of text, in columns of the screen. */
static int width_of_section(const Document *document, unsigned format, int unit) {
    const unsigned twips = section_value(document, format, 14, 2, USUAL_WIDTH);
    const int columns = cells_from((long)twips, unit);
    if (has_plain_page(document)) return TEXT_COLUMNS * (TWIPS_PER_COLUMN / unit);
    return columns < 1 ? 1 : columns;
}

/* The rows of text on a section's pages. */
static int height_of_section(const Document *document, unsigned format) {
    enum { USUAL_HEIGHT = 12960 };
    const int rows = (int)(((unsigned long)section_value(document, format, 10, 2, USUAL_HEIGHT) + TWIPS_PER_ROW / 2) / TWIPS_PER_ROW);
    return rows < 1 ? 1 : rows;
}

/* The format of the last section, which no break ends. */
static unsigned last_section(const Document *document) { return document->final_section ? document->final_section - 1u : 0; }

/* The first break behind a place that ends a section, or NULL. */
static const Link *section_end(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place + 1);
    for (; number < document->link_count; ++number) if (document->links[number].kind == SECTION_END) return &document->links[number];
    return NULL;
}

uint32_t section_around(const Document *document, uint32_t place, const uint8_t **bytes, size_t *length) {
    const Link *end = section_end(document, place);
    *bytes = format_bytes(SECTION_FORMATS, shown_section(document->shown_sheet, end ? end->value : last_section(document)), length);
    return end ? end->place : NEVER;
}

int widest_section(const Document *document) {
    int widest = width_of_section(document, last_section(document), TWIPS_PER_COLUMN);
    size_t number;
    for (number = 0; number < document->link_count; ++number) {
        if (document->links[number].kind == SECTION_END) {
            const int width = width_of_section(document, document->links[number].value, TWIPS_PER_COLUMN);
            if (width > widest) widest = width;
        }
    }
    return widest;
}

int section_whole(const Document *document, uint32_t place) {
    const Link *end = section_end(document, place);
    const unsigned format = end ? end->value : last_section(document);
    const int widest = widest_section(document), columns = (int)section_value(document, format, 17, 1, 1);
    long whole = width_of_section(document, format, TWIPS_PER_COLUMN);
    if (columns > 1) whole = whole * columns + (long)cells_from((long)section_value(document, format, 22, 2, 0), TWIPS_PER_COLUMN) * (columns - 1);
    return whole < widest ? (int)whole : widest;
}

unsigned section_number(const Document *document, uint32_t place) {
    unsigned found = 1;
    size_t number;
    for (number = 0; number < document->link_count && document->links[number].place <= place; ++number)
        if (document->links[number].kind == SECTION_END) ++found;
    return found;
}

void section_behind(const Document *document, uint32_t place, unsigned *number, unsigned *columns) {
    const Link *end = section_end(document, place);
    *number = section_number(document, place);
    *columns = section_value(document, end ? end->value : last_section(document), 17, 1, 1);
    if (!*columns) *columns = 1;
}

unsigned section_start(const Document *document, uint32_t place) {
    const Link *end = section_end(document, place);
    return section_value(document, end ? end->value : last_section(document), 1, 1, 0) & 7;
}

/* Finds the size of the section around a place. Returns its width. */
static int find_width(LineBreaker *breaker, uint32_t place) {
    const Document *document = breaker->text.document;
    const Link *end;
    if (breaker->section_width && place >= breaker->section_from && place < breaker->section_until) return breaker->section_width;
    end = section_end(document, place);
    breaker->section_from = place;
    breaker->section_until = end ? end->place : NEVER;
    breaker->section_width = width_of_section(document, end ? end->value : last_section(document), breaker->unit);
    breaker->section_height = height_of_section(document, end ? end->value : last_section(document));
    return breaker->section_width;
}

/* ---- Paragraph formats ---- */

/* A measurement from a paragraph's format. All but the first line's indent can't be below zero. */
static int measured(const uint8_t *bytes, size_t length, int property, int size) {
    const int value = paragraph_property(bytes, length, property);
    if (property == INDENT_FIRST || (property == LINE_SPACING && value == SPACING_AUTO)) return cells_from(value, size);
    return cells_from((long)(uint16_t)value, size);
}

/* Reads the tab stops and puts them in order. */
static void read_tabs(ParagraphShape *shape, const uint8_t *bytes, size_t length, int unit) {
    enum { TABS_PLACE = 22, TAB_SIZE = 4 };
    size_t place = TABS_PLACE;
    for (; shape->tab_count < MOST_TABS && place + 1 < length; place += TAB_SIZE) {
        const unsigned twips = bytes[place] | (unsigned)bytes[place + 1] << 8;
        const unsigned kind = place + 2 < length ? bytes[place + 2] : 0;
        int at = shape->tab_count;
        ScreenTab stop;
        if (!twips) return;
        stop.column = cells_from((long)twips, unit);
        stop.kind = (uint8_t)(kind & 7);
        stop.leader = (uint8_t)(kind >> 3 & 3);
        for (; at && shape->tabs[at - 1].column > stop.column; --at) shape->tabs[at] = shape->tabs[at - 1];
        shape->tabs[at] = stop;
        ++shape->tab_count;
    }
}

/* Reads the parts of a format that hold its frame, shading and place on the page. Word 5.0 file format,
   19 May 1989, appendix PAP: bytes 16 to 19 and 104. */
static void read_frame(ParagraphShape *shape, const uint8_t *bytes, size_t length) {
    enum { FRAME_PLACE = 16, SIDES_PLACE, SHADE_PLACE, WHOLE_FORMAT = 108, VERTICAL_PLACE = 104, IN_LINE = 0xFFBA };
    if (length <= FRAME_PLACE) return;
    shape->running = bytes[FRAME_PLACE] & 15;
    shape->border_kind = bytes[FRAME_PLACE] >> 4 & 3;
    shape->border_style = bytes[FRAME_PLACE] >> 6;
    if (shape->border_kind == 1) shape->border_sides = 15;
    else if (shape->border_kind == 2 && length > SIDES_PLACE) shape->border_sides = bytes[SIDES_PLACE] & 15;
    if (length > SHADE_PLACE) shape->shading = bytes[SHADE_PLACE] & 127;
    shape->is_positioned = length >= WHOLE_FORMAT && !properties_use_style(bytes, length) && !shape->running &&
                           (bytes[VERTICAL_PLACE] | (unsigned)bytes[VERTICAL_PLACE + 1] << 8) != IN_LINE;
}

/* The shapes found last. Neighbouring paragraphs take turns with a few formats, and their shapes take long to work out. */
enum { REMEMBERED_SHAPES = 6 };
typedef struct {
    unsigned format, sheet, closings; /* What it was worked out from, */
    int unit;                         /* and for which unit, or 0 if there is none yet. */
    ParagraphShape shape;
} RememberedShape;
static RememberedShape remembered_shapes[REMEMBERED_SHAPES];
static unsigned newest_shape;

const ParagraphShape *paragraph_shape(LineBreaker *breaker, unsigned format) {
    const unsigned sheet = breaker->text.document->shown_sheet, closings = styles_closings();
    RememberedShape *remembered = &remembered_shapes[newest_shape];
    ParagraphShape *shape;
    unsigned number;
    size_t length;
    const uint8_t *bytes;
    if (remembered->format == format && remembered->unit == breaker->unit && remembered->sheet == sheet && remembered->closings == closings) return &remembered->shape;
    for (number = 0, remembered = remembered_shapes; number < REMEMBERED_SHAPES; ++number, ++remembered) {
        if (remembered->format != format || remembered->unit != breaker->unit || remembered->sheet != sheet || remembered->closings != closings) continue;
        newest_shape = number;
        return &remembered->shape;
    }
    if (++newest_shape == REMEMBERED_SHAPES) newest_shape = 0;
    remembered = &remembered_shapes[newest_shape];
    shape = &remembered->shape;
    memset(shape, 0, sizeof *shape);
    bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(breaker->text.document->shown_sheet, format), &length);
    remembered->format = format;
    remembered->sheet = sheet;
    remembered->closings = closings;
    remembered->unit = breaker->unit;
    shape->border_left = measured(bytes, length, INDENT_LEFT, breaker->unit);
    shape->border_right = measured(bytes, length, INDENT_RIGHT, breaker->unit);
    read_frame(shape, bytes, length);
    read_tabs(shape, bytes, length, breaker->unit);
    if (properties_use_style(bytes, length)) return shape; /* The rest is in the style sheet. */
    shape->left = shape->border_left;
    shape->right = shape->border_right;
    shape->first = measured(bytes, length, INDENT_FIRST, breaker->unit);
    shape->rows_before = measured(bytes, length, SPACE_BEFORE, TWIPS_PER_ROW);
    shape->rows_after = measured(bytes, length, SPACE_AFTER, TWIPS_PER_ROW);
    shape->rows_between = measured(bytes, length, LINE_SPACING, TWIPS_PER_ROW) - 1;
    if (shape->rows_between < 0) shape->rows_between = 0;
    shape->alignment = (uint8_t)paragraph_property(bytes, length, ALIGNMENT);
    /* The same source, appendix PAP, byte 1. Staying with the next one includes staying together. */
    if (length > 1 && !shape->running) shape->keeps = (uint8_t)((bytes[1] & 12 ? KEEP_LINES : 0) | (bytes[1] & 8 ? KEEP_NEXT : 0));
    return shape;
}

/* Whether two paragraphs with frames share one, as they do if they are alike. */
static int are_joined(LineBreaker *breaker, unsigned format, unsigned other) {
    size_t length;
    const ParagraphShape *shape = paragraph_shape(breaker, format);
    const int left = shape->border_left, right = shape->border_right, style = shape->border_style, running = shape->running;
    unsigned color, other_color;
    const uint8_t *bytes;
    if (shape->border_kind != 1 || shape->is_positioned) return 0;
    shape = paragraph_shape(breaker, other);
    if (shape->border_kind != 1 || shape->is_positioned || shape->border_left != left || shape->border_right != right ||
        shape->border_style != style || shape->running != running) return 0;
    bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(breaker->text.document->shown_sheet, format), &length);
    color = length > 17 ? bytes[17] >> 4 & 7 : 0;
    bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(breaker->text.document->shown_sheet, other), &length);
    other_color = length > 17 ? bytes[17] >> 4 & 7 : 0;
    return color == other_color;
}

/* ---- Fields ---- */

/* Adds a number to the end of a text. */
static void add_digits(char *text, unsigned number) {
    char digits[6];
    int count = 0;
    text += strlen(text);
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
}

/* Writes today's date or the time, as Word prints them. */
static void write_clock(char *text, int is_date) {
    static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August",
                                         "September", "October", "November", "December"};
    const time_t now = time(NULL);
    const struct tm *clock = localtime(&now);
    *text = 0;
    if (!clock) return;
    if (is_date) {
        strcpy(text, months[clock->tm_mon]);
        strcat(text, " ");
        add_digits(text, (unsigned)clock->tm_mday);
        strcat(text, ", ");
        add_digits(text, (unsigned)clock->tm_year + 1900u);
        return;
    }
    add_digits(text, (unsigned)(clock->tm_hour % 12 ? clock->tm_hour % 12 : 12));
    strcat(text, clock->tm_min < 10 ? ":0" : ":");
    add_digits(text, (unsigned)clock->tm_min);
    strcat(text, clock->tm_hour < 12 ? " AM" : " PM");
}

/* The number that a footnote shows, counted from the start of its section. `place` is that of its mark or in its text.
   Notes are mostly asked for in order, so counting goes on from the one before. */
static unsigned note_number(LineBreaker *breaker, uint32_t place) {
    const Document *document = breaker->text.document;
    unsigned wanted = 0;
    if (place >= document->main_end) { /* Which footnote's text is it? */
        if (place < breaker->text_place) breaker->text_link = breaker->text_count = 0;
        for (; breaker->text_link < document->link_count && document->links[breaker->text_link].place <= place; ++breaker->text_link)
            if (document->links[breaker->text_link].kind == NOTE_TEXT) ++breaker->text_count;
        breaker->text_place = place;
        wanted = breaker->text_count;
    }
    /* What was counted lies before the wanted note, or else it starts anew. */
    if (wanted ? breaker->note_order >= wanted : breaker->note_link && document->links[breaker->note_link - 1].place > place)
        breaker->note_link = breaker->note_order = breaker->note_found = 0;
    for (; breaker->note_link < document->link_count; ++breaker->note_link) {
        const Link *link = &document->links[breaker->note_link];
        if (!wanted && link->place > place) break;
        if (link->kind == SECTION_END) breaker->note_found = 0;
        if (link->kind != NOTE_NUMBER) continue;
        ++breaker->note_found;
        if (++breaker->note_order != wanted) continue;
        ++breaker->note_link;
        break;
    }
    return breaker->note_found;
}

const char *field_value(LineBreaker *breaker, uint32_t place, int letter) {
    size_t length;
    const uint8_t *bytes;
    if (letter < FIELD_PAGE || letter > FIELD_NOTE) return NULL;
    bytes = letters_shown_at(breaker, place, &length);
    if (length <= 3 || !(bytes[3] & 0x40)) return NULL;
    if (letter == FIELD_PAGE) {
        *breaker->field = 0;
        add_digits(breaker->field, breaker->page ? breaker->page : 1);
    } else if (letter == FIELD_DATE || letter == FIELD_TIME) {
        breaker->clock_fields |= letter == FIELD_DATE ? CLOCK_DATE : CLOCK_TIME;
        write_clock(breaker->field, letter == FIELD_DATE);
    } else {
        *breaker->field = 0;
        add_digits(breaker->field, note_number(breaker, place));
    }
    return breaker->field;
}

/* The digits of the page number that is shown at a place. */
static int page_columns(LineBreaker *breaker, uint32_t place) {
    int digits = 1;
    if (breaker->layout_width) return (int)strlen(breaker->field); /* It has just been written there. */
    breaker->has_page_field = 1;
    if (breaker->long_pages) while (digits <= LONG_PAGES && breaker->long_pages[digits - 1] <= place) ++digits;
    return digits;
}

int letter_columns(LineBreaker *breaker, uint32_t place, int letter) {
    const char *value;
    if (letter > FIELD_NOTE) return 1;
    value = field_value(breaker, place, letter);
    if (value && letter == FIELD_PAGE) return page_columns(breaker, place);
    return value ? (int)strlen(value) : 1;
}

/* ---- Tabs ---- */

/* Measures the text behind a tab up to the next tab or the line's end: all of it, and up to a decimal point. */
static void measure_behind(LineBreaker *breaker, uint32_t place, int most, int32_t *all, int32_t *before_point) {
    int is_found = 0;
    if (breaker->hides_hidden) { screen_measure_behind(breaker, place, most, all, before_point); return; }
    if (breaker->is_paper) { paper_measure_behind(breaker, place, most, all, before_point); return; }
    *all = *before_point = 0;
    for (; *all <= most; ++place) {
        const int letter = text_byte(&breaker->text, place);
        if (letter < 0 || letter == LETTER_TAB || letter == LETTER_NEW_LINE || letter == LETTER_BREAK || letter == LETTER_CR) break;
        if (breaker->is_paper && paper_leaves_out(breaker, place, letter)) continue;
        if (letter == '.' && !is_found) { *before_point = *all; is_found = 1; }
        *all += breaker->is_paper ? paper_width(breaker, place, letter) : letter_columns(breaker, place, letter);
    }
    if (!is_found) *before_point = *all;
}

int tab_columns(LineBreaker *breaker, unsigned format, uint32_t place, int column, int limit) {
    const ParagraphShape *shape = paragraph_shape(breaker, format);
    int number;
    int32_t behind = -1, before_point = 0, stop = 0;
    for (number = 0; number < shape->tab_count; ++number) {
        const ScreenTab *tab = &shape->tabs[number];
        int32_t back;
        if (tab->column <= column || tab->kind == TAB_BAR) continue;
        if (behind < 0) measure_behind(breaker, place + 1, limit, &behind, &before_point);
        back = tab->kind == TAB_CENTER ? behind / 2 : tab->kind == TAB_RIGHT ? behind : tab->kind == TAB_DECIMAL ? before_point : 0;
        if (tab->column > column + back && tab->column - back + behind <= limit) { stop = tab->column - back; break; }
    }
    if (!stop) {
        const int base = shape->tab_count ? shape->tabs[shape->tab_count - 1].column : 0;
        stop = column < base ? base : base + ((column - base) / breaker->tab_columns + 1) * (int32_t)breaker->tab_columns;
    }
    /* A stop behind the edge sends the next word to a new line. */
    if (stop > limit) return limit > column ? limit - column : 1;
    return (int)(stop - column);
}

/* ---- Pictures ---- */

/* Reads inches such as 1.25" as thousandths, or 0. */
static long read_inches(LineBreaker *breaker, uint32_t place, unsigned length) {
    long inches = 0, fraction = 0, part = 1000;
    int has_point = 0, has_digit = 0;
    if (length < 2 || text_byte(&breaker->text, place + length - 1) != '"') return 0;
    for (; length > 1; --length, ++place) {
        const int letter = text_byte(&breaker->text, place);
        if (letter == '.' && !has_point) { has_point = 1; continue; }
        if (letter < '0' || letter > '9') return 0;
        has_digit = 1;
        if (has_point) { part /= 10; fraction += (letter - '0') * part; }
        else inches = inches * 10 + letter - '0';
        if (inches > 1000) return 0;
    }
    return has_digit ? inches * 1000 + fraction : 0;
}

/* Whether a stretch of text is one of the kinds of picture that Word knows. */
static int is_picture_kind(LineBreaker *breaker, uint32_t place, unsigned length) {
    static const char *const kinds[] = {"Capture", "PCX", "TIFF", "Lotus PIC", "HPGL", "Postscript", "print file"};
    unsigned kind, letter;
    for (kind = 0; kind < sizeof kinds / sizeof *kinds; ++kind) {
        if (strlen(kinds[kind]) != length) continue;
        for (letter = 0; letter < length && text_byte(&breaker->text, place + letter) == kinds[kind][letter]; ++letter) {}
        if (letter == length) return 1;
    }
    return 0;
}

int picture_link(LineBreaker *breaker, uint32_t paragraph, PictureLink *link) {
    enum { LONGEST_LINK = 300, PARTS = 4 };
    static const char introducer[] = ".G.";
    uint32_t starts[PARTS], place = paragraph;
    unsigned lengths[PARTS], part = 0;
    int number, letter;
    for (number = 0; number < 3; ++number, ++place) {
        size_t length;
        const uint8_t *bytes;
        if (text_byte(&breaker->text, place) != introducer[number]) return 0;
        bytes = letters_shown_at(breaker, place, &length);
        if (!letter_property(bytes, length, HIDDEN)) return 0;
    }
    starts[0] = place;
    for (;; ++place) {
        letter = text_byte(&breaker->text, place);
        if (letter >= 0 && letter != ';' && letter != LETTER_NEW_LINE && letter != LETTER_CR && letter != LETTER_BREAK) {
            if (place - paragraph > LONGEST_LINK) return 0;
            continue;
        }
        lengths[part] = (unsigned)(place - starts[part]);
        ++part;
        if (letter != ';') break;
        if (part == PARTS) return 0;
        starts[part] = place + 1;
    }
    if (part != PARTS || !lengths[0] || !is_picture_kind(breaker, starts[3], lengths[3])) return 0;
    link->name = starts[0];
    link->name_length = lengths[0];
    link->sizes = starts[1];
    link->width_length = lengths[1];
    link->height_length = lengths[2];
    link->width = read_inches(breaker, starts[1], lengths[1]);
    link->height = read_inches(breaker, starts[2], lengths[2]);
    link->end = letter == LETTER_NEW_LINE ? place + 1 : place;
    return link->width > 0 && link->height > 0;
}

/* The rows of a picture that shrinks from its width to that of the text, all in columns of a tenth of an inch or in twips. */
static long shrunk_rows(LineBreaker *breaker, const PictureLink *link, int room) {
    long width = link->width, height = link->height, room_inches;
    if (breaker->unit != 1) return (height / 10 * 6 * room + width / 2) / width;
    room_inches = (room * 1000L + 720) / 1440; /* In thousandths too. */
    while (height > 15000) { height /= 10; width /= 10; } /* A large picture needs no such precision. */
    if (width < 1) width = 1;
    return (height * 6 * room_inches / 1000 + width / 2) / width;
}

/* Makes a line of a picture: a box as large as the picture, if that fits. Returns 0 if there is none. */
static int make_picture(LineBreaker *breaker, TextLine *line, int alignment) {
    PictureLink link;
    const int room = line->right_edge - line->left_edge;
    const int cell = TWIPS_PER_COLUMN / breaker->unit, inch = 10 * cell;
    int least;
    long width, rows;
    if (text_byte(&breaker->text, line->start) != '.' || !picture_link(breaker, line->start, &link)) return 0;
    width = (link.width * inch + 500) / 1000;
    rows = (link.height * 6 + 500) / 1000;
    if (link.width * inch > room * 1000L) { /* It shrinks in proportion. */
        width = room;
        rows = shrunk_rows(breaker, &link, room);
    }
    least = (int)(link.width_length + link.height_length) + 5; /* The sizes with a cross between them. */
    if (least < (int)link.name_length + 4) least = (int)link.name_length + 4;
    if (least < 16) least = 16;
    least = least > room / cell ? room : least * cell;
    if (width < least) width = least;
    if (width > room) width = room;
    line->picture_width = (int)width;
    line->picture_rows = (int)(rows < 5 ? 5 : rows > MOST_ROWS ? MOST_ROWS : rows);
    line->moved = alignment == ALIGN_CENTER ? (room - line->picture_width) / 2 : alignment == ALIGN_RIGHT ? room - line->picture_width : 0;
    line->end = line->next = link.end; /* The caption has lines of its own, at least an empty one. */
    return 1;
}

/* ---- Lines ---- */

void end_line(TextLine *line, uint32_t end, uint32_t next, int last) {
    line->end = end;
    line->next = next;
    line->last = (uint8_t)last;
}

int ends_section(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place);
    for (; number < document->link_count && document->links[number].place == place; ++number)
        if (document->links[number].kind == SECTION_END) return 1;
    return 0;
}

/* Finds where a line ends, as if it were aligned left. */
static void find_end(LineBreaker *breaker, TextLine *line) {
    TextReader *text = &breaker->text;
    uint32_t place = line->start, word_start = line->start; /* Where it can be cut without breaking a word. */
    const uint8_t *bytes = NULL;
    const int right_edge = line->right_edge;
    unsigned count = 0;
    int column = line->left_edge;
    for (;; ++place) {
        int letter, width;
        if (!count) bytes = breaker->hides_hidden ? screen_text_run(breaker, &place, &count) : text_run(text, place, &count);
        /* Most letters still fit, whole words at a time. */
        if (bytes && column < right_edge) {
            const unsigned room = (unsigned)(right_edge - column), letters = scan_printable(bytes, count < room ? count : room);
            const unsigned last_space = scan_last_space(bytes, letters);
            if (last_space) word_start = place + last_space;
            column += (int)letters;
            place += letters;
            bytes += letters;
            count -= letters;
        }
        if (bytes && !count) bytes = breaker->hides_hidden ? screen_text_run(breaker, &place, &count) : text_run(text, place, &count);
        letter = bytes ? *bytes : -1;
        if (letter < 0) { /* The end of the text, or of what can be read. */
            end_line(line, place, place, 1);
            line->final = 1;
            return;
        }
        if (letter == LETTER_CR && text_byte(text, place + 1) == LETTER_LF) { end_line(line, place, place + 2, 1); return; }
        if (letter == LETTER_NEW_LINE) { end_line(line, place, place + 1, 0); return; }
        if (letter == LETTER_BREAK && breaker->hides_hidden && screen_leaves_out(breaker, place, letter)) {
            end_line(line, place, place + 1, 1); return;
        }
        if (letter == LETTER_BREAK) { /* A break has a line to itself. */
            if (place == line->start) {
                line->break_kind = ends_section(text->document, place + 1) ? SECTION_BREAK : PAGE_BREAK;
                end_line(line, place + 1, place + 1, 1);
            } else end_line(line, place, place, 0);
            return;
        }
        if (letter == LETTER_COLUMN_BREAK && breaker->layout_width) {
            line->has_column_break = 1;
            end_line(line, place + 1, place + 1, 0);
            return;
        }
        if (letter < ' ') { /* This may use the reader, and then the bytes are gone. */
            width = letter == LETTER_TAB ? tab_columns(breaker, line->format, place, column, right_edge) : letter_columns(breaker, place, letter);
            count = 1;
        } else width = 1;
        if (column + width > right_edge && letter != ' ') { /* Spaces may hang over the edge. */
            const uint32_t end = word_start > line->start ? word_start : place > line->start ? place : place + 1;
            end_line(line, end, end, 0);
            return;
        }
        column += width;
        ++bytes;
        --count;
        if (letter == ' ') word_start = place + 1;
    }
}

/* Reuses paragraph stretches and decoded formats; lines_begin forgets all after edits.
   It is here, and not in paper_lines.c, because the screen, paper and the counting of pages all need it for nearly every row: on DOS
   it must stay in memory, or the parts that are loaded for them would push each other out. */
const PaperLook *paper_look(LineBreaker *breaker, uint32_t place) {
    PaperLook *look = &breaker->look;
    uint32_t until;
    size_t length;
    const uint8_t *bytes;
    if (place >= look->from && place < look->until) return look;
    unsigned format, shown, number;
    uint32_t paragraph_until;
    unsigned paragraph = 0;
    if (look->until) {
        for (number = 0; number < 7; ++number) {
            PaperLook *recent = &breaker->recent_looks[number];
            if (place >= recent->from && place < recent->until) {
                PaperLook previous = *look;
                *look = *recent;
                *recent = previous;
                return look;
            }
        }
        breaker->recent_looks[breaker->next_look] = *look;
        breaker->next_look = (breaker->next_look + 1) % 7;
    }
    format = letter_format_at(&breaker->text, place, &until);
    if (!format && breaker->text.document->shown_sheet) {
        const TextReader *text = &breaker->text;
        paragraph = format_of_paragraph(&breaker->text, place);
        /* Mostly that has just found how far the format holds. */
        if (place >= text->format_from && place < text->format_until) paragraph_until = text->format_until;
        else paragraph_format_at(&breaker->text, place, &paragraph_until);
        if (paragraph_until < until) until = paragraph_until;
    }
    shown = shown_letters(breaker->text.document->shown_sheet, format, paragraph);
    for (number = 0; number < 7; ++number) {
        const PaperLook *recent = &breaker->recent_looks[number];
        if (recent->has_properties && recent->shown == shown) {
            *look = *recent;
            look->from = place;
            look->until = until > place ? until : place + 1;
            return look;
        }
    }
    bytes = format_bytes(LETTER_FORMATS, shown, &length);
    look->shown = shown;
    look->has_properties = 1;
    look->from = place;
    look->until = until > place ? until : place + 1;
    look->font = letter_property(bytes, length, FONT_NUMBER);
    look->half_points = letter_property(bytes, length, SIZE_HALF_POINTS);
    look->bold = letter_property(bytes, length, BOLD) != 0;
    look->italic = letter_property(bytes, length, ITALIC) != 0;
    look->capitals = letter_property(bytes, length, CAPITALS) != 0;
    look->small_capitals = letter_property(bytes, length, SMALL_CAPITALS) != 0;
    look->is_hidden = letter_property(bytes, length, HIDDEN) != 0;
    return look;
}

/* Measures a displayed letter or field in printer twips. */
static int32_t printed_letter(LineBreaker *breaker, uint32_t place, int letter) {
    const PaperLook *look = paper_look(breaker, place);
    int font = look->font, size = look->half_points;
    int bold = look->bold, italic = look->italic;
    int capitals = look->capitals, small = look->small_capitals;
    const char *value = field_value(breaker, place, letter);
    int32_t width = 0;
    if (value) {
        char digits[6];
        if (letter == FIELD_PAGE) {
            int count = page_columns(breaker, place);
            memset(digits, '1', (size_t)count);
            digits[count] = 0;
            value = digits;
        }
        for (; *value; ++value) width += printer_letter_width(font, bold, italic, size, (uint8_t)*value);
        return width;
    }
    if (letter < 32) return 0;
    if ((capitals || small) && letter >= 'a' && letter <= 'z') {
        letter -= 'a' - 'A';
        if (small) size = (size * 4 / 5 ? size * 4 / 5 : 1);
    }
    return printer_letter_width(font, bold, italic, size,
                                letter_from_byte((uint8_t)letter, breaker->text.document->code_page));
}

/* Measures the text after a tab without keeping a paragraph in memory. */
static int printed_tab(LineBreaker *breaker, uint32_t place, int32_t column, int32_t limit) {
    size_t length, offset;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,
        shown_paragraph(breaker->text.document->shown_sheet, breaker->format), &length);
    int32_t following = 0, decimal = -1, stop = 0, base = 0;
    uint32_t scan;
    for (scan = place + 1; following <= limit; ++scan) {
        int letter = text_byte(&breaker->text, scan);
        if (letter < 0 || letter == LETTER_TAB || letter == LETTER_CR || letter == LETTER_NEW_LINE || letter == LETTER_BREAK) break;
        if (letter == '.' && decimal < 0) decimal = following;
        following += printed_letter(breaker, scan, letter);
    }
    if (decimal < 0) decimal = following;
    for (offset = 22; offset + 1 < length && offset < 102; offset += 4) {
        int32_t position = bytes[offset] | (unsigned)bytes[offset + 1] << 8;
        int kind = offset + 2 < length ? bytes[offset + 2] & 7 : 0;
        int32_t adjustment = kind == TAB_CENTER ? following / 2 : kind == TAB_RIGHT ? following : kind == TAB_DECIMAL ? decimal : 0;
        if (!position) break;
        base = position;
        if (kind != TAB_BAR && position > column + adjustment && position - adjustment + following <= limit &&
            (!stop || position - adjustment < stop)) stop = position - adjustment;
    }
    if (!stop) {
        int32_t interval = (int32_t)breaker->tab_columns * 144;
        stop = column < base ? base : base + ((column - base) / interval + 1) * interval;
    }
    return (int)(stop > limit ? (limit > column ? limit - column : 1) : stop - column);
}

/* Goes past the plain letters from a place on that have one look and fit in the room, without looking up each. Returns how many, and
   adds their widths to `*column`. It gives exactly what printed_letter() would; 0 leaves the next letter to that. */
static unsigned printed_run(LineBreaker *breaker, uint32_t place, int32_t *column, int32_t room, unsigned *last_space) {
    const uint8_t *bytes;
    const uint16_t *widths;
    const PaperLook *look;
    uint32_t until, fitting;
    unsigned count;
    *last_space = 0;
    if (*column >= room || room > 32767) return 0;
    look = paper_look(breaker, place);
    until = look->until;
    widths = printer_ready_widths(look->font, look->half_points, look->bold, look->italic,
        look->capitals, look->small_capitals);
    /* The letters come last: looking up formats can put something else where they were. */
    if (!widths || !(bytes = text_run(&breaker->text, place, &count))) return 0;
    if (until - place < count) count = (unsigned)(until - place);
    fitting = scan_widths(bytes, widths, count, (unsigned)(room - *column));
    count = (unsigned)(fitting & 0xFFFF);
    *column += (int32_t)(fitting >> 16);
    *last_space = scan_last_space(bytes, count);
    return count;
}

/* Chooses a line in twips, leaving its displayed columns in screen cells. */
static void find_printed_end(LineBreaker *breaker, TextLine *line, int is_first) {
    const Document *document = breaker->text.document;
    const Link *section = section_end(document, line->start);
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,
        shown_paragraph(document->shown_sheet, line->format), &length);
    int32_t room = section_value(document, section ? section->value : last_section(document), 14, 2, USUAL_WIDTH);
    int32_t left = (uint16_t)paragraph_property(bytes, length, INDENT_LEFT);
    int32_t right, column;
    uint32_t place = line->start, word = place;
    if (document->text_form && !(document->text_form & TEXT_FROM_WORD) && !document->final_section) room = TEXT_COLUMNS * 144L;
    if (room < 1) room = 1;
    if (left >= room) left = room - 1;
    right = (uint16_t)paragraph_property(bytes, length, INDENT_RIGHT);
    if (right >= room - left) right = room - left - 1;
    column = left + (is_first ? paragraph_property(bytes, length, INDENT_FIRST) : 0);
    if (column < 0) column = 0;
    if (column >= room - right) column = room - right - 1;
    room -= right;
    for (;; ++place) {
        int letter;
        int32_t width;
        if (!breaker->hides_hidden) {
            unsigned last_space;
            const unsigned count = printed_run(breaker, place, &column, room, &last_space);
            if (last_space) word = place + last_space;
            place += count;
        }
        letter = text_byte(&breaker->text, place);
        if (letter < 0) { end_line(line, place, place, 1); line->final = 1; return; }
        if (letter == LETTER_CR && text_byte(&breaker->text, place + 1) == LETTER_LF) { end_line(line, place, place + 2, 1); return; }
        if (breaker->hides_hidden && screen_leaves_out(breaker, place, letter)) {
            if (letter == LETTER_BREAK) { end_line(line, place, place + 1, 1); return; }
            continue;
        }
        if (letter == LETTER_COLUMN_BREAK && breaker->layout_width) {
            line->has_column_break = 1;
            end_line(line, place + 1, place + 1, 0);
            return;
        }
        if (letter == LETTER_NEW_LINE) { end_line(line, place, place + 1, 0); return; }
        if (letter == LETTER_BREAK) {
            if (place == line->start) {
                line->break_kind = ends_section(document, place + 1) ? SECTION_BREAK : PAGE_BREAK;
                end_line(line, place + 1, place + 1, 1);
            } else end_line(line, place, place, 0);
            return;
        }
        width = letter == LETTER_TAB ? printed_tab(breaker, place, column, room) : printed_letter(breaker, place, letter);
        if (letter == ' ' && column + width > room) {
            do { ++place; } while (text_byte(&breaker->text, place) == ' ');
            letter = text_byte(&breaker->text, place);
            if (letter < 0) { end_line(line, place, place, 1); line->final = 1; return; }
            if (letter == LETTER_CR && text_byte(&breaker->text, place + 1) == LETTER_LF) { end_line(line, place, place + 2, 1); return; }
            end_line(line, place, place, 0);
            return;
        }
        if (column + width > room && place > line->start) {
            if (word > line->start) place = word;
            end_line(line, place, place, 0);
            return;
        }
        column += width;
        if (letter == ' ') word = place + 1;
    }
}

/* Centers a line, moves it to the right, or makes its spaces wider so that it reaches both edges. */
static void align_line(LineBreaker *breaker, TextLine *line, int alignment) {
    uint32_t place, first_word = 0, text_end = line->start;
    int spaces = 0, spaces_before_word = 0, text_column = line->left_edge, extra;
    LineWalk walk;
    if (alignment == ALIGN_LEFT || line->break_kind) return;
    if (breaker->hides_hidden) { screen_align_line(breaker, line, alignment); return; }
    if (breaker->is_paper) { paper_align_line(breaker, line, alignment); return; }
    if (alignment == ALIGN_JUSTIFIED && (line->last || text_byte(&breaker->text, line->end) == LETTER_NEW_LINE)) return;
    walk_begin(&walk, line);
    for (place = line->start; place < line->end; ) {
        unsigned count, letters;
        const uint8_t *bytes = text_run(&breaker->text, place, &count);
        const uint32_t from = place;
        if (!bytes) break;
        if (count > line->end - place) count = (unsigned)(line->end - place);
        letters = scan_printable(bytes, count);
        if (letters) {
            /* Only the spaces between words count, not those before the first or behind the last one. */
            unsigned first = 0, behind = letters;
            if (text_end == line->start) while (first < behind && bytes[first] == ' ') ++first;
            while (behind > first && bytes[behind - 1] == ' ') --behind;
            place += letters;
            if (first < behind) {
                if (text_end == line->start) first_word = from + first;
                spaces += (int)scan_count_spaces(bytes + first, behind - first);
                spaces_before_word = spaces;
                walk.plain += (int)behind;
                text_end = from + behind;
                text_column = WALK_COLUMN(&walk);
                walk.plain += (int)(letters - behind);
                spaces += (int)(letters - behind);
            } else {
                walk.plain += (int)letters;
                if (text_end > line->start) spaces += (int)letters;
            }
            continue;
        } else {
            const int letter = *bytes;
            walk_letter(breaker, &walk, place++, letter);
        }
        if (text_end == line->start) first_word = from;
        spaces_before_word = spaces;
        text_end = place;
        text_column = WALK_COLUMN(&walk);
    }
    extra = line->right_edge - text_column;
    if (extra <= 0) return;
    if (alignment != ALIGN_JUSTIFIED) { line->moved = alignment == ALIGN_CENTER ? extra / 2 : extra; return; }
    if (!spaces_before_word) return;
    line->stretch_from = first_word;
    line->stretch_to = text_end;
    line->stretch_each = extra / spaces_before_word;
    line->stretch_more = extra % spaces_before_word;
}

/* 1 + the format of the paragraph above or below if the sides of its frame touch this one's upper or lower line, or 0. */
static uint16_t meeting_format(LineBreaker *breaker, unsigned format, unsigned other, int is_above) {
    const ParagraphShape *shape = paragraph_shape(breaker, format);
    const int left = shape->border_left, right = shape->border_right, style = shape->border_style, running = shape->running;
    if (shape->is_positioned || (is_above ? shape->rows_before : shape->rows_after)) return 0;
    shape = paragraph_shape(breaker, other);
    if (shape->is_positioned || (is_above ? shape->rows_after : shape->rows_before) || shape->border_left != left ||
        shape->border_right != right || shape->border_style != style || shape->running != running) return 0;
    /* With a line of its own there it is a frame apart. */
    if ((shape->border_sides & (is_above ? SIDE_BELOW : SIDE_ABOVE)) || !(shape->border_sides & (SIDE_LEFT | SIDE_RIGHT))) return 0;
    return (uint16_t)(other + 1);
}

/* A place in the paragraph above a line that starts one, or NEVER. */
static uint32_t place_above(LineBreaker *breaker, uint32_t start) {
    if (!start) return NEVER;
    if (breaker->hides_hidden) return screen_place_above(breaker, start);
    return breaker->is_paper ? paper_place_above(breaker, start) : start - 1;
}

/* Notes which frames touch the upper and lower line of this one, as the rows of a table do. */
static void find_meeting_frames(LineBreaker *breaker, TextLine *line) {
    TextReader *text = &breaker->text;
    const uint32_t main_end = text->document->main_end, above = place_above(breaker, line->start);
    if (line->has_border_above && above != NEVER && !line->has_notes_rule && text_byte(text, above) != LETTER_BREAK)
        line->meets_above = meeting_format(breaker, line->format, format_of_paragraph(text, above), 1);
    if (line->has_border_below && !line->final && !line->break_kind && line->next != main_end)
        line->meets_below = meeting_format(breaker, line->format, format_of_paragraph(text, line->next), 0);
}

/* Works out the rows above and below a line: spacing, frames, and the rule above the footnotes. */
static void add_rows(LineBreaker *breaker, TextLine *line, int is_first) {
    TextReader *text = &breaker->text;
    const Document *document = text->document;
    const ParagraphShape *shape = paragraph_shape(breaker, line->format);
    const int sides = shape->border_sides;
    int is_below;
    if (!line->break_kind) line->blank_below = shape->rows_between;
    if (is_first) {
        line->has_notes_rule = line->start == document->main_end && document->main_end < document->length;
        line->blank_above = shape->rows_before;
    }
    if (is_first) line->keeps = (uint8_t)(shape->keeps & KEEP_LINES);
    if (line->last && !line->break_kind) {
        line->outside_below = shape->rows_after;
        line->keeps |= (uint8_t)(shape->keeps & KEEP_NEXT);
    }
    if (is_first && (sides & SIDE_ABOVE)) {
        const uint32_t above = place_above(breaker, line->start);
        line->has_border_above = above == NEVER || text_byte(text, above) == LETTER_BREAK ||
            !are_joined(breaker, format_of_paragraph(text, above), line->format);
    }
    if (line->has_border_above) line->outside_above = line->blank_above;
    if (line->last && (sides & SIDE_BELOW)) {
        is_below = line->final || line->break_kind || !are_joined(breaker, line->format, format_of_paragraph(text, line->next));
        line->has_border_below = (uint8_t)is_below;
    }
    if (line->has_border_above || line->has_border_below) find_meeting_frames(breaker, line);
}

/* 1 if the lines of the paragraph around a place may break as the printer will. Pictures with their captions, frames, and
   paragraphs whose looks come from a style keep the screen's breaks, as in the C++ version. */
static int can_break_as_printed(LineBreaker *breaker, uint32_t place) {
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,
        shown_paragraph(breaker->text.document->shown_sheet, breaker->format), &length);
    PictureLink link;
    if (properties_use_style(bytes, length) || paragraph_shape(breaker, breaker->format)->is_positioned) return 0;
    return !picture_link(breaker, paragraph_start(&breaker->text, place), &link);
}

/* The rows that Word's automatic line spacing adds above a line for its tallest letter. */
static int rows_for_letters(LineBreaker *breaker, const TextLine *line) {
    enum { AUTOMATIC = -80, TWIPS_PER_HALF_POINT = 10 };
    size_t length;
    const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS,
        shown_paragraph(breaker->text.document->shown_sheet, line->format), &length);
    uint32_t place = line->start, until;
    int tallest = 0;
    if (line->break_kind || line->picture_rows || paragraph_property(bytes, length, LINE_SPACING) != AUTOMATIC) return 0;
    for (; place < line->end; place = until > place ? until : place + 1) {
        int size;
        if (breaker->is_paper || breaker->hides_hidden) {
            const PaperLook *look = paper_look(breaker, place);
            until = look->until;
            if (breaker->hides_hidden ? screen_leaves_out(breaker, place, text_byte(&breaker->text, place)) :
                paper_leaves_out(breaker, place, text_byte(&breaker->text, place))) {
                if (text_byte(&breaker->text, place) == LETTER_SOFT_HYPHEN) until = place + 1;
                continue;
            }
            if (look->half_points > tallest) tallest = look->half_points;
            continue;
        }
        letter_format_at(&breaker->text, place, &until);
        bytes = letters_shown_at(breaker, place, &length);
        size = letter_property(bytes, length, SIZE_HALF_POINTS);
        if (size > tallest) tallest = size;
    }
    tallest = (tallest * TWIPS_PER_HALF_POINT + TWIPS_PER_ROW - 1) / TWIPS_PER_ROW - 1;
    return tallest > 0 ? tallest : 0;
}

/* Breaks one line, reusing unchanged Draft results without trusting sequential breaker state. */
TextLine line_from(LineBreaker *breaker, uint32_t start) {
    const int goes_on = breaker->is_same_paragraph && breaker->expected == start;
    if (breaker->hides_hidden && !goes_on) start = screen_line_start(breaker, start);
    const int is_first = !goes_on && starts_paragraph(&breaker->text, start);
    const ParagraphShape *shape;
    TextLine line;
    int left, right, alignment;
    if (remembering == breaker && !breaker->is_paper && !breaker->layout_width) {
        unsigned number;
        for (number = 0; number < remembered_count; ++number) if (remembered_lines[number].start == start) {
            line = remembered_lines[number];
            breaker->format = line.format;
            breaker->expected = line.next;
            /* The next miss must obtain its paragraph and printer state afresh. */
            breaker->is_same_paragraph = 0;
            find_width(breaker, start);
            return line;
        }
    }
    if (!goes_on) {
        breaker->format = format_of_paragraph(&breaker->text, start);
        breaker->breaks_as_printed = !breaker->is_paper && printer_breaks_active() && can_break_as_printed(breaker, start);
        if (breaker->hides_hidden) screen_begin_paragraph(breaker, start);
        else if (breaker->is_paper) paper_begin_paragraph(breaker, start);
    }
    memset(&line, 0, sizeof line);
    line.start = start;
    line.format = (uint16_t)breaker->format;
    line.page_width = find_width(breaker, start);
    if (breaker->layout_width) line.page_width = breaker->layout_width;
    line.page_height = breaker->section_height;
    shape = paragraph_shape(breaker, breaker->format);
    alignment = shape->alignment;
    left = within(shape->left, 0, line.page_width - 1);
    right = within(shape->right, 0, line.page_width - left - 1);
    line.left_edge = is_first ? within(left + shape->first, 0, line.page_width - right - 1) : left;
    line.right_edge = line.page_width - right;
    if (!is_first || !make_picture(breaker, &line, alignment)) {
        line.is_printed = (uint8_t)(breaker->breaks_as_printed && !breaker->uses_screen_breaks);
        if (breaker->is_paper) paper_find_end(breaker, &line);
        else if (line.is_printed) find_printed_end(breaker, &line, is_first);
        else find_end(breaker, &line);
        align_line(breaker, &line, alignment);
    }
    if ((breaker->is_paper || breaker->hides_hidden) && line.last && !line.final) {
        const uint32_t next = breaker->hides_hidden ? screen_paragraph(breaker, line.next) : paper_paragraph(breaker, line.next);
        if (next == NEVER) line.final = 1; else line.next = next;
    }
    add_rows(breaker, &line, is_first);
    if (printer_breaks_active()) line.blank_above += rows_for_letters(breaker, &line);
    breaker->expected = line.next;
    breaker->is_same_paragraph = !line.last;
    if (remembering == breaker && !breaker->is_paper && !breaker->layout_width) {
        remembered_lines[remembered_next] = line;
        if (remembered_count < REMEMBERED_LINES) ++remembered_count;
        if (++remembered_next == REMEMBERED_LINES) remembered_next = 0;
    }
    return line;
}

/* A place at or before the given one from which lines can be counted: its paragraph's start, or in a very
   long paragraph the start of some word. Nearby places get the same one. */
static uint32_t line_anchor(LineBreaker *breaker, uint32_t place) {
    uint32_t anchor = paragraph_start_near(&breaker->text, place, FAR_BACK), scan;
    if (anchor != 0xFFFFFFFFul) return anchor;
    anchor = (place - NEAR_BACK) / BACK_STEP * BACK_STEP;
    for (scan = anchor; scan < anchor + LONGEST_WORD; ++scan) if (text_byte(&breaker->text, scan) == ' ') return scan + 1;
    return anchor;
}

uint32_t line_containing(LineBreaker *breaker, uint32_t place) {
    uint32_t start = line_anchor(breaker, place);
    for (;;) {
        const TextLine line = line_from(breaker, start);
        if (line.final || place < line.next) return line.start;
        start = line.next;
    }
}

uint32_t lines_back(LineBreaker *breaker, uint32_t start, int count) {
    uint32_t kept[MOST_KEPT]; /* The last lines found on the way to `start`. */
    while (count > 0 && start > 0) {
        uint32_t place, above = start - 1;
        if (breaker->hides_hidden && starts_paragraph(&breaker->text, start)) {
            above = screen_place_above(breaker, start);
            if (above == NEVER) break;
        }
        place = line_anchor(breaker, above);
        unsigned found = 0, amount;
        while (place < start) {
            const TextLine line = line_from(breaker, place);
            if (line.start >= start) break;
            kept[found++ % MOST_KEPT] = line.start;
            if (line.final) break;
            place = line.next;
        }
        if (!found) break;
        amount = found < MOST_KEPT ? found : MOST_KEPT;
        if (amount > (unsigned)count) amount = (unsigned)count;
        start = kept[(found - amount) % MOST_KEPT];
        count -= (int)amount;
    }
    return start;
}

/* ---- Rows ---- */

/* A frame's lower line stands above a break, since nothing of the paragraph may follow that. */
static int border_before_break(const TextLine *line) { return line->has_border_below && line->break_kind; }

/* Measures how far a line extends beyond the page. */
int line_overflow(LineBreaker *breaker, const TextLine *line) {
    LineWalk walk;
    uint32_t place;
    if (breaker->is_paper) return paper_line_overflow(breaker, line);
    if (!line->is_printed || line->break_kind) return 0;
    walk_begin(&walk, line);
    for (place = line->start; place < line->end; ++place) walk_letter(breaker, &walk, place, text_byte(&breaker->text, place));
    return WALK_COLUMN(&walk) > line->page_width ? WALK_COLUMN(&walk) - line->page_width : 0;
}

int rows_above(const TextLine *line) {
    return line->has_notes_rule + line->has_border_above + line->blank_above + border_before_break(line);
}

int rows_below(const TextLine *line) {
    return (line->picture_rows ? line->picture_rows - 1 : 0) + line->blank_below +
           (line->has_border_below && !line->break_kind) + line->outside_below;
}

int row_kind(const TextLine *line, int part) {
    if (!part) return line->picture_rows ? ROW_PICTURE : ROW_TEXT;
    if (part < 0) {
        part += rows_above(line);
        if (line->has_notes_rule && !part--) return ROW_NOTES_RULE;
        if (part < line->outside_above) return ROW_OUTSIDE;
        part -= line->outside_above;
        if (line->has_border_above && !part--) return ROW_BORDER_ABOVE;
        return part < line->blank_above - line->outside_above ? ROW_BLANK : ROW_BORDER_BELOW;
    }
    if (part < line->picture_rows) return ROW_PICTURE;
    part -= (line->picture_rows ? line->picture_rows : 1) + line->blank_below;
    if (part < 0) return ROW_BLANK;
    return line->has_border_below && !part ? ROW_BORDER_BELOW : ROW_OUTSIDE;
}

void rows_back(LineBreaker *breaker, uint32_t *start, int *part, int count) {
    uint32_t starts[MOST_KEPT];
    int above[MOST_KEPT], below[MOST_KEPT];
    TextLine line = line_from(breaker, *start);
    if (count <= *part + rows_above(&line)) { *part -= count; return; }
    count -= *part + rows_above(&line);
    *part = -rows_above(&line);
    while (*start > 0) {
        uint32_t place = lines_back(breaker, *start, count < MOST_KEPT ? count : MOST_KEPT);
        int found = 0;
        if (place >= *start) return; /* The first shown row can stand behind hidden paragraphs. */
        for (; place < *start && found < MOST_KEPT; place = line.next) {
            line = line_from(breaker, place);
            starts[found] = place;
            above[found] = rows_above(&line);
            below[found++] = rows_below(&line);
            if (line.final) break;
        }
        while (found--) {
            const int rows = above[found] + 1 + below[found];
            *start = starts[found];
            if (count <= rows) { *part = below[found] - count + 1; return; }
            count -= rows;
            *part = -above[found];
        }
    }
}

/* ---- Columns ---- */

void walk_begin(LineWalk *walk, const TextLine *line) {
    walk->line = line;
    walk->plain = line->left_edge;
    walk->added = line->moved;
    walk->stretched = 0;
}

int walk_letter(LineBreaker *breaker, LineWalk *walk, uint32_t place, int letter) {
    const TextLine *line = walk->line;
    if (breaker->hides_hidden &&
        (place < breaker->look.from || place >= breaker->look.until || breaker->look.is_hidden) &&
        screen_leaves_out(breaker, place, letter)) return WALK_COLUMN(walk);
    if (breaker->is_paper) {
        if (paper_leaves_out(breaker, place, letter)) return WALK_COLUMN(walk);
        walk->plain += letter == LETTER_TAB ? tab_columns(breaker, line->format, place, walk->plain, line->right_edge) :
                                              paper_width(breaker, place, letter);
    } else if (letter > ' ') return ++walk->plain + walk->added;
    else if (letter == LETTER_TAB) {
        walk->plain += tab_columns(breaker, line->format, place, walk->plain, line->is_printed ? 32767 : line->right_edge);
    } else walk->plain += letter_columns(breaker, place, letter);
    if (letter == ' ' && place >= line->stretch_from && place < line->stretch_to)
        walk->added += line->stretch_each + (walk->stretched++ < line->stretch_more);
    return WALK_COLUMN(walk);
}
