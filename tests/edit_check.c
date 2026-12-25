/* Fixed-seed editing stress check; link with the C reader and editor. */
#include "../src/edit.h"
#include "../src/memory.h"
#include "../src/codepage.h"
#include "../src/word_file.h"
#include <stdio.h>
#include <string.h>

static uint32_t random_state = 0x51A7E123u;

/* Supplies the same random sequence on Linux and DOS. */
static uint32_t random_number(void) {
    random_state = random_state * 1664525u + 1013904223u;
    return random_state;
}

/* Checks one immutable block, including UTF-8 run boundaries. */
static const char *check_paragraph(const Document *document, const Paragraph *paragraph) {
    size_t number, length = 0, previous = 0;
    const char *text = paragraph_text(paragraph);
    if (paragraph->paragraph_format >= document->paragraph_formats.count ||
        paragraph->mark_format >= document->letter_formats.count ||
        paragraph->section > document->section_formats.count) return "paragraph format missing";
    for (number = 0; number < paragraph->run_count; ++number) {
        const LetterRun *run = paragraph_runs(paragraph) + number;
        if (!run->length) return "empty run";
        if (run->format >= document->letter_formats.count) return "letter format missing";
        length += run->length;
        if (length > paragraph->text_length) return "runs exceed text";
        if (length < paragraph->text_length && ((unsigned char)text[length] & 0xC0) == 0x80)
            return "run splits UTF-8 letter";
    }
    if (length != paragraph->text_length) return "runs do not cover text";
    for (number = 0; number < paragraph->link_count; ++number) {
        const Link *link = paragraph_links(paragraph) + number;
        if (link->place < previous || link->place > length) return "link outside text or out of order";
        if (link->kind == NOTE_TEXT && link->place) return "footnote text link moved";
        if (link->place < length && ((unsigned char)text[link->place] & 0xC0) == 0x80) return "link inside UTF-8 letter";
        previous = link->place;
    }
    for (number = 0; number < length; ++number)
        if (text[number] == LETTER_BREAK && number + 1 != length) return "break inside paragraph";
    return NULL;
}

/* Checks document invariants and independently totals undo storage. */
static const char *check_editor(const Editor *editor, TextPlace cursor) {
    const Document *document = &editor->document;
    size_t paragraph_number, number, change_number, kept_bytes = 0, numbers = 0, notes = 0;
    const char *problem;
    if (!document->paragraph_count || cursor.paragraph >= document->paragraph_count) return "cursor outside document";
    if (cursor.place > document->paragraphs[cursor.paragraph]->text_length) return "cursor outside paragraph";
    if (cursor.place && paragraph_text(document->paragraphs[cursor.paragraph])[cursor.place - 1] == LETTER_BREAK)
        return "cursor behind break";
    if (editor->done > editor->change_count) return "undo boundary outside history";
    for (paragraph_number = 0; paragraph_number < document->paragraph_count; ++paragraph_number) {
        const Paragraph *paragraph = document->paragraphs[paragraph_number];
        problem = check_paragraph(document, paragraph);
        if (problem) return problem;
        for (number = 0; number < paragraph->link_count; ++number) {
            numbers += paragraph_links(paragraph)[number].kind == NOTE_NUMBER;
            notes += paragraph_links(paragraph)[number].kind == NOTE_TEXT;
        }
    }
    if (numbers != notes) return "footnote counts differ";
    for (change_number = 0; change_number < editor->change_count; ++change_number) {
        const Change *change = editor->changes + change_number;
        if (!change_number && change->with_previous) return "orphan undo group";
        for (number = 0; number < change->kept_count; ++number) {
            problem = check_paragraph(document, change->kept[number]);
            if (problem) return problem;
            kept_bytes += paragraph_size(change->kept[number]);
        }
    }
    return kept_bytes == editor->kept_bytes ? NULL : "kept_bytes differs";
}

/* Compares format values rather than unused formats added during editing. */
static int same_format(const FormatTable *left, unsigned left_number, const FormatTable *right, unsigned right_number) {
    size_t left_length, right_length;
    const uint8_t *left_bytes = format_bytes(left, left_number, &left_length);
    const uint8_t *right_bytes = format_bytes(right, right_number, &right_length);
    return left_length == right_length && (!left_length || !memcmp(left_bytes, right_bytes, left_length));
}

