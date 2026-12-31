/* Writes native printer codes. One page is kept as small runs, sorted into lines; each line is merged from left to right for its passes.
   No allocation is larger than a run of 160 letters. Nothing is kept for the next page. */
#include "code_pages.h"
#include "memory.h"
#include "output_file.h"
#include "printer.h"
#include "print_strokes.h"
#include <string.h>

/* A copied run, with a cursor used when merging the runs of a line. */
typedef struct CodeRun {
    struct CodeRun *next;
    PrintRun run;
    int cursor, total;
    int32_t left;
    uint16_t letters[];
} CodeRun;

/* Runs that have the same top can be replayed without moving the paper. */
typedef struct CodeLine {
    struct CodeLine *next;
    CodeRun *runs;
    int32_t top;
} CodeLine;

/* The page and the state that the printer really has, including rounding of its feeds. */
typedef struct {
    CodeLine *lines;
    const PrinterCodes *codes;
    const TextWishes *wishes;
    OutputFile *output;
    int failed, font;
    unsigned looks;
    int32_t across, down, feed_height;
    uint32_t replaced;
} CodePage;

/* Sends one byte to the supplied sink or the temporary output file. */
static void put_byte(CodePage *page, int byte) {
    if (page->wishes->put) page->wishes->put(byte);
    else output_byte(page->output, byte);
}

/* Sends a description's bytes, substituting the high and low bytes of its parameter. */
static void put_code(CodePage *page, const PrinterCode *code, unsigned number) {
    int index;
    if (page->wishes->code) page->wishes->code(1);
    for (index = 0; index < code->count; ++index) {
        const unsigned byte = code->bytes[index];
        put_byte(page, byte == CODE_HIGH ? number >> 8 : byte == CODE_LOW ? number & 255 : byte);
    }
    if (page->wishes->code) page->wishes->code(0);
}

/* Ends looks that are no longer wanted, before beginning the new ones. */
static void set_looks(CodePage *page, unsigned wanted) {
    int look;
    for (look = 0; look < LOOK_CODES; ++look)
        if ((page->looks & (1u << look)) && !(wanted & (1u << look))) put_code(page, &page->codes->look_ends[look], 0);
    for (look = 0; look < LOOK_CODES; ++look)
        if (!(page->looks & (1u << look)) && (wanted & (1u << look))) put_code(page, &page->codes->look_begins[look], 0);
    page->looks = wanted;
}

/* Selects a font only when it changes, ending all looks first. The caller then restores its wanted looks. */
static void set_font(CodePage *page, int font) {
    const struct PrinterFontCode *code = printer_font_code(page->codes, font);
    if (page->font == code->number) return;
    set_looks(page, 0);
    put_code(page, &code->select, 0);
    page->font = code->number;
}

/* Returns the supported looks, using underline for an italic that has no code. */
static unsigned looks_for(const CodePage *page, const PrintLook *look) {
    unsigned wanted = 0;
    int index;
    if (look->bold && !printer_font_code(page->codes, look->font)->prints_twice) wanted |= 1u << LOOK_BOLD_CODE;
    if (look->italic) wanted |= 1u << LOOK_ITALIC_CODE;
    if (look->underlines || (look->italic && !page->codes->look_begins[LOOK_ITALIC_CODE].count)) wanted |= 1u << LOOK_UNDERLINE_CODE;
    if (look->baseline) wanted |= 1u << (look->baseline > 0 ? LOOK_RAISED_CODE : LOOK_LOWERED_CODE);
    for (index = 0; index < LOOK_CODES; ++index) if (!page->codes->look_begins[index].count) wanted &= ~(1u << index);
    return wanted;
}

/* Returns the head to the left, unless it is there, with no looks on. */
static void return_head(CodePage *page) {
    set_looks(page, 0);
    if (page->across) put_byte(page, '\r');
    page->across = 0;
}

/* Feeds once and keeps the paper's position in line_unit times twips, so rounding cannot build up. */
static void feed_line(CodePage *page, int32_t height) {
    return_head(page);
    put_byte(page, '\n');
    page->down += height;
}

