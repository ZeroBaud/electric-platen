/* Plain text for paper, as described in text_pages.h. A page is put together in memory first, because its columns, headers and frames
   don't come in the order of its lines. On DOS this is loaded together with print_pages.c, which hands over the letters. */
#include "text_pages.h"
#include "codepage.h"
#include "memory.h"
#include "output_file.h"
#include <string.h>

enum { IS_BOLD = 1, IS_UNDERLINED = 2 };
enum { BACKSPACE = 8 };

/* The page as letters in the bytes that will be written, and where these go. */
typedef struct {
    uint8_t *cells;
    uint8_t *looks;                     /* For each of the cells, or NULL if looks are left out. */
    OutputFile *output;
    void (*put)(int byte);
    int rows, columns;
    int has_pc_letters;
    uint32_t replaced;
} TextPage;

/* What stands for a letter that isn't in ASCII. `*is_replaced` stays 0 for lines, which look alike. */
static int plain_letter(uint32_t letter, int *is_replaced) {
    static const char signs[] = " !cL*Y|S\"ca\"--R-o+23'uP.,1o\"????";                                      /* From 0xA0. */
    static const char letters[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty"; /* From 0xC0. */
    if (letter >= 0x2500 && letter < 0x2580) {
        if (letter == 0x2550) return '=';
        if (letter == 0x2500 || letter == 0x2501) return '-';
        return letter == 0x2502 || letter == 0x2503 || letter == 0x2551 ? '|' : '+';
    }
    *is_replaced = 1;
    if (letter > 0xA0 && letter < 0xC0) return signs[letter - 0xA0];
    if (letter >= 0xC0 && letter < 0x100) return letters[letter - 0xC0];
    switch (letter) {
    case 0x131: return 'i';
    case 0x192: return 'f';
    case 0x2017: return '=';
    case 0x207F: return 'n';
    case 0x2219: return '.';
    case 0x2248: return '~';
    case 0x2591: return '.';
    case 0x2592: return ':';
    case 0x25A0: return '*';
    default: return letter >= 0x2580 && letter < 0x25A0 ? '#' : '?';
    }
}

/* The byte for a letter on this page. */
int text_pages_byte(uint32_t letter, int code_page, int first, int last, uint32_t *replaced) {
    int byte = -1, is_replaced = 0;
    if (letter >= ' ' && letter < 127) return (int)letter;
    if (code_page) byte = byte_from_letter(letter, code_page);
    if (byte < 128 || byte < first || byte > last) byte = plain_letter(letter, &is_replaced);
    *replaced += (uint32_t)is_replaced;
    return byte;
}

/* Puts letters in their places. Spaces, hard ones too, never cover what is there already, but they can be underlined. */
static void take_letters(void *context, const PrintRun *run) {
    TextPage *page = context;
    const int row = (int)(run->top / PRINT_ROW);
    int column = (int)((run->left + PRINT_CELL / 2) / PRINT_CELL), number;
    if (row < 0 || row >= page->rows) return;
    for (number = 0; number < run->count; ++number, ++column)
        if (column >= 0 && column < page->columns) {
            const unsigned place = (unsigned)row * (unsigned)page->columns + (unsigned)column;
            const int is_space = run->letters[number] == ' ' || run->letters[number] == 0xA0;
            if (!is_space) page->cells[place] = (uint8_t)text_pages_byte(run->letters[number], page->has_pc_letters ? 437 : 0, 128, 255, &page->replaced);
            if (!page->looks || (is_space && (page->cells[place] != ' ' || !run->look.underlines))) continue;
            page->looks[place] = (uint8_t)((run->look.bold && !is_space ? IS_BOLD : 0) | (run->look.underlines || run->look.italic ? IS_UNDERLINED : 0));
        }
}

/* Hands over a byte. */
static void put_byte(const TextPage *page, int byte) {
    if (page->put) page->put(byte);
    else output_byte(page->output, byte);
}

/* Ends a line. */
static void end_line(const TextPage *page) {
    put_byte(page, '\r');
    put_byte(page, '\n');
}

/* Writes a letter with its looks. */
static void put_letter(const TextPage *page, unsigned place) {
    const int letter = page->cells[place], looks = page->looks ? page->looks[place] : 0;
    if (letter == ' ' && looks) { put_byte(page, '_'); return; }
    put_byte(page, letter);
    if (looks & IS_BOLD) { put_byte(page, BACKSPACE); put_byte(page, letter); }
    if (looks & IS_UNDERLINED) { put_byte(page, BACKSPACE); put_byte(page, '_'); }
}

/* Writes the page without the empty ends of its lines, and nothing below its last one. */
static void write_page(const TextPage *page) {
    int row, column, empty_rows = 0;
    for (row = 0; row < page->rows; ++row) {
        const unsigned first = (unsigned)row * (unsigned)page->columns;
        int length = page->columns;
        while (length && page->cells[first + length - 1] == ' ' && !(page->looks && page->looks[first + length - 1])) --length;
        if (!length) { ++empty_rows; continue; }
        for (; empty_rows; --empty_rows) end_line(page);
        for (column = 0; column < length; ++column) put_letter(page, first + column);
        if (row < page->rows - 1) end_line(page);
        else put_byte(page, '\r'); /* The paper's last line: going on would begin the next sheet, and the form feed would leave it empty. */
    }
    put_byte(page, '\f');
}

/* Puts a page together and writes it. Returns one of the results, or -1 behind the last page. */
static int put_page(PrintPages *pages, unsigned number, TextPage *page, int has_looks) {
    PrintOutput letters;
    int32_t width, height;
    unsigned size;
    if (!print_paper(pages, number, &width, &height)) return print_stopped(pages) ? TEXT_STOPPED : print_failed(pages) ? TEXT_NO_MEMORY : -1;
    page->rows = (int)(height / PRINT_ROW);
    page->columns = (int)(width / PRINT_CELL);
    if (page->rows < 1 || page->columns < 1) return TEXT_NO_MEMORY;
    size = (unsigned)page->rows * (unsigned)page->columns; /* At most 22 inches each way: 132 rows of 220 letters. */
    page->cells = memory_resize(NULL, has_looks ? size * 2 : size);
    if (!page->cells) return TEXT_NO_MEMORY;
    memset(page->cells, ' ', size);
    page->looks = has_looks ? page->cells + size : NULL;
    if (has_looks) memset(page->looks, 0, size);
    memset(&letters, 0, sizeof letters);
    letters.context = page;
    letters.run = take_letters;
    if (print_page(pages, number, &letters)) write_page(page);
    memory_free(page->cells);
    page->cells = NULL;
    return print_stopped(pages) ? TEXT_STOPPED : print_failed(pages) ? TEXT_NO_MEMORY : TEXT_WRITTEN;
}

/* Finds the page that shows a place, counted from 1. Returns 0 if the user gave up. */
static unsigned find_page(PrintPages *pages, const TextWishes *wishes) {
    while (!print_reaches(pages, wishes->place)) if (wishes->must_stop && wishes->must_stop()) return 0;
    return print_stopped(pages) ? 0 : print_page_with(pages, wishes->place) + 1;
}

/* Resolves the common choice of pages, including the page that holds the cursor. */
int text_pages_range(PrintPages *pages, const TextWishes *wishes, unsigned *first, unsigned *last) {
    *first = wishes->first ? wishes->first : 1;
    *last = wishes->last;
    if (wishes->must_stop) print_watch(pages, wishes->must_stop);
    if (wishes->is_one_place && !(*first = *last = find_page(pages, wishes))) return 0;
    return 1;
}

/* Writes the chosen plain-text pages, keeping a file only when the job finishes. */
int text_pages_write(PrintPages *pages, const char *path, const TextWishes *wishes, uint32_t *replaced) {
    unsigned first, last, number;
    int result = TEXT_WRITTEN;
    TextPage page;
    memset(&page, 0, sizeof page);
    page.has_pc_letters = wishes->has_pc_letters;
    page.put = wishes->put;
    *replaced = 0;
    if (!text_pages_range(pages, wishes, &first, &last)) return TEXT_STOPPED;
    if (!page.put && !(page.output = output_open(path))) return TEXT_NOT_WRITTEN;
    for (number = first; result == TEXT_WRITTEN && (!last || number <= last); ++number) {
        if (wishes->begin_page && wishes->begin_page(number - first + 1)) result = TEXT_STOPPED;
        else result = put_page(pages, number - 1, &page, wishes->has_backspaces);
        if (result == TEXT_WRITTEN && wishes->must_stop && wishes->must_stop()) result = TEXT_STOPPED;
    }
    if (result < 0) result = number - 1 > first ? TEXT_WRITTEN : TEXT_NO_SUCH_PAGE; /* The document ended there. */
    if (page.output && !output_close(page.output, result == TEXT_WRITTEN) && result == TEXT_WRITTEN) result = TEXT_NOT_WRITTEN;
    *replaced = page.replaced;
    return result;
}