/* Compares restored document contents, including all stored metadata and links. */
static int same_document(const Document *left, const Document *right) {
    size_t paragraph_number, number;
    if (left->paragraph_count != right->paragraph_count || left->final_section != right->final_section ||
        left->code_page != right->code_page || left->closing_mark_format != right->closing_mark_format ||
        left->closing_paragraph_format != right->closing_paragraph_format || left->summary_size != right->summary_size ||
        left->autosave_flags != right->autosave_flags || strcmp(left->style_sheet, right->style_sheet) ||
        memcmp(left->printer, right->printer, sizeof left->printer) || memcmp(left->options, right->options, sizeof left->options) ||
        (left->summary_size && memcmp(left->summary, right->summary, left->summary_size))) return 0;
    for (paragraph_number = 0; paragraph_number < left->paragraph_count; ++paragraph_number) {
        const Paragraph *first = left->paragraphs[paragraph_number], *second = right->paragraphs[paragraph_number];
        if (first->text_length != second->text_length || first->run_count != second->run_count ||
            first->link_count != second->link_count || first->section != second->section ||
            !same_format(&left->paragraph_formats, first->paragraph_format, &right->paragraph_formats, second->paragraph_format) ||
            !same_format(&left->letter_formats, first->mark_format, &right->letter_formats, second->mark_format) ||
            memcmp(paragraph_text(first), paragraph_text(second), first->text_length)) return 0;
        for (number = 0; number < first->run_count; ++number) {
            const LetterRun *first_run = paragraph_runs(first) + number, *second_run = paragraph_runs(second) + number;
            if (first_run->length != second_run->length ||
                !same_format(&left->letter_formats, first_run->format, &right->letter_formats, second_run->format)) return 0;
        }
        for (number = 0; number < first->link_count; ++number) {
            const Link *first_link = paragraph_links(first) + number, *second_link = paragraph_links(second) + number;
            if (first_link->place != second_link->place || first_link->kind != second_link->kind ||
                first_link->action != second_link->action || first_link->name != second_link->name ||
                first_link->value != second_link->value) return 0;
        }
    }
    return 1;
}

/* Exercises every original footnote number explicitly before random typing can obscure it. */
static const char *check_note_deletions(Editor *editor, const Document *original, TextPlace *cursor) {
    size_t paragraph_number, number;
    const char *problem;
    for (paragraph_number = 0; paragraph_number < original->paragraph_count; ++paragraph_number) {
        const Paragraph *paragraph = original->paragraphs[paragraph_number];
        for (number = 0; number < paragraph->link_count; ++number) {
            const Link *link = paragraph_links(paragraph) + number;
            if (link->kind != NOTE_NUMBER || link->place >= paragraph->text_length) continue;
            cursor->paragraph = paragraph_number; cursor->place = link->place;
            edit_cursor_moved(editor);
            if (edit_delete(editor, cursor) != EDIT_DONE) return "footnote deletion refused";
            if ((problem = check_editor(editor, *cursor)) != NULL) return problem;
            if (editor->done < 2 || !editor->changes[editor->done - 1].with_previous) return "footnote deletion not grouped";
            if (edit_undo(editor, cursor) != EDIT_DONE || !same_document(&editor->document, original)) return "footnote undo differs";
            if (edit_redo(editor, cursor) != EDIT_DONE) return "footnote redo refused";
            if ((problem = check_editor(editor, *cursor)) != NULL) return problem;
            if (edit_undo(editor, cursor) != EDIT_DONE || !same_document(&editor->document, original)) return "second footnote undo differs";
        }
    }
    cursor->paragraph = 0; cursor->place = 0; edit_cursor_moved(editor);
    return NULL;
}

/* Chooses a legal insertion point without ever standing behind a break. */
static void move_cursor(const Document *document, TextPlace *cursor) {
    const Paragraph *paragraph;
    const char *text;
    cursor->paragraph = random_number() % document->paragraph_count;
    paragraph = document->paragraphs[cursor->paragraph]; text = paragraph_text(paragraph);
    cursor->place = random_number() % ((size_t)paragraph->text_length + 1);
    while (cursor->place && cursor->place < paragraph->text_length && ((unsigned char)text[cursor->place] & 0xC0) == 0x80)
        --cursor->place;
    if (cursor->place && text[cursor->place - 1] == LETTER_BREAK) --cursor->place;
}

