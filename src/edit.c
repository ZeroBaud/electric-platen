/* Immutable paragraph editing and bounded, grouped undo history. */
#include "edit.h"
#include "memory.h"
#include "codepage.h"
#include <string.h>
#include <limits.h>

enum { TYPE_STEP = 1, BACK_STEP, DELETE_STEP, SINGLE_STEP };
typedef struct {
    const Paragraph *source[2];
    size_t sources, position, erased, inserted;
    char letter[4];
    unsigned format;
} Replacement;
typedef struct {
    LetterRun *runs;
    char *text;
    size_t length, count, offset, start, end;
} Builder;

/* Finds the format of the letter at a byte position. */
static unsigned format_at(const Paragraph *paragraph, size_t place) {
    size_t run, behind = 0;
    for (run = 0; run < paragraph->run_count; ++run) {
        behind += paragraph_runs(paragraph)[run].length;
        if (place < behind) return paragraph_runs(paragraph)[run].format;
    }
    return paragraph->mark_format;
}

/* Appends the part of a formatted span which belongs in this output paragraph. */
static void append_span(Builder *builder, const char *text, size_t length, unsigned format) {
    size_t start = builder->offset, end = start + length, amount, available;
    builder->offset = end;
    if (start >= builder->end || end <= builder->start) return;
    if (end > builder->end) end = builder->end;
    if (start < builder->start) { text += builder->start - start; start = builder->start; }
    length = end - start;
    while (length) {
        LetterRun *last = builder->count ? builder->runs + builder->count - 1 : NULL;
        available = last && last->format == format ? 65535u - last->length : 0;
        amount = length < available ? length : available;
        /* The next run must begin at a UTF-8 letter boundary. */
        while (amount && amount < length && ((unsigned char)text[amount] & 0xC0) == 0x80) --amount;
        if (!amount) {
            last = builder->runs + builder->count++;
            last->length = 0; last->format = (uint16_t)format;
            amount = length < 65535u ? length : 65535u;
            while (amount < length && ((unsigned char)text[amount] & 0xC0) == 0x80) --amount;
        }
        memcpy(builder->text + builder->length, text, amount);
        last->length = (uint16_t)(last->length + amount);
        builder->length += amount; text += amount; length -= amount;
    }
}

/* Appends a range of the original concatenated paragraphs, retaining their runs. */
static void append_range(Builder *builder, const Replacement *replacement, size_t start, size_t end) {
    size_t source, run, base = 0;
    for (source = 0; source < replacement->sources; ++source) {
        const Paragraph *paragraph = replacement->source[source];
        size_t place = 0;
        for (run = 0; run < paragraph->run_count; ++run) {
            const LetterRun *item = paragraph_runs(paragraph) + run;
            size_t begin = base + place, behind = begin + item->length;
            size_t low = begin > start ? begin : start, high = behind < end ? behind : end;
            if (low < high) append_span(builder, paragraph_text(paragraph) + low - base, high - low, item->format);
            place += item->length;
        }
        base += paragraph->text_length;
    }
}

/* Maps an old link through one insertion or deletion. */
static size_t mapped_place(const Replacement *replacement, size_t place) {
    if (place < replacement->position) return place;
    if (place < replacement->position + replacement->erased) return replacement->position;
    return place - replacement->erased + replacement->inserted;
}

/* Removes both ends only when this deletion collapses a previously forward bookmark. */
static int collapsed_bookmark(const Replacement *replacement, const Link *link, size_t place, size_t origin) {
    size_t source, number, base = 0;
    if ((!replacement->erased && replacement->sources == 1) || link->kind > BOOKMARK_END) return 0;
    for (source = 0; source < replacement->sources; ++source) {
        const Paragraph *paragraph = replacement->source[source];
        for (number = 0; number < paragraph->link_count; ++number) {
            const Link *other = paragraph_links(paragraph) + number;
            size_t other_place = base + other->place;
            if (other->name != link->name || other->kind != (link->kind ^ 1)) continue;
            /* The paragraph mark lay between equal offsets on opposite sides of a join. */
            if ((link->kind == BOOKMARK_START ? place < other_place || (place == other_place && origin < source) :
                 other_place < place || (place == other_place && source < origin)) &&
                mapped_place(replacement, place) == mapped_place(replacement, other_place)) return 1;
        }
        base += paragraph->text_length;
    }
    return 0;
}

