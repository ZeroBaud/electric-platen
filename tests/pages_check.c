/* Compare incremental pagination with an independent row walk: pages_check FILE [SEED [STEPS]]. */
#include "../src/edit.h"
#include "../src/pages.h"
#include "../src/memory.h"
#include "../src/store.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t random_state;
static unsigned seed, step;
static Editor editor;
static Pages kept;

/* Return a repeatable number below the supplied limit. */
static uint32_t random_below(uint32_t limit) {
    random_state = random_state * 1664525u + 1013904223u;
    return limit ? (random_state >> 8) % limit : 0;
}

/* Keep a cursor out of the middle of a paragraph mark. */
static uint32_t valid_place(uint32_t place) {
    TextReader reader;
    if (place > editor.document.length) place = editor.document.length;
    reader_begin(&reader, &editor.document, place);
    if (place && text_byte(&reader, place) == LETTER_LF && text_byte(&reader, place - 1) == LETTER_CR) --place;
    return place;
}

/* Describe both counts at the first differing row. */
static int difference(uint32_t place, int part, PagePoint actual, PagePoint expected) {
    printf("step %u seed %u place %lu row %d: kept %u/%u truth %u/%u\n",
           step, seed, (unsigned long)place, part, actual.page, actual.used, expected.page, expected.used);
    return 0;
}

/* The page with a line's text, if the count before the line is `point`. */
static unsigned page_of_text(Pages *truth, const TextLine *line, PagePoint point) {
    int part;
    for (part = -rows_above(line); part < 0; ++part) {
        pages_enter_row(truth, line, part, &point);
        pages_leave_row(truth, line, part, &point);
    }
    pages_enter_row(truth, line, 0, &point);
    return point.page;
}

/* If page 10, 100 and so on starts with this line, notes that and breaks the line again. */
static void note_long_pages(Pages *truth, LineBreaker *breaker, uint32_t *long_pages, TextLine *line, PagePoint point) {
    unsigned page = page_of_text(truth, line, point), number, first = 10;
    for (number = 0; number < LONG_PAGES; ++number, first *= 10)
        if (page >= first && long_pages[number] > line->start) long_pages[number] = line->start;
    breaker->is_same_paragraph = 0;
    *line = line_from(breaker, line->start);
}

/* Every page number on a line must have as many columns as digits, and end inside the line. */
static int room_for_numbers(LineBreaker *breaker, const TextLine *line, Pages *truth, PagePoint point) {
    uint32_t place;
    LineWalk walk;
    int before = line->left_edge + line->moved;
    if (line->picture_rows || line->break_kind) return 1;
    walk_begin(&walk, line);
    for (place = line->start; place < line->end; ++place) {
        const int letter = text_byte(&breaker->text, place), behind = walk_letter(breaker, &walk, place, letter);
        const char *value;
        breaker->page = page_of_text(truth, line, point);
        value = letter == 1 ? field_value(breaker, place, letter) : NULL;
        if (value && (behind - before != (int)strlen(value) || behind > line->right_edge)) {
            printf("step %u seed %u place %lu: page %s has columns %d to %d of %d\n", step, seed, (unsigned long)place, value, before, behind, line->right_edge);
            return 0;
        }
        before = behind;
    }
    breaker->page = 0;
    return 1;
}

/* Walk every row from zero, checking twenty sampled lines without consulting the fresh page list. */
static int compare_truth(void) {
    Pages truth = {0};
    LineBreaker breaker;
    uint32_t long_pages[LONG_PAGES] = {0xFFFFFFFFul, 0xFFFFFFFFul, 0xFFFFFFFFul, 0xFFFFFFFFul};
    PagePoint expected = {0, 1, 0};
    uint32_t samples[20], place = 0;
    unsigned sample;
    int okay = 1;
    for (sample = 0; sample < 20; ++sample) samples[sample] = random_below(editor.document.length + 1);
    while (!kept.is_settled) pages_count(&kept, 400);
    pages_begin(&truth, &editor.document);
    lines_begin(&breaker, &editor.document);
    breaker.long_pages = long_pages;
    for (;;) {
        TextLine line = line_from(&breaker, place);
        int part;
        note_long_pages(&truth, &breaker, long_pages, &line, expected);
        okay = room_for_numbers(&breaker, &line, &truth, expected);
        if (!okay) break;
        for (sample = 0; sample < 20; ++sample) {
            if (samples[sample] < place || (!line.final && samples[sample] >= line.next)) continue;
            {
                PagePoint actual, wanted = expected;
                int target = (int)random_below((uint32_t)(rows_above(&line) + rows_below(&line) + 1)) - rows_above(&line);
                for (part = -rows_above(&line); part < target; ++part) {
                    pages_enter_row(&truth, &line, part, &wanted);
                    pages_leave_row(&truth, &line, part, &wanted);
                }
                while (!pages_find(&kept, &line, target, &actual) && !kept.is_settled) pages_count(&kept, 1 + (int)random_below(40));
                if (!pages_find(&kept, &line, target, &actual)) { okay = 0; break; }
                if (actual.page != wanted.page || actual.used != wanted.used) {
                    okay = difference(place, target, actual, wanted); break;
                }
            }
        }
        if (!okay) break;
        for (part = -rows_above(&line); part <= rows_below(&line); ++part) {
            pages_enter_row(&truth, &line, part, &expected);
            pages_leave_row(&truth, &line, part, &expected);
        }
        if (line.final) break;
        place = line.next;
        expected.place = place;
    }
    if (okay && kept.total != expected.page) {
        PagePoint actual = kept.reached;
        actual.page = (uint16_t)kept.total;
        okay = difference(editor.document.length, 0, actual, expected);
    }
    if (okay && kept.has_fields && memcmp(long_pages, kept.long_pages, sizeof long_pages)) {
        printf("step %u seed %u: page 10 starts at %lu, not %lu\n", step, seed, (unsigned long)long_pages[0], (unsigned long)kept.long_pages[0]);
        okay = 0;
    }
    pages_free(&truth);
    return okay;
}