/* Moves down to the nearest supported height. All arithmetic fits the maximum 22-inch page even at 65535 units per inch. */
static void move_down(CodePage *page, int32_t top) {
    const PrinterCodes *codes = page->codes;
    const int32_t scale = codes->line_height.count ? codes->line_unit : 1;
    const int32_t target = top * scale;
    if (!codes->line_height.count) {
        while (target - page->down >= PRINT_ROW / 2) feed_line(page, PRINT_ROW);
    } else {
        while (target - page->down >= page->feed_height) feed_line(page, page->feed_height);
        if (target - page->down >= 720) {
            unsigned height = (unsigned)((target - page->down + 720) / 1440);
            unsigned usual = (codes->line_unit + 3UL) / 6;
            if (usual < 1) usual = 1;
            if (usual > 255) usual = 255;
            while (height) {
                const unsigned part = height > 255 ? 255 : height;
                put_code(page, &codes->line_height, part);
                feed_line(page, (int32_t)part * 1440);
                height -= part;
            }
            put_code(page, &codes->line_height, usual);
            page->feed_height = (int32_t)usual * 1440;
        }
    }
}

/* Measures a letter in its printer font, using the same widths as the page layout. */
static int letter_width(const PrintLook *look, uint32_t letter) {
    return printer_letter_width(look->font, look->bold, look->italic, look->half_points, letter);
}

/* Moves across. In a line whose letters are all equally wide everything stands on whole letters, as on a typewriter: a start between two letters goes to
   the nearest one, and spaces lead there. The printer prints a line in pieces if its head is placed, so that is only done behind letters of another width. */
static void move_across(CodePage *page, int32_t left, const PrintLook *look) {
    const PrinterCodes *codes = page->codes;
    const unsigned own_unit = printer_font_code(codes, look->font)->place_unit, unit = own_unit ? own_unit : codes->place_unit;
    const int32_t half_step = codes->place.count ? 720 / unit : 0;
    const int wanted_width = printer_letter_width(look->font, 0, 0, look->half_points, ' ');
    int width, on_letters;
    int32_t gap = left - page->across;
    if (gap >= -half_step && gap <= half_step) { set_font(page, look->font); return; }
    if (gap < 0) {
        /* What was moved to a letter further right may have come a little too far. */
        if (page->across % wanted_width == 0 && gap >= -(int32_t)(wanted_width / 2)) { set_font(page, look->font); return; }
        return_head(page);
        gap = left;
    }
    if (page->font < 0 || !page->across) set_font(page, look->font);
    width = printer_letter_width(page->font, 0, 0, look->half_points, ' ');
    on_letters = width == wanted_width && page->across % width == 0;
    if (on_letters || gap % width <= half_step || width - gap % width <= half_step || !codes->place.count) {
        int32_t spaces = (gap + width / 2) / width;
        /* Only underline shows on a space. The others stay on, as each change makes the printer print what it has. */
        set_looks(page, page->looks & ~(1u << LOOK_UNDERLINE_CODE));
        while (spaces-- > 0) { put_byte(page, ' '); page->across += width; }
    } else {
        uint32_t place = ((uint32_t)left * unit + 720UL) / 1440;
        if (place > 65535UL) place = 65535UL;
        set_font(page, own_unit ? look->font : codes->place_font); /* The text's own font, if its steps are known. */
        set_looks(page, 0);
        put_code(page, &codes->place, (unsigned)place);
        page->across = (int32_t)((place * 1440UL + unit / 2u) / unit);
    }
    set_font(page, look->font);
}

/* Gives back the copied runs and their lines, including a partially collected page. */
static void free_page(CodePage *page) {
    while (page->lines) {
        CodeLine *line = page->lines;
        page->lines = line->next;
        while (line->runs) {
            CodeRun *run = line->runs;
            line->runs = run->next;
            memory_free(run);
        }
        memory_free(line);
    }
}

/* The printer's letter that the middle of a frame's stroke falls on, in the font for strokes. Only for places on the paper. */
static int32_t stroke_letter(int32_t left, int width) { return left <= 0 ? 0 : (left + width / 2 - 1) / width; }

/* Puts a frame's strokes on whole letters: a corner or a side on the nearest one, and a rule from the letter behind its first corner's to its last corner's. */
static void settle_strokes(const CodePage *page, CodeRun *run) {
    const int width = run->run.advance;
    const int32_t left = run->run.left - page->codes->left;
    int32_t first;
    run->total = 1;
    if (left < 0) return;
    if (run->run.count == 1 && run->run.width <= width) first = stroke_letter(left, width);
    else {
        first = left < width / 2 ? 0 : stroke_letter(left - width / 2, width) + 1;
        run->total = (int)(stroke_letter(left + run->run.width - width / 2, width) + 1 - first);
        if (run->total < 1) run->total = 1;
    }
    run->run.left = page->codes->left + first * width;
}