/* Copies surviving links into stable place order, selecting the requested Enter half. */
static size_t build_links(const Replacement *replacement, Link *work, size_t start, size_t end, int half) {
    size_t source, number, base = 0, link_count = 0;
    for (source = 0; source < replacement->sources; ++source) {
        const Paragraph *paragraph = replacement->source[source];
        for (number = 0; number < paragraph->link_count; ++number) {
            Link link = paragraph_links(paragraph)[number];
            size_t old = base + link.place, place = mapped_place(replacement, old);
            if (link.kind == NOTE_TEXT) { if (half == 2) continue; place = 0; }
            else if ((half == 1 && place >= end) || (half == 2 && place < start)) continue;
            if (old >= replacement->position && old < replacement->position + replacement->erased &&
                (link.kind == NOTE_NUMBER || link.kind == SEQUENCE_MARK || link.kind == SEQUENCE_REFERENCE)) continue;
            if (collapsed_bookmark(replacement, &link, old, source)) continue;
            link.place = (uint32_t)(link.kind == NOTE_TEXT ? 0 : place - start);
            /* A NOTE_TEXT stays at zero even if earlier equal-place links move. */
            {
                size_t slot = link_count++;
                while (slot && work[slot - 1].place > link.place) { work[slot] = work[slot - 1]; --slot; }
                work[slot] = link;
            }
        }
        base += paragraph->text_length;
    }
    return link_count;
}

/* Builds one whole replacement or one half of an Enter, without changing any source. */
static Paragraph *build_paragraph(const Replacement *replacement, const Paragraph *model,
                                  size_t start, size_t end, int half) {
    size_t source, links = 0, runs = 8 + (end - start) / 65532, total = 0, link_count;
    Paragraph heading = *model, *result;
    Link *work;
    Builder builder;
    for (source = 0; source < replacement->sources; ++source) {
        total += replacement->source[source]->text_length;
        links += replacement->source[source]->link_count;
        runs += replacement->source[source]->run_count;
    }
    /* Each long run can lose up to three bytes of room to a UTF-8 boundary. */
    if (end - start > UINT32_MAX ||
        runs > ((size_t)-1 - links * sizeof(Link) - (end - start)) / sizeof(LetterRun)) return NULL;
    work = memory_resize(NULL, links * sizeof(Link) + runs * sizeof(LetterRun) + end - start);
    if (!work) return NULL;
    memset(&builder, 0, sizeof builder);
    builder.runs = (LetterRun *)(work + links);
    builder.text = (char *)(builder.runs + runs); builder.start = start; builder.end = end;
    append_range(&builder, replacement, 0, replacement->position);
    append_span(&builder, replacement->letter, replacement->inserted, replacement->format);
    append_range(&builder, replacement, replacement->position + replacement->erased, total);
    link_count = build_links(replacement, work, start, end, half);
    if (builder.count > UINT16_MAX || link_count > UINT16_MAX) { memory_free(work); return NULL; }
    heading.text_length = (uint32_t)builder.length;
    heading.run_count = (uint16_t)builder.count; heading.link_count = (uint16_t)link_count;
    result = paragraph_new(&heading, work, builder.runs, builder.text);
    memory_free(work);
    return result;
}

/* Frees the side of a change which is outside the document. */
static void discard_change(Editor *editor, Change *change) {
    size_t number;
    for (number = 0; number < change->kept_count; ++number) {
        editor->kept_bytes -= paragraph_size(change->kept[number]);
        memory_free(change->kept[number]);
    }
    memory_free(change->kept);
}