/* Sets one random property and checks that the text has it afterwards, and nothing else is different. */
static const char *random_formatting(Editor *editor, TextPlace cursor) {
    TextPlace from = cursor, to;
    int values[MOST_PROPERTIES], before[MOST_PROPERTIES], after[MOST_PROPERTIES], result, number, property;
    const int letters = (random_number() >> 16) % 3 != 0;
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    move_cursor(&editor->document, &to);
    if (to.paragraph > cursor.paragraph + 6 || (random_number() >> 16) % 4 == 0) to = cursor;
    if (to.paragraph < from.paragraph || (to.paragraph == from.paragraph && to.place < from.place)) { from = to; to = cursor; }
    if (to.paragraph > from.paragraph + 6) from = to;
    if (letters) {
        property = (int)((random_number() >> 16) % LETTER_PROPERTIES);
        values[property] = property == SIZE_HALF_POINTS ? 1 + (int)((random_number() >> 16) % 255) :
            property == RAISED_HALF_POINTS ? (int)((random_number() >> 16) % 256) - 128 : (int)((random_number() >> 16) % 2);
        edit_letter_values(editor, from, to, before);
        result = edit_format_letters(editor, cursor, from, to, values);
        edit_letter_values(editor, from, to, after);
        if (property == CAPITALS || property == SMALL_CAPITALS) /* One switches the other off. */
            before[CAPITALS + SMALL_CAPITALS - property] = after[CAPITALS + SMALL_CAPITALS - property];
    } else {
        property = (int)((random_number() >> 16) % PARAGRAPH_PROPERTIES);
        values[property] = property >= INDENT_LEFT && property <= SPACE_AFTER ? (int)((random_number() >> 16) % 3000) : 1;
        edit_paragraph_values(editor, from.paragraph, to.paragraph, before);
        result = edit_format_paragraphs(editor, cursor, from.paragraph, to.paragraph, values);
        edit_paragraph_values(editor, from.paragraph, to.paragraph, after);
    }
    if (result == EDIT_STYLED) return NULL;
    if (result < 0) return "formatting refused";
    if (after[property] != values[property]) return "formatting not applied";
    for (number = 0; number < (letters ? (int)LETTER_PROPERTIES : (int)PARAGRAPH_PROPERTIES); ++number)
        if (number != property && before[number] != after[number]) return "formatting changed something else";
    return NULL;
}

/* Adds a number to a running checksum. */
static uint32_t mixed_in(uint32_t sum, size_t number) { return (sum ^ (uint32_t)number) * 16777619u; }

/* A checksum of all text, formats and links but bookmarks, however the letters are divided into runs. */
static uint32_t document_sum(const Document *document) {
    uint32_t sum = 2166136261u;
    size_t paragraph_number, number, letter, place;
    for (paragraph_number = 0; paragraph_number < document->paragraph_count; ++paragraph_number) {
        const Paragraph *paragraph = document->paragraphs[paragraph_number];
        const char *text = paragraph_text(paragraph);
        sum = mixed_in(mixed_in(mixed_in(sum, paragraph->paragraph_format), paragraph->mark_format), paragraph->section);
        for (number = place = 0; number < paragraph->run_count; ++number)
            for (letter = 0; letter < paragraph_runs(paragraph)[number].length; ++letter, ++place)
                sum = mixed_in(mixed_in(sum, (unsigned char)text[place]), paragraph_runs(paragraph)[number].format);
        for (number = 0; number < paragraph->link_count; ++number) {
            const Link *link = paragraph_links(paragraph) + number;
            if (link->kind > BOOKMARK_END) sum = mixed_in(mixed_in(sum, link->place), link->kind);
        }
        sum = mixed_in(sum, paragraph->text_length);
    }
    return sum;
}

/* 1 if every bookmark in the document has one start and one end. */
static int bookmarks_are_whole(const Document *document) {
    size_t paragraph_number, number, name;
    for (name = 1; name < document->names.count; ++name) {
        size_t ends[2] = {0, 0};
        for (paragraph_number = 0; paragraph_number < document->paragraph_count; ++paragraph_number)
            for (number = 0; number < document->paragraphs[paragraph_number]->link_count; ++number) {
                const Link *link = paragraph_links(document->paragraphs[paragraph_number]) + number;
                if (link->kind <= BOOKMARK_END && link->name == name) ++ends[link->kind];
            }
        if (ends[0] != ends[1] || ends[0] > 1) return 0;
    }
    return 1;
}