/* Copies a run into its line; the page may arrive in any vertical order. */
static void take_run(void *context, const PrintRun *source) {
    CodePage *page = context;
    CodeLine **at = &page->lines, *line;
    CodeRun *run;
    if (page->failed || source->count < 1) return;
    while (*at && (*at)->top < source->top) at = &(*at)->next;
    if (!*at || (*at)->top != source->top) {
        line = memory_resize(NULL, sizeof *line);
        if (!line) { page->failed = 1; return; }
        line->top = source->top;
        line->runs = NULL;
        line->next = *at;
        *at = line;
    }
    line = *at;
    run = memory_resize(NULL, sizeof *run + (unsigned)source->count * sizeof *run->letters);
    if (!run) { page->failed = 1; return; }
    run->run = *source;
    memcpy(run->letters, source->letters, (unsigned)source->count * sizeof *run->letters);
    run->run.letters = run->letters;
    run->next = line->runs;
    line->runs = run;
    if (source->advance && is_stroke(source->letters[0])) {
        memset(&run->run.look, 0, sizeof run->run.look);
        run->run.look.font = page->codes->place_font;
        run->run.look.half_points = 24;
        run->run.advance = letter_width(&run->run.look, source->letters[0]);
        settle_strokes(page, run);
    } else {
        run->run.advance = 0;
        run->total = source->count;
    }
}

/* Returns the next letter of a run, resampling a box-drawing run to its font's own width. */
static uint16_t next_letter(const CodeRun *run) {
    return run->letters[run->run.advance ? (int32_t)run->cursor * run->run.count / run->total : run->cursor];
}

/* 1 if letters with this look are printed in a pass: 0 is for all, 1 for bold ones that must be printed twice, 2 strikes them out. */
static int is_in_pass(const CodePage *page, const PrintLook *look, int pass) {
    return pass == 0 || (pass == 1 ? look->bold && printer_font_code(page->codes, look->font)->prints_twice : look->strike);
}

/* 1 if a line has letters for a pass. */
static int needs_pass(const CodePage *page, const CodeLine *line, int pass) {
    const CodeRun *run;
    for (run = line->runs; run; run = run->next) if (is_in_pass(page, &run->run.look, pass)) return 1;
    return 0;
}

/* 1 if a rule's next letter falls on a corner or a side of its frame, which is printed instead. */
static int is_under_corner(const CodePage *page, const CodeLine *line, const CodeRun *rule) {
    const CodeRun *run;
    if (!rule->run.advance || rule->total < 2) return 0;
    for (run = line->runs; run; run = run->next)
        if (run->run.advance && run->total == 1 && run->run.left - page->codes->left == rule->left) return 1;
    return 0;
}

/* Prints one line's normal, condensed-bold or strikeout pass, merging its runs by their next letter's place. */
static int write_pass(CodePage *page, CodeLine *line, int pass, int *has_ink) {
    CodeRun *run, *next;
    int did_print = 0;
    if (page->wishes->must_stop && page->wishes->must_stop()) return TEXT_STOPPED;
    for (run = line->runs; run; run = run->next) { run->cursor = 0; run->left = run->run.left - page->codes->left; }
    for (;;) {
        uint16_t letter;
        uint32_t ignored = 0;
        int width, is_space, is_covered;
        int32_t left;
        const PrintLook *look;
        next = NULL;
        for (run = line->runs; run; run = run->next)
            if (run->cursor < run->total && (!next || run->left < next->left)) next = run;
        if (!next) break;
        look = &next->run.look;
        letter = next_letter(next);
        width = next->run.advance ? next->run.advance : letter_width(look, letter);
        left = next->left;
        is_covered = is_under_corner(page, line, next);
        next->left += width;
        ++next->cursor;
        is_space = letter == ' ' || letter == 0xA0;
        if (is_covered || !is_in_pass(page, look, pass)) continue;
        if (line->top < page->codes->top || left < 0 ||
            (page->codes->line_width && (left > page->codes->line_width || width > page->codes->line_width - left))) {
            if (!pass && !is_space) ++page->replaced;
            continue;
        }
        if (is_space && !look->underlines && !look->strike) continue;
        if (!*has_ink) { move_down(page, line->top - page->codes->top); *has_ink = 1; }
        move_across(page, left, look);
        set_looks(page, looks_for(page, look));
        put_byte(page, pass == 2 ? '-' : is_space ? ' ' :
            text_pages_byte(letter, page->codes->code_page, page->codes->first_letter, page->codes->last_letter,
                            pass ? &ignored : &page->replaced));
        page->across += width;
        did_print = 1;
    }
    if (did_print) return_head(page);
    return TEXT_WRITTEN;
}