/* Exchanges both sides using preallocated lists and paragraph capacity. */
static void swap_change(Editor *editor, Change *change) {
    size_t number, common = change->kept_count < change->present_count ? change->kept_count : change->present_count;
    size_t old_count = change->present_count;
    for (number = 0; number < change->kept_count; ++number) editor->kept_bytes -= paragraph_size(change->kept[number]);
    for (number = 0; number < old_count; ++number) editor->kept_bytes += paragraph_size(editor->document.paragraphs[change->first + number]);
    for (number = 0; number < common; ++number) {
        Paragraph *fresh = change->kept[number];
        document_replace(&editor->document, change->first + number, 1, change->kept + number, 1, &fresh);
    }
    document_replace(&editor->document, change->first + common, old_count - common,
                     change->kept + common, change->kept_count - common, change->kept + common);
    change->present_count = change->kept_count; change->kept_count = old_count;
}

/* Forgets whole oldest groups, keeping at least the newest group. */
static void forget_old_groups(Editor *editor) {
    size_t oldest, number;
    while (editor->kept_bytes > UNDO_LIMIT && editor->change_count) {
        oldest = 1;
        while (oldest < editor->change_count && editor->changes[oldest].with_previous) ++oldest;
        if (oldest == editor->change_count) break;
        for (number = 0; number < oldest; ++number) discard_change(editor, editor->changes + number);
        editor->done -= oldest; editor->change_count -= oldest;
        if (editor->saved_at != NEVER_SAVED) editor->saved_at = editor->saved_at < oldest ? NEVER_SAVED : editor->saved_at - oldest;
        memmove(editor->changes, editor->changes + oldest, editor->change_count * sizeof(Change));
    }
}

/* Locates the footnote range only when the edited letter actually carries note numbers. */
static int note_range(const Editor *editor, size_t first, size_t place, size_t *begin, size_t *count) {
    const Document *document = &editor->document;
    const Paragraph *paragraph = document->paragraphs[first];
    size_t number, paragraph_number, wanted = 0, ordinal = 0, removed = 0;
    *count = 0;
    for (number = 0; number < paragraph->link_count; ++number)
        if (paragraph_links(paragraph)[number].kind == NOTE_NUMBER && paragraph_links(paragraph)[number].place == place) ++removed;
    if (!removed) return 1;
    for (paragraph_number = 0; paragraph_number <= first; ++paragraph_number) {
        paragraph = document->paragraphs[paragraph_number];
        for (number = 0; number < paragraph->link_count; ++number)
            if (paragraph_links(paragraph)[number].kind == NOTE_NUMBER &&
                (paragraph_number < first || paragraph_links(paragraph)[number].place < place)) ++wanted;
    }
    *begin = document->paragraph_count;
    for (paragraph_number = 0; paragraph_number < document->paragraph_count; ++paragraph_number) {
        paragraph = document->paragraphs[paragraph_number];
        for (number = 0; number < paragraph->link_count; ++number) if (paragraph_links(paragraph)[number].kind == NOTE_TEXT) {
            if (ordinal == wanted) *begin = paragraph_number;
            if (ordinal++ == wanted + removed) { *count = paragraph_number - *begin; return *count != 0; }
        }
    }
    *count = document->paragraph_count - *begin;
    return *count != 0;
}

/* Recognises a continuing step, including any footnote deletions grouped with it. */
static int continues_step(const Editor *editor, const TextPlace *cursor, size_t first, unsigned kind) {
    size_t group, number, current_first;
    const Change *last;
    if (!editor->step_open || editor->done != editor->change_count || !editor->done || kind == SINGLE_STEP) return 0;
    last = editor->changes + editor->done - 1;
    if (last->cursor_after.paragraph != cursor->paragraph || last->cursor_after.place != cursor->place) return 0;
    group = editor->done - 1;
    while (editor->changes[group].with_previous) --group;
    current_first = editor->changes[group].first;
    /* Earlier deleted notes may have shifted the paragraph since this step began. */
    for (number = group + 1; number < editor->done; ++number)
        if (editor->changes[number].first < current_first) current_first -= editor->changes[number].kept_count;
    return editor->changes[group].kind == kind && current_first == first;
}