/* Perform one edit, retaining nearby typing runs and occasionally jumping elsewhere. */
static int random_edit(uint32_t *cursor, int *is_typing) {
    unsigned action = random_below(100);
    uint32_t from, to;
    int values[PARAGRAPH_PROPERTIES], property;
    *is_typing = 0;
    if (random_below(25) == 0) {
        *cursor = valid_place(random_below(editor.document.length + 1));
        edit_cursor_moved(&editor);
    }
    if (action < 60) {
        TextReader reader;
        reader_begin(&reader, &editor.document, *cursor);
        *is_typing = *cursor > paragraph_start(&reader, *cursor) && *cursor < paragraph_end(&reader, *cursor);
        return edit_letter(&editor, cursor, random_below(16) ? 'a' + random_below(26) : LETTER_TAB);
    }
    if (action < 67) return edit_backspace(&editor, cursor);
    if (action < 74) return edit_delete(&editor, cursor);
    if (action < 79) return edit_enter(&editor, cursor);
    if (action < 84) return edit_undo(&editor, cursor);
    if (action < 88) return edit_redo(&editor, cursor);
    from = *cursor;
    to = valid_place(from + random_below(80));
    if (action < 92) return edit_erase(&editor, cursor, from, to);
    if (action < 96) {
        int result = edit_copy(&editor, from, to);
        if (result != EDIT_DONE) return result;
        return edit_paste(&editor, cursor, from, from);
    }
    for (property = 0; property < PARAGRAPH_PROPERTIES; ++property) values[property] = MIXED;
    values[KEEP_TOGETHER] = (int)random_below(2);
    values[KEEP_WITH_NEXT] = (int)random_below(2);
    values[LINE_SPACING] = ONE_LINE * (1 + (int)random_below(3));
    values[SPACE_BEFORE] = 120 * (int)random_below(4);
    values[SPACE_AFTER] = 120 * (int)random_below(4);
    return edit_format_paragraphs(&editor, *cursor, from, to, values);
}

/* Open one document, interleave edits and partial counts, and release all owned storage. */
int main(int count, char **arguments) {
    Document document;
    const char *problem = NULL;
    uint32_t cursor = 0;
    unsigned steps;
    int okay = 1;
    if (count < 2 || count > 4) return 2;
    steps = count == 4 ? (unsigned)strtoul(arguments[3], NULL, 10) : 3000;
    seed = count >= 3 ? (unsigned)strtoul(arguments[2], NULL, 10) : 1;
    random_state = seed;
    if (!store_open(32) || !formats_open()) return 2;
    if (!word_open(&document, arguments[1], &problem)) { puts(problem); return 2; }
    editor_begin(&editor, &document);
    pages_begin(&kept, &editor.document);
    for (step = 1; step <= steps && okay; ++step) {
        uint32_t from, behind, near;
        int is_typing, result = random_edit(&cursor, &is_typing);
        LineBreaker breaker;
        TextLine line;
        PagePoint point;
        if (result < 0 && result != EDIT_BLOCKED && result != EDIT_STYLED) {
            printf("step %u seed %u edit failed %d\n", step, seed, result); okay = 0; break;
        }
        if (edit_changes(&editor, &from, &behind)) pages_edited(&kept, from, behind, is_typing);
        lines_begin(&breaker, &editor.document);
        breaker.long_pages = kept.long_pages;
        near = valid_place(cursor > 80 ? cursor - 80 + random_below(161) : random_below(161));
        line = line_from(&breaker, line_containing(&breaker, near));
        pages_find(&kept, &line, (int)random_below((uint32_t)(rows_above(&line) + rows_below(&line) + 1)) - rows_above(&line), &point);
        pages_count(&kept, (int)random_below(41));
        if (step % 25 == 0) okay = compare_truth();
    }
    pages_free(&kept);
    editor_free(&editor);
    clipping_free();
    formats_close();
    store_close();
    if (memory_in_use()) { puts("memory was not freed"); okay = 0; }
    if (okay) puts("same");
    return !okay;
}