/* Collects and writes a page, with no feed after its last line and only FF for an empty page. */
static int put_page(PrintPages *pages, unsigned number, CodePage *page, int *begun) {
    PrintOutput output;
    CodeLine *line;
    int32_t width, height;
    int result = TEXT_WRITTEN;
    if (!print_paper(pages, number, &width, &height)) return print_stopped(pages) ? TEXT_STOPPED : print_failed(pages) ? TEXT_NO_MEMORY : -1;
    memset(&output, 0, sizeof output);
    output.context = page;
    output.run = take_run;
    page->failed = 0;
    if (!print_page(pages, number, &output)) result = print_stopped(pages) ? TEXT_STOPPED : TEXT_NO_MEMORY;
    if (page->failed || print_failed(pages)) result = TEXT_NO_MEMORY;
    if (result == TEXT_WRITTEN && !*begun) { put_code(page, &page->codes->begin, 0); *begun = 1; }
    page->across = page->down = 0;
    for (line = page->lines; result == TEXT_WRITTEN && line; line = line->next) {
        int pass, has_ink = 0;
        for (pass = 0; pass < 3 && result == TEXT_WRITTEN; ++pass)
            if (needs_pass(page, line, pass)) result = write_pass(page, line, pass, &has_ink);
    }
    if (result == TEXT_WRITTEN) put_byte(page, '\f');
    free_page(page);
    return result;
}

void code_pages_quiet(const PrinterCodes *codes, void (*put)(int byte)) {
    TextWishes wishes;
    CodePage page;
    memset(&wishes, 0, sizeof wishes);
    memset(&page, 0, sizeof page);
    wishes.put = put;
    page.codes = codes;
    page.wishes = &wishes;
    page.font = -1;
    page.looks = (1u << LOOK_CODES) - 1; /* Any of them can be on, */
    page.across = 1;                     /* and the head can be anywhere. */
    return_head(&page);
    set_font(&page, codes->place_font); /* Also ends wide letters. */
    put_code(&page, &codes->finish, 0);
}

/* Writes the requested job, publishing an output file only after every requested page succeeds. */
int code_pages_write(PrintPages *pages, const char *path, const TextWishes *wishes, const PrinterCodes *codes, uint32_t *replaced) {
    CodePage page;
    unsigned first, last, number;
    int result = TEXT_WRITTEN, begun = 0;
    memset(&page, 0, sizeof page);
    page.codes = codes;
    page.wishes = wishes;
    page.font = -1;
    page.feed_height = PRINT_ROW * (int32_t)(codes->line_height.count ? codes->line_unit : 1);
    *replaced = 0;
    if (!text_pages_range(pages, wishes, &first, &last)) return TEXT_STOPPED;
    if (!wishes->put && !(page.output = output_open(path))) return TEXT_NOT_WRITTEN;
    for (number = first; result == TEXT_WRITTEN && (!last || number <= last); ++number) {
        if (wishes->begin_page && wishes->begin_page(number - first + 1)) result = TEXT_STOPPED;
        else result = put_page(pages, number - 1, &page, &begun);
        if (result == TEXT_WRITTEN && wishes->must_stop && wishes->must_stop()) result = TEXT_STOPPED;
    }
    if (result < 0) result = number - 1 > first ? TEXT_WRITTEN : TEXT_NO_SUCH_PAGE;
    if (result == TEXT_WRITTEN && begun) { set_font(&page, codes->place_font); set_looks(&page, 0); put_code(&page, &codes->finish, 0); }
    if (page.output && !output_close(page.output, result == TEXT_WRITTEN) && result == TEXT_WRITTEN) result = TEXT_NOT_WRITTEN;
    *replaced = page.replaced;
    return result;
}