/* Commits fully built paragraphs and an optional footnote deletion as one undo group. */
static int commit_edit(Editor *editor, TextPlace *cursor, TextPlace after, size_t first,
                       size_t removed, Paragraph **fresh, size_t added, unsigned kind,
                       size_t note_first, size_t note_count) {
    Change change, note, *last = editor->done ? editor->changes + editor->done - 1 : NULL;
    Paragraph *replaced;
    size_t number, room = removed > added ? removed : added;
    int merge = continues_step(editor, cursor, first, kind);
    memset(&change, 0, sizeof change); memset(&note, 0, sizeof note);
    change.kept = merge ? &replaced : memory_resize(NULL, room * sizeof(Paragraph *));
    if (note_count) note.kept = memory_resize(NULL, note_count * sizeof(Paragraph *));
    if (!change.kept || (note_count && !note.kept) ||
        !memory_grow((void **)&editor->changes, &editor->change_room, editor->done + !merge + (note_count != 0), sizeof(Change)) ||
        !memory_grow((void **)&editor->document.paragraphs, &editor->document.paragraph_room,
                     editor->document.paragraph_count + (added > removed ? added - removed : 0), sizeof(Paragraph *))) {
        if (!merge) memory_free(change.kept);
        memory_free(note.kept); return EDIT_NO_MEMORY;
    }
    /* No allocation or failure is possible after this point. */
    if (editor->saved_at != NEVER_SAVED && editor->saved_at > editor->done) editor->saved_at = NEVER_SAVED;
    while (editor->change_count > editor->done) discard_change(editor, editor->changes + --editor->change_count);
    change.first = first; change.kept_count = removed; change.present_count = added;
    change.cursor_before = *cursor; change.cursor_after = after; change.kind = (uint8_t)kind;
    document_replace(&editor->document, first, removed, change.kept, added, fresh);
    if (merge) {
        last = editor->changes + editor->done - 1;
        for (number = 0; number < removed; ++number) memory_free(change.kept[number]);
        last->cursor_after = after;
    } else {
        for (number = 0; number < removed; ++number) editor->kept_bytes += paragraph_size(change.kept[number]);
        editor->changes[editor->done++] = change;
    }
    if (note_count) {
        if (note_first >= first + removed) note_first = note_first - removed + added;
        note.first = note_first; note.kept_count = note_count; note.with_previous = 1;
        note.cursor_before = after;
        if (after.paragraph >= note_first + note_count) after.paragraph -= note_count;
        note.cursor_after = after;
        document_replace(&editor->document, note_first, note_count, note.kept, 0, NULL);
        for (number = 0; number < note_count; ++number) editor->kept_bytes += paragraph_size(note.kept[number]);
        editor->changes[editor->done++] = note;
    }
    editor->change_count = editor->done; editor->step_open = kind != SINGLE_STEP;
    *cursor = after; editor->typing_format = -1; forget_old_groups(editor);
    return EDIT_DONE;
}