/* Copies, cuts, pastes or replaces a random stretch, and checks what can be known about the outcome. */
static const char *random_clipping(Editor *editor, TextPlace *cursor) {
    TextPlace from = *cursor, to;
    const unsigned action = (unsigned)((random_number() >> 16) % 6);
    const uint32_t before = document_sum(&editor->document);
    const int whole = bookmarks_are_whole(&editor->document);
    int result;
    move_cursor(&editor->document, &to);
    if ((random_number() >> 16) % 2) { to.paragraph = cursor->paragraph; to.place = 0; }
    if (to.paragraph < from.paragraph || (to.paragraph == from.paragraph && to.place < from.place)) { from = to; to = *cursor; }
    if (to.paragraph > from.paragraph + 6) from = to;
    edit_cursor_moved(editor);
    if (action == 0) result = edit_copy(editor, from, to);
    else if (action == 1) result = edit_letter_over(editor, cursor, from, to, 'x');
    else if (action == 2) result = edit_enter_over(editor, cursor, from, to);
    else if (action == 3) result = edit_paste(editor, cursor, from, to);
    else {
        result = edit_cut(editor, cursor, from, to);
        if (result == EDIT_DONE && action == 5) {
            result = edit_paste(editor, cursor, *cursor, *cursor);
            if (result != EDIT_DONE) return "pasting back refused";
            if (document_sum(&editor->document) != before) return "cut and paste changed the document";
            if (cursor->paragraph != to.paragraph || cursor->place != to.place) return "cursor not behind pasted text";
        }
    }
    if (result == EDIT_NO_MEMORY) return "clipping ran out of memory";
    if ((result != EDIT_DONE || action == 0) && document_sum(&editor->document) != before) return "document changed without an edit";
    if (whole && !bookmarks_are_whole(&editor->document)) return "clipping left half a bookmark";
    return NULL;
}

/* Exercises mostly typing, with consecutive deletion, splits, history and cursor movement. */
static const char *random_edits(Editor *editor, TextPlace *cursor) {
    size_t step;
    for (step = 0; step < 20000; ++step) {
        unsigned action = (unsigned)((random_number() >> 16) % 100);
        int result = EDIT_DONE;
        const char *problem;
        if (action < 63) {
            uint32_t letter = 32 + ((random_number() >> 16) % 95);
            if (action < 3) letter = letter_from_byte((uint8_t)(128 + (random_number() >> 16) % 128), editor->document.code_page);
            if (action == 3) letter = LETTER_TAB;
            result = edit_letter(editor, cursor, letter);
        } else if (action < 71) result = edit_backspace(editor, cursor);
        else if (action < 79) result = edit_delete(editor, cursor);
        else if (action < 83) result = edit_enter(editor, cursor);
        else if (action < 89) result = edit_undo(editor, cursor);
        else if (action < 93) result = edit_redo(editor, cursor);
        else if (action < 95) { if ((problem = random_formatting(editor, *cursor)) != NULL) return problem; }
        else if (action < 97) { if ((problem = random_clipping(editor, cursor)) != NULL) return problem; }
        else { move_cursor(&editor->document, cursor); edit_cursor_moved(editor); }
        if (result == EDIT_NO_MEMORY) return "edit ran out of memory";
        if (result < 0 && result != EDIT_BLOCKED) return "unexpected edit refusal";
        if ((step + 1) % 50 == 0 && (problem = check_editor(editor, *cursor)) != NULL) return problem;
    }
    return NULL;
}

/* Checks every whole-group swap through two complete history round trips. */
static const char *round_trip(Editor *editor, const Document *original, TextPlace *cursor) {
    const char *problem;
    unsigned pass;
    for (pass = 0; pass < 2; ++pass) {
        while (edit_undo(editor, cursor) == EDIT_DONE)
            if ((problem = check_editor(editor, *cursor)) != NULL) return problem;
        if (editor->saved_at != NEVER_SAVED && !same_document(&editor->document, original)) return "undo did not restore original";
        if (!pass) while (edit_redo(editor, cursor) == EDIT_DONE)
            if ((problem = check_editor(editor, *cursor)) != NULL) return problem;
    }
    return NULL;
}

/* Reads twice, stresses one copy, and reports one line after freeing all counted memory. */
int main(int argument_count, char **arguments) {
    Document original, working;
    Editor editor;
    TextPlace cursor = {0, 0};
    const char *problem = NULL, *read_problem = NULL;
    int have_original = 0, have_editor = 0;
    if (argument_count != 2) problem = "give one Word filename";
    else if (!word_read(&original, arguments[1], &read_problem)) problem = read_problem;
    else {
        have_original = 1;
        if (!word_read(&working, arguments[1], &read_problem)) problem = read_problem;
        else {
            editor_begin(&editor, &working); have_editor = 1;
            problem = check_editor(&editor, cursor);
            if (!problem) problem = check_note_deletions(&editor, &original, &cursor);
            if (!problem) problem = random_edits(&editor, &cursor);
            if (!problem) problem = round_trip(&editor, &original, &cursor);
        }
    }
    if (have_editor) editor_free(&editor);
    if (have_original) document_free(&original);
    if (memory_in_use()) problem = "memory was not freed";
    puts(problem ? problem : "same");
    return problem ? 1 : 0;
}