/* Builds an insertion, split, deletion or join, then publishes it atomically. */
static int replace_text(Editor *editor, TextPlace *cursor, size_t first, size_t removed,
                        size_t position, size_t erased, uint32_t letter, unsigned kind, int split) {
    Replacement replacement;
    Paragraph model, *fresh[2] = {NULL, NULL};
    TextPlace after = {first, position};
    size_t total, note_first = 0, note_count = 0, length, format_count = editor->document.letter_formats.count;
    size_t format_used = editor->document.letter_formats.bytes_used;
    int result = EDIT_NO_MEMORY;
    memset(&replacement, 0, sizeof replacement);
    replacement.sources = removed; replacement.source[0] = editor->document.paragraphs[first];
    if (removed == 2) replacement.source[1] = editor->document.paragraphs[first + 1];
    replacement.position = position; replacement.erased = erased;
    total = replacement.source[0]->text_length + (removed == 2 ? (size_t)replacement.source[1]->text_length : 0);
    if (erased && !note_range(editor, first, position, &note_first, &note_count)) return EDIT_BLOCKED;
    if (note_count && note_first < first + removed && note_first + note_count > first) return EDIT_BLOCKED;
    if (letter) {
        uint8_t bytes[255];
        const uint8_t *stored;
        replacement.inserted = put_letter(replacement.letter, letter);
        replacement.format = editor->typing_format >= 0 ? (unsigned)editor->typing_format :
            format_at(replacement.source[0], position ? position - 1 : 0);
        stored = format_bytes(&editor->document.letter_formats, replacement.format, &length);
        if (length > 3 && (stored[3] & 0x40)) {
            int number;
            memcpy(bytes, stored, length); bytes[3] &= (uint8_t)~0x40;
            number = format_number(&editor->document.letter_formats, bytes, length);
            if (number < 0) return EDIT_NO_MEMORY;
            replacement.format = (unsigned)number;
        }
        after.place += replacement.inserted;
    }
    total = total - erased + replacement.inserted;
    model = *replacement.source[removed - 1];
    if (split) {
        model.section = 0;
        if (paragraph_ends_in_break(replacement.source[0])) model.mark_format = (uint16_t)format_at(replacement.source[0], total - 1);
        fresh[0] = build_paragraph(&replacement, &model, 0, position, 1);
        model = *replacement.source[0];
        fresh[1] = build_paragraph(&replacement, &model, position, total, 2);
        after.paragraph = first + 1; after.place = 0;
    } else fresh[0] = build_paragraph(&replacement, &model, 0, total, 0);
    if (fresh[0] && (!split || fresh[1]))
        result = commit_edit(editor, cursor, after, first, removed, fresh, split ? 2 : 1, kind, note_first, note_count);
    if (result != EDIT_DONE) {
        memory_free(fresh[0]); memory_free(fresh[1]);
        editor->document.letter_formats.count = format_count; editor->document.letter_formats.bytes_used = format_used;
    }
    return result;
}

/* Takes ownership without copying document storage. */
void editor_begin(Editor *editor, const Document *document) {
    memset(editor, 0, sizeof *editor); editor->document = *document; editor->typing_format = -1;
}

/* Releases the document and both sides of history. */
void editor_free(Editor *editor) {
    size_t number;
    for (number = 0; number < editor->change_count; ++number) discard_change(editor, editor->changes + number);
    memory_free(editor->changes); document_free(&editor->document); memset(editor, 0, sizeof *editor);
}

/* Inserts a representable ordinary letter using its neighbour's formatting. */
int edit_letter(Editor *editor, TextPlace *cursor, uint32_t letter) {
    if ((letter < 32 && letter != LETTER_TAB) || letter == 127 || byte_from_letter(letter, editor->document.code_page) < 0)
        return EDIT_WRONG_LETTER;
    return replace_text(editor, cursor, cursor->paragraph, 1, cursor->place, 0, letter, TYPE_STEP, 0);
}

/* Splits the paragraph, leaving its end metadata on the second half. */
int edit_enter(Editor *editor, TextPlace *cursor) {
    return replace_text(editor, cursor, cursor->paragraph, 1, cursor->place, 0, 0, SINGLE_STEP, 1);
}

/* Joins adjacent paragraphs unless the second starts a footnote. */
static int join_paragraphs(Editor *editor, TextPlace *cursor, size_t first) {
    const Paragraph *left = editor->document.paragraphs[first], *right = editor->document.paragraphs[first + 1];
    size_t number, erased = (size_t)paragraph_ends_in_break(left);
    for (number = 0; number < right->link_count; ++number)
        if (paragraph_links(right)[number].kind == NOTE_TEXT) return EDIT_BLOCKED;
    return replace_text(editor, cursor, first, 2, left->text_length - erased, erased, 0, SINGLE_STEP, 0);
}

/* Deletes the preceding UTF-8 letter or joins at a paragraph's start. */
int edit_backspace(Editor *editor, TextPlace *cursor) {
    const Paragraph *paragraph = editor->document.paragraphs[cursor->paragraph];
    size_t place = cursor->place;
    if (!place) return cursor->paragraph ? join_paragraphs(editor, cursor, cursor->paragraph - 1) : EDIT_NOTHING;
    do { --place; } while (place && ((unsigned char)paragraph_text(paragraph)[place] & 0xC0) == 0x80);
    return replace_text(editor, cursor, cursor->paragraph, 1, place, cursor->place - place, 0, BACK_STEP, 0);
}

/* Deletes the following UTF-8 letter, treating a trailing break as a join. */
int edit_delete(Editor *editor, TextPlace *cursor) {
    const Paragraph *paragraph = editor->document.paragraphs[cursor->paragraph];
    size_t length;
    if (cursor->place == paragraph->text_length || paragraph_text(paragraph)[cursor->place] == LETTER_BREAK)
        return cursor->paragraph + 1 < editor->document.paragraph_count ? join_paragraphs(editor, cursor, cursor->paragraph) : EDIT_NOTHING;
    letter_at(paragraph_text(paragraph), paragraph->text_length, cursor->place, &length);
    return replace_text(editor, cursor, cursor->paragraph, 1, cursor->place, length, 0, DELETE_STEP, 0);
}

/* What a formatting command does: these letter values, or else these paragraph values. */
typedef struct {
    TextPlace from, to;
    const int *letter_values, *paragraph_values;
} Formatting;

/* The bytes of one paragraph's text between the two places. */
static void part_between(const Document *document, size_t number, TextPlace from, TextPlace to, size_t *start, size_t *end) {
    *start = number == from.paragraph ? from.place : 0;
    *end = number == to.paragraph ? to.place : document->paragraphs[number]->text_length;
}

/* The number of a letter format after the change, or an EDIT_ failure. */
static int changed_letters(Editor *editor, unsigned format, const int *values) {
    const int number = format_uses_style(&editor->document.letter_formats, format) ? EDIT_STYLED :
        letter_format_changed(&editor->document, format, values);
    return number == -1 ? EDIT_NO_MEMORY : number;
}

/* Adds a stretch of letters to a list of runs, to the last run if that has the same format. */
static void add_run(LetterRun *runs, size_t *count, size_t length, unsigned format) {
    if (!length) return;
    if (*count && runs[*count - 1].format == format && runs[*count - 1].length + length <= 65535u)
        runs[*count - 1].length = (uint16_t)(runs[*count - 1].length + length);
    else {
        runs[*count].length = (uint16_t)length;
        runs[(*count)++].format = (uint16_t)format;
    }
}

/* Lists a paragraph's runs with the letters from `start` to `end` changed. Room is needed for two more
   runs than before. Returns EDIT_DONE or a failure. */
static int changed_runs(Editor *editor, const Paragraph *paragraph, size_t start, size_t end,
                        const int *values, LetterRun *runs, size_t *count) {
    size_t number, begin = 0;
    for (number = 0; number < paragraph->run_count; ++number) {
        const LetterRun run = paragraph_runs(paragraph)[number];
        const size_t behind = begin + run.length;
        const size_t low = start < begin ? begin : start > behind ? behind : start;
        const size_t high = end < low ? low : end > behind ? behind : end;
        int format = run.format;
        if (low < high) format = changed_letters(editor, run.format, values);
        if (format < 0) return format;
        add_run(runs, count, low - begin, run.format);
        add_run(runs, count, high - low, (unsigned)format);
        add_run(runs, count, behind - high, run.format);
        begin = behind;
    }
    return EDIT_DONE;
}

/* Makes the changed copy of one paragraph. Returns EDIT_DONE or a failure. */
static int formatted_paragraph(Editor *editor, size_t number, const Formatting *formatting, Paragraph **result) {
    const Paragraph *paragraph = editor->document.paragraphs[number];
    Paragraph heading = *paragraph;
    LetterRun *runs;
    size_t start = 0, end = 0, count = 0;
    int format, outcome;
    if (formatting->paragraph_values) {
        if (format_uses_style(&editor->document.paragraph_formats, paragraph->paragraph_format)) return EDIT_STYLED;
        format = paragraph_format_changed(&editor->document, paragraph->paragraph_format, formatting->paragraph_values);
        if (format < 0) return EDIT_NO_MEMORY;
        heading.paragraph_format = (uint16_t)format;
    } else {
        part_between(&editor->document, number, formatting->from, formatting->to, &start, &end);
        if (number < formatting->to.paragraph && !paragraph_ends_in_break(paragraph)) {
            format = changed_letters(editor, paragraph->mark_format, formatting->letter_values);
            if (format < 0) return format;
            heading.mark_format = (uint16_t)format;
        }
    }
    runs = memory_resize(NULL, ((size_t)paragraph->run_count + 2) * sizeof *runs);
    if (!runs) return EDIT_NO_MEMORY;
    outcome = changed_runs(editor, paragraph, start, end, formatting->letter_values, runs, &count);
    if (outcome == EDIT_DONE && count <= UINT16_MAX) {
        heading.run_count = (uint16_t)count;
        *result = paragraph_new(&heading, paragraph_links(paragraph), runs, paragraph_text(paragraph));
    }
    memory_free(runs);
    return outcome == EDIT_DONE && !*result ? EDIT_NO_MEMORY : outcome;
}

/* 1 if two versions of a paragraph with the same text look the same. */
static int same_looks(const Paragraph *first, const Paragraph *second) {
    return first->run_count == second->run_count && first->mark_format == second->mark_format &&
        first->paragraph_format == second->paragraph_format &&
        memcmp(paragraph_runs(first), paragraph_runs(second), first->run_count * sizeof(LetterRun)) == 0;
}

/* 1 if a footnote is in the document: its text comes last then. */
static int has_footnotes(const Document *document) {
    size_t number, link;
    for (number = document->paragraph_count; number--;)
        for (link = 0; link < document->paragraphs[number]->link_count; ++link)
            if (paragraph_links(document->paragraphs[number])[link].kind == NOTE_TEXT) return 1;
    return 0;
}

/* Word can't keep a layout for the very last paragraph, which has no mark in the file. When that one is
   given a layout, Word 5.5 puts a plain empty paragraph after it, and so does this. */
static int needs_plain_end(const Document *document, const Formatting *formatting) {
    return formatting->paragraph_values && formatting->to.paragraph + 1 == document->paragraph_count &&
        !paragraph_ends_in_break(document->paragraphs[formatting->to.paragraph]) && !has_footnotes(document);
}

/* Changes all the paragraphs, or on a failure none of them. */
static int format_paragraphs(Editor *editor, TextPlace cursor, const Formatting *formatting) {
    Document *document = &editor->document;
    const size_t first = formatting->from.paragraph, count = formatting->to.paragraph - first + 1;
    const size_t letters = document->letter_formats.count, letter_bytes = document->letter_formats.bytes_used;
    const size_t layouts = document->paragraph_formats.count, layout_bytes = document->paragraph_formats.bytes_used;
    const size_t added = count + (size_t)needs_plain_end(document, formatting);
    const Paragraph plain = {0};
    Paragraph **fresh = memory_resize(NULL, added * sizeof *fresh);
    size_t number;
    int result = EDIT_DONE, changed = 0;
    if (!fresh) return EDIT_NO_MEMORY;
    memset(fresh, 0, added * sizeof *fresh);
    for (number = 0; number < count && result == EDIT_DONE; ++number) {
        result = formatted_paragraph(editor, first + number, formatting, fresh + number);
        if (result == EDIT_DONE && !same_looks(fresh[number], document->paragraphs[first + number])) changed = 1;
    }
    if (result == EDIT_DONE && !changed) result = EDIT_NOTHING;
    if (result == EDIT_DONE && added > count) {
        fresh[count] = paragraph_new(&plain, NULL, NULL, NULL);
        if (!fresh[count]) result = EDIT_NO_MEMORY;
    }
    if (result == EDIT_DONE)
        result = commit_edit(editor, &cursor, cursor, first, count, fresh, added, SINGLE_STEP, 0, 0);
    if (result != EDIT_DONE) {
        for (number = 0; number < added; ++number) memory_free(fresh[number]);
        document->letter_formats.count = letters; document->letter_formats.bytes_used = letter_bytes;
        document->paragraph_formats.count = layouts; document->paragraph_formats.bytes_used = layout_bytes;
    }
    memory_free(fresh);
    return result;
}

/* The format the next typed letter gets. */
static unsigned next_letter_format(const Editor *editor, TextPlace place) {
    if (editor->typing_format >= 0) return (unsigned)editor->typing_format;
    return format_at(editor->document.paragraphs[place.paragraph], place.place ? place.place - 1 : 0);
}

int edit_format_letters(Editor *editor, TextPlace cursor, TextPlace from, TextPlace to, const int *values) {
    Formatting formatting = {from, to, values, NULL};
    if (from.paragraph == to.paragraph && from.place == to.place) {
        const int format = changed_letters(editor, next_letter_format(editor, from), values);
        if (format < 0) return format;
        editor->typing_format = format;
        editor->step_open = 0;
        return EDIT_DONE;
    }
    return format_paragraphs(editor, cursor, &formatting);
}

int edit_format_paragraphs(Editor *editor, TextPlace cursor, size_t first, size_t last, const int *values) {
    Formatting formatting = {{first, 0}, {last, 0}, NULL, values};
    return format_paragraphs(editor, cursor, &formatting);
}

/* Adds one format's values to those found so far; different ones become MIXED. */
static void gather_values(const FormatTable *table, unsigned format, int property_count, int *values, int *found) {
    size_t length;
    const uint8_t *bytes = format_bytes(table, format, &length);
    int property;
    for (property = 0; property < property_count; ++property) {
        const int value = property_count == LETTER_PROPERTIES ? letter_property(bytes, length, property)
                                                              : paragraph_property(bytes, length, property);
        if (!*found) values[property] = value;
        else if (values[property] != value) values[property] = MIXED;
    }
    *found = 1;
}

void edit_letter_values(const Editor *editor, TextPlace from, TextPlace to, int *values) {
    const FormatTable *table = &editor->document.letter_formats;
    size_t number, run;
    int found = 0;
    for (number = from.paragraph; number <= to.paragraph; ++number) {
        const Paragraph *paragraph = editor->document.paragraphs[number];
        size_t start, end, begin = 0;
        part_between(&editor->document, number, from, to, &start, &end);
        for (run = 0; run < paragraph->run_count; ++run) {
            const size_t behind = begin + paragraph_runs(paragraph)[run].length;
            if (start < end && begin < end && behind > start)
                gather_values(table, paragraph_runs(paragraph)[run].format, LETTER_PROPERTIES, values, &found);
            begin = behind;
        }
        /* Paragraph marks can't be seen, so they count only where there is nothing else. */
        if (!found && number < to.paragraph && number + 1 == to.paragraph && !to.place)
            gather_values(table, paragraph->mark_format, LETTER_PROPERTIES, values, &found);
    }
    if (!found) gather_values(table, next_letter_format(editor, from), LETTER_PROPERTIES, values, &found);
}

void edit_paragraph_values(const Editor *editor, size_t first, size_t last, int *values) {
    int found = 0;
    for (; first <= last; ++first)
        gather_values(&editor->document.paragraph_formats, editor->document.paragraphs[first]->paragraph_format,
                      PARAGRAPH_PROPERTIES, values, &found);
}

/* Undoes a whole group, swapping rather than allocating. */
int edit_undo(Editor *editor, TextPlace *cursor) {
    Change *change;
    edit_cursor_moved(editor);
    if (!editor->done) return EDIT_NOTHING;
    do {
        change = editor->changes + --editor->done; swap_change(editor, change); *cursor = change->cursor_before;
    } while (change->with_previous);
    return EDIT_DONE;
}

/* Redoes a whole group in its original order without allocating. */
int edit_redo(Editor *editor, TextPlace *cursor) {
    Change *change;
    edit_cursor_moved(editor);
    if (editor->done == editor->change_count) return EDIT_NOTHING;
    do {
        change = editor->changes + editor->done++; swap_change(editor, change); *cursor = change->cursor_after;
    } while (editor->done < editor->change_count && editor->changes[editor->done].with_previous);
    return EDIT_DONE;
}

/* Ends a typing or deletion sequence after cursor movement. */
void edit_cursor_moved(Editor *editor) { editor->step_open = 0; editor->typing_format = -1; }

/* Reports whether the current history boundary is the saved one. */
int edit_unsaved(const Editor *editor) { return editor->saved_at != editor->done; }

/* Records a save and prevents the next edit from extending its preceding step. */
void edit_saved(Editor *editor) { editor->saved_at = editor->done; editor->step_open = 0; }
