/* Immutable paragraph editing and bounded, grouped undo history. */
#include "edit.h"
#include "memory.h"
#include "codepage.h"
#include <string.h>
#include <limits.h>

enum { TYPE_STEP = 1, BACK_STEP, DELETE_STEP, SINGLE_STEP };
/* Paragraphs side by side, taken as one text, in which a stretch gives way to something else. */
typedef struct {
    Paragraph *const *source;
    size_t sources, position, erased;
    /* What comes in its place. */
    const char *text;
    const LetterRun *runs;
    const Link *links;
    size_t inserted, run_count, link_count;
    const Editor *pasting; /* Set if this comes from the editor's clipping. */
} Replacement;
/* Which part of the outcome to build: everything, or what comes before or after a split. */
enum { WHOLE, FIRST_HALF, SECOND_HALF };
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

/* 1 if one end of a bookmark is among some paragraphs. */
static int has_bookmark_end(Paragraph *const *paragraphs, size_t count, unsigned kind, unsigned name) {
    size_t number, link;
    for (number = 0; number < count; ++number)
        for (link = 0; link < paragraphs[number]->link_count; ++link) {
            const Link *found = paragraph_links(paragraphs[number]) + link;
            if (found->kind == kind && found->name == name) return 1;
        }
    return 0;
}

/* A bookmark is pasted if both its ends were copied and the document hasn't got it any more, so that
   cutting and pasting moves it. All other links are always pasted. */
static int link_is_pasted(const Editor *editor, const Link *link) {
    const Clipping *clipping = &editor->clipping;
    const Document *document = &editor->document;
    const size_t blocks = clipping->part_count + clipping->note_count;
    if (link->kind > BOOKMARK_END) return 1;
    return has_bookmark_end(clipping->blocks, blocks, link->kind ^ 1, link->name) &&
        !has_bookmark_end(document->paragraphs, document->paragraph_count, link->kind, link->name);
}

/* Adds a link to a list in the order of their places, after those at the same place. */
static void add_link(Link *list, size_t *count, Link link) {
    size_t slot = (*count)++;
    while (slot && list[slot - 1].place > link.place) { list[slot] = list[slot - 1]; --slot; }
    list[slot] = link;
}

/* Lists the links that belong in the part being built: the old ones that survive, then the new ones.
   In a split, the first half keeps only what stood before it. */
static size_t build_links(const Replacement *replacement, Link *work, size_t start, int half) {
    size_t source, number, base = 0, link_count = 0;
    for (source = 0; source < replacement->sources; ++source) {
        const Paragraph *paragraph = replacement->source[source];
        for (number = 0; number < paragraph->link_count; ++number) {
            Link link = paragraph_links(paragraph)[number];
            const size_t old = base + link.place;
            if (link.kind == NOTE_TEXT) { if (half == SECOND_HALF) continue; }
            else {
                if (half == FIRST_HALF ? old >= replacement->position : half == SECOND_HALF && old < replacement->position) continue;
                if (old >= replacement->position && old < replacement->position + replacement->erased &&
                    link.kind > BOOKMARK_END) continue;
                if (collapsed_bookmark(replacement, &link, old, source)) continue;
                link.place = (uint32_t)(mapped_place(replacement, old) - start);
            }
            add_link(work, &link_count, link);
        }
        base += paragraph->text_length;
    }
    for (number = 0; number < replacement->link_count; ++number) {
        Link link = replacement->links[number];
        if (replacement->pasting && !link_is_pasted(replacement->pasting, &link)) continue;
        link.place = (uint32_t)(link.place + replacement->position - start);
        add_link(work, &link_count, link);
    }
    return link_count;
}

/* Builds the outcome's text from `start` to `end` as one paragraph, without changing any source. */
static Paragraph *build_paragraph(const Replacement *replacement, const Paragraph *model,
                                  size_t start, size_t end, int half) {
    size_t source, links = replacement->link_count, link_count, total = 0;
    size_t runs = 8 + (end - start) / 65532 + replacement->run_count, number, place = 0;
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
    for (number = 0; number < replacement->run_count; ++number) {
        append_span(&builder, replacement->text + place, replacement->runs[number].length, replacement->runs[number].format);
        place += replacement->runs[number].length;
    }
    append_range(&builder, replacement, replacement->position + replacement->erased, total);
    link_count = build_links(replacement, work, start, half);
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

/* Footnotes in a row, by their order in the document, and the paragraphs that hold their texts. */
typedef struct {
    size_t before, count;             /* Footnotes before these, and these. */
    size_t first, paragraph_count;
} NoteRange;

/* 1 if a footnote's text begins with this paragraph. */
static int begins_note(const Paragraph *paragraph) {
    size_t number;
    for (number = 0; number < paragraph->link_count; ++number)
        if (paragraph_links(paragraph)[number].kind == NOTE_TEXT) return 1;
    return 0;
}

/* Counts a paragraph's footnote numbers from `start` up to `end`. */
static size_t count_numbers(const Paragraph *paragraph, size_t start, size_t end) {
    size_t number, found = 0;
    for (number = 0; number < paragraph->link_count; ++number) {
        const Link *link = paragraph_links(paragraph) + number;
        found += link->kind == NOTE_NUMBER && link->place >= start && link->place < end;
    }
    return found;
}

/* Finds the footnotes whose numbers stand between two places. If there are none, `first` is where the text of
   a new one would go. Returns 0 if the texts can't be found. */
static int find_notes(const Document *document, TextPlace from, TextPlace to, NoteRange *notes) {
    const size_t everything = (size_t)-1;
    size_t number, ordinal = 0, behind = document->paragraph_count;
    memset(notes, 0, sizeof *notes);
    for (number = 0; number <= to.paragraph; ++number) {
        const Paragraph *paragraph = document->paragraphs[number];
        const size_t start = number < from.paragraph ? everything : number == from.paragraph ? from.place : 0;
        const size_t end = number == to.paragraph ? to.place : everything;
        if (number <= from.paragraph) notes->before += count_numbers(paragraph, 0, start);
        if (number >= from.paragraph) notes->count += count_numbers(paragraph, start, end);
    }
    notes->first = document->paragraph_count;
    for (number = 0; number < document->paragraph_count; ++number) {
        if (!begins_note(document->paragraphs[number])) continue;
        if (ordinal == notes->before) notes->first = number;
        if (ordinal++ == notes->before + notes->count) behind = number;
    }
    notes->paragraph_count = notes->count ? behind - notes->first : 0;
    return !notes->count || notes->paragraph_count;
}

/* 1 if a stretch of text runs into another footnote, or from the main text into one. */
static int crosses_note(const Document *document, TextPlace from, TextPlace to) {
    size_t number;
    for (number = from.paragraph + 1; number <= to.paragraph; ++number)
        if (begins_note(document->paragraphs[number])) return 1;
    return 0;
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

/* Fully built paragraphs, ready to take the place of old ones. */
typedef struct {
    size_t first, removed, added;
    Paragraph **fresh;
    unsigned kind;
    size_t note_first, notes_removed, notes_added; /* The same for the texts of footnotes, in the same undo step. */
    Paragraph **fresh_notes;
} Edit;

/* Changes the document and records it for undo, or changes nothing if there is no memory. */
static int commit_edit(Editor *editor, TextPlace *cursor, TextPlace after, const Edit *edit) {
    Change change, note, *last;
    Paragraph *replaced;
    const size_t first = edit->first, removed = edit->removed, added = edit->added;
    const size_t room = removed > added ? removed : added;
    const size_t note_room = edit->notes_removed > edit->notes_added ? edit->notes_removed : edit->notes_added;
    size_t number;
    const int merge = continues_step(editor, cursor, first, edit->kind);
    memset(&change, 0, sizeof change); memset(&note, 0, sizeof note);
    change.kept = merge ? &replaced : memory_resize(NULL, room * sizeof(Paragraph *));
    if (note_room) note.kept = memory_resize(NULL, note_room * sizeof(Paragraph *));
    if (!change.kept || (note_room && !note.kept) ||
        !memory_grow((void **)&editor->changes, &editor->change_room, editor->done + !merge + (note_room != 0), sizeof(Change)) ||
        !memory_grow((void **)&editor->document.paragraphs, &editor->document.paragraph_room,
                     editor->document.paragraph_count + added + edit->notes_added, sizeof(Paragraph *))) {
        if (!merge) memory_free(change.kept);
        memory_free(note.kept); return EDIT_NO_MEMORY;
    }
    /* No allocation or failure is possible after this point. */
    if (editor->saved_at != NEVER_SAVED && editor->saved_at > editor->done) editor->saved_at = NEVER_SAVED;
    while (editor->change_count > editor->done) discard_change(editor, editor->changes + --editor->change_count);
    change.first = first; change.kept_count = removed; change.present_count = added;
    change.cursor_before = *cursor; change.cursor_after = after; change.kind = (uint8_t)edit->kind;
    document_replace(&editor->document, first, removed, change.kept, added, edit->fresh);
    if (merge) {
        last = editor->changes + editor->done - 1;
        for (number = 0; number < removed; ++number) memory_free(change.kept[number]);
        last->cursor_after = after;
    } else {
        for (number = 0; number < removed; ++number) editor->kept_bytes += paragraph_size(change.kept[number]);
        editor->changes[editor->done++] = change;
    }
    if (note_room) {
        note.first = edit->note_first >= first + removed ? edit->note_first - removed + added : edit->note_first;
        note.kept_count = edit->notes_removed; note.present_count = edit->notes_added; note.with_previous = 1;
        note.cursor_before = after;
        if (after.paragraph >= note.first + note.kept_count) after.paragraph -= note.kept_count;
        note.cursor_after = after;
        document_replace(&editor->document, note.first, note.kept_count, note.kept, note.present_count, edit->fresh_notes);
        for (number = 0; number < note.kept_count; ++number) editor->kept_bytes += paragraph_size(note.kept[number]);
        editor->changes[editor->done++] = note;
    }
    editor->change_count = editor->done; editor->step_open = edit->kind != SINGLE_STEP;
    *cursor = after; editor->typing_format = -1; forget_old_groups(editor);
    return EDIT_DONE;
}

/* Sets up the replacement of the text between two places, and finds the footnotes that go with it.
   Returns EDIT_DONE, or EDIT_BLOCKED if footnotes are in the way. */
static int begin_replacement(const Editor *editor, TextPlace from, TextPlace to, Replacement *replacement, Edit *edit) {
    const Document *document = &editor->document;
    NoteRange notes;
    size_t number;
    memset(replacement, 0, sizeof *replacement); memset(edit, 0, sizeof *edit);
    if (crosses_note(document, from, to) || !find_notes(document, from, to, &notes)) return EDIT_BLOCKED;
    edit->first = from.paragraph; edit->removed = to.paragraph - from.paragraph + 1;
    edit->note_first = notes.first; edit->notes_removed = notes.paragraph_count;
    if (notes.count && notes.first < to.paragraph + 1) return EDIT_BLOCKED;
    replacement->source = document->paragraphs + from.paragraph;
    replacement->sources = edit->removed;
    replacement->position = from.place;
    for (number = 0; number + 1 < edit->removed; ++number) replacement->erased += replacement->source[number]->text_length;
    replacement->erased += to.place - from.place;
    return EDIT_DONE;
}

/* The length of the text that a replacement leaves. */
static size_t outcome_length(const Replacement *replacement) {
    size_t source, total = replacement->inserted - replacement->erased;
    for (source = 0; source < replacement->sources; ++source) total += replacement->source[source]->text_length;
    return total;
}

/* The format for a letter typed over the text between two places: that of the first letter it replaces, or
   else its neighbour's. A footnote number's special mark is taken off. Returns -1 without memory. */
static int typed_format(Editor *editor, TextPlace from, TextPlace to) {
    const Paragraph *paragraph = editor->document.paragraphs[from.paragraph];
    const int over = from.place < (from.paragraph == to.paragraph ? to.place : paragraph->text_length);
    const unsigned format = editor->typing_format >= 0 ? (unsigned)editor->typing_format :
        format_at(paragraph, over || !from.place ? from.place : from.place - 1);
    uint8_t bytes[255];
    size_t length;
    const uint8_t *stored = format_bytes(&editor->document.letter_formats, format, &length);
    if (length <= 3 || !(stored[3] & 0x40)) return (int)format;
    memcpy(bytes, stored, length);
    bytes[3] &= (uint8_t)~0x40;
    return format_number(&editor->document.letter_formats, bytes, length);
}

/* Replaces the text between two places by one letter, by a paragraph's end (`split`) or by nothing. */
static int replace_text(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to,
                        uint32_t letter, unsigned kind, int split) {
    FormatTable *formats = &editor->document.letter_formats;
    const size_t format_count = formats->count, format_used = formats->bytes_used;
    Replacement replacement;
    Edit edit;
    Paragraph model, *fresh[2] = {NULL, NULL};
    TextPlace after = from;
    LetterRun run;
    char text[4];
    size_t total;
    int result = begin_replacement(editor, from, to, &replacement, &edit);
    if (result != EDIT_DONE) return result;
    if (letter) {
        const int format = typed_format(editor, from, to);
        if (format < 0) return EDIT_NO_MEMORY;
        run.format = (uint16_t)format;
        run.length = (uint16_t)put_letter(text, letter);
        replacement.text = text; replacement.runs = &run; replacement.run_count = 1;
        replacement.inserted = run.length;
        after.place += run.length;
    }
    total = outcome_length(&replacement);
    if (split) {
        const Paragraph *left = replacement.source[0];
        model = *left;
        model.section = 0;
        if (paragraph_ends_in_break(left)) model.mark_format = (uint16_t)format_at(left, left->text_length - 1);
        fresh[0] = build_paragraph(&replacement, &model, 0, from.place, FIRST_HALF);
        model = *replacement.source[replacement.sources - 1];
        fresh[1] = build_paragraph(&replacement, &model, from.place, total, SECOND_HALF);
        ++after.paragraph; after.place = 0;
    } else {
        model = *replacement.source[replacement.sources - 1];
        fresh[0] = build_paragraph(&replacement, &model, 0, total, WHOLE);
    }
    edit.fresh = fresh; edit.added = split ? 2 : 1; edit.kind = kind;
    result = fresh[0] && (!split || fresh[1]) ? commit_edit(editor, cursor, after, &edit) : EDIT_NO_MEMORY;
    if (result != EDIT_DONE) {
        memory_free(fresh[0]); memory_free(fresh[1]);
        formats->count = format_count; formats->bytes_used = format_used;
    }
    return result;
}

/* Takes ownership without copying document storage. */
void editor_begin(Editor *editor, const Document *document) {
    memset(editor, 0, sizeof *editor); editor->document = *document; editor->typing_format = -1;
}

/* Gives back a clipping and leaves an empty one. */
static void clipping_free(Clipping *clipping) {
    size_t number;
    for (number = 0; number < clipping->part_count + clipping->note_count; ++number) memory_free(clipping->blocks[number]);
    memory_free(clipping->blocks);
    memset(clipping, 0, sizeof *clipping);
}

/* Releases the document, the clipping and both sides of history. */
void editor_free(Editor *editor) {
    size_t number;
    for (number = 0; number < editor->change_count; ++number) discard_change(editor, editor->changes + number);
    clipping_free(&editor->clipping);
    memory_free(editor->changes); document_free(&editor->document); memset(editor, 0, sizeof *editor);
}

/* Inserts a representable ordinary letter using its neighbour's formatting. */
int edit_letter(Editor *editor, TextPlace *cursor, uint32_t letter) {
    return edit_letter_over(editor, cursor, *cursor, *cursor, letter);
}

int edit_letter_over(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to, uint32_t letter) {
    if ((letter < 32 && letter != LETTER_TAB) || letter == 127 || byte_from_letter(letter, editor->document.code_page) < 0)
        return EDIT_WRONG_LETTER;
    return replace_text(editor, cursor, from, to, letter, TYPE_STEP, 0);
}

/* Splits the paragraph, leaving its end metadata on the second half. */
int edit_enter(Editor *editor, TextPlace *cursor) {
    return edit_enter_over(editor, cursor, *cursor, *cursor);
}

int edit_enter_over(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to) {
    return replace_text(editor, cursor, from, to, 0, SINGLE_STEP, 1);
}

int edit_erase(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to) {
    if (from.paragraph == to.paragraph && from.place == to.place) return EDIT_NOTHING;
    return replace_text(editor, cursor, from, to, 0, SINGLE_STEP, 0);
}

/* Joins a paragraph and the next one, unless a footnote begins there. */
static int join_paragraphs(Editor *editor, TextPlace *cursor, size_t first) {
    const Paragraph *left = editor->document.paragraphs[first];
    const TextPlace from = {first, left->text_length - (size_t)paragraph_ends_in_break(left)}, to = {first + 1, 0};
    return edit_erase(editor, cursor, from, to);
}

/* Deletes the preceding UTF-8 letter or joins at a paragraph's start. */
int edit_backspace(Editor *editor, TextPlace *cursor) {
    const Paragraph *paragraph = editor->document.paragraphs[cursor->paragraph];
    TextPlace from = *cursor;
    if (!from.place) return from.paragraph ? join_paragraphs(editor, cursor, from.paragraph - 1) : EDIT_NOTHING;
    do { --from.place; } while (from.place && ((unsigned char)paragraph_text(paragraph)[from.place] & 0xC0) == 0x80);
    return replace_text(editor, cursor, from, *cursor, 0, BACK_STEP, 0);
}

/* Deletes the following UTF-8 letter, treating a trailing break as a join. */
int edit_delete(Editor *editor, TextPlace *cursor) {
    const Paragraph *paragraph = editor->document.paragraphs[cursor->paragraph];
    TextPlace to = *cursor;
    size_t length;
    if (to.place == paragraph->text_length || paragraph_text(paragraph)[to.place] == LETTER_BREAK)
        return to.paragraph + 1 < editor->document.paragraph_count ? join_paragraphs(editor, cursor, to.paragraph) : EDIT_NOTHING;
    letter_at(paragraph_text(paragraph), paragraph->text_length, to.place, &length);
    to.place += length;
    return replace_text(editor, cursor, *cursor, to, 0, DELETE_STEP, 0);
}

/* A new block with the part of a paragraph from `start` to `end`. A bookmark's end may stand at the edge. */
static Paragraph *copy_part(const Paragraph *paragraph, size_t start, size_t end, int with_note_text) {
    const size_t links_size = paragraph->link_count * sizeof(Link);
    Paragraph heading = *paragraph, *result;
    Link *links = memory_resize(NULL, links_size + (paragraph->run_count + (size_t)1) * sizeof(LetterRun));
    LetterRun *runs;
    size_t number, begin = 0, link_count = 0, run_count = 0;
    if (!links) return NULL;
    runs = (LetterRun *)(links + paragraph->link_count);
    for (number = 0; number < paragraph->link_count; ++number) {
        Link link = paragraph_links(paragraph)[number];
        if (link.kind == NOTE_TEXT && !with_note_text) continue;
        if (link.place < start || link.place > end || (link.place == end && link.kind > BOOKMARK_END && link.kind != NOTE_TEXT)) continue;
        link.place -= (uint32_t)start;
        links[link_count++] = link;
    }
    for (number = 0; number < paragraph->run_count; ++number) {
        LetterRun run = paragraph_runs(paragraph)[number];
        const size_t behind = begin + run.length;
        const size_t low = begin > start ? begin : start, high = behind < end ? behind : end;
        if (low < high) {
            run.length = (uint16_t)(high - low);
            runs[run_count++] = run;
        }
        begin = behind;
    }
    heading.text_length = (uint32_t)(end - start);
    heading.link_count = (uint16_t)link_count;
    heading.run_count = (uint16_t)run_count;
    result = paragraph_new(&heading, links, runs, paragraph_text(paragraph) + start);
    memory_free(links);
    return result;
}

int edit_copy(Editor *editor, TextPlace from, TextPlace to) {
    const Document *document = &editor->document;
    Clipping fresh;
    NoteRange notes;
    size_t number, blocks;
    if (from.paragraph == to.paragraph && from.place == to.place) return EDIT_NOTHING;
    if (crosses_note(document, from, to) || !find_notes(document, from, to, &notes)) return EDIT_BLOCKED;
    fresh.part_count = to.paragraph - from.paragraph + 1;
    fresh.note_count = notes.paragraph_count;
    blocks = fresh.part_count + fresh.note_count;
    fresh.blocks = memory_resize(NULL, blocks * sizeof *fresh.blocks);
    if (!fresh.blocks) return EDIT_NO_MEMORY;
    memset(fresh.blocks, 0, blocks * sizeof *fresh.blocks);
    for (number = 0; number < blocks; ++number) {
        const int is_note = number >= fresh.part_count;
        const size_t source = is_note ? notes.first + number - fresh.part_count : from.paragraph + number;
        const Paragraph *paragraph = document->paragraphs[source];
        const size_t start = !number ? from.place : 0;
        const size_t end = number + 1 == fresh.part_count ? to.place : paragraph->text_length;
        fresh.blocks[number] = copy_part(paragraph, start, end, is_note);
        if (!fresh.blocks[number]) { clipping_free(&fresh); return EDIT_NO_MEMORY; }
    }
    clipping_free(&editor->clipping);
    editor->clipping = fresh;
    return EDIT_DONE;
}

int edit_cut(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to) {
    const int result = edit_copy(editor, from, to);
    return result == EDIT_DONE ? edit_erase(editor, cursor, from, to) : result;
}

int edit_can_paste(const Editor *editor) { return editor->clipping.part_count != 0; }

/* Lets a replacement put in one part of the clipping. */
static void insert_part(Replacement *replacement, const Paragraph *part) {
    replacement->text = paragraph_text(part); replacement->inserted = part->text_length;
    replacement->runs = paragraph_runs(part); replacement->run_count = part->run_count;
    replacement->links = paragraph_links(part); replacement->link_count = part->link_count;
}

/* A copy of a whole block of the clipping, without the bookmarks that can't be pasted. */
static Paragraph *pasted_block(const Editor *editor, const Paragraph *block) {
    Replacement replacement;
    memset(&replacement, 0, sizeof replacement);
    replacement.pasting = editor;
    insert_part(&replacement, block);
    return build_paragraph(&replacement, block, 0, block->text_length, WHOLE);
}

/* Builds the paragraphs that pasting leaves. The text before the place joins the first part and takes over
   its layout; the text behind it joins the last part and keeps its own, as the layout belongs to the end mark. */
static int build_pasted(const Editor *editor, Replacement *replacement, Paragraph **fresh) {
    Paragraph *const *parts = editor->clipping.blocks;
    const Paragraph *behind = replacement->source[replacement->sources - 1];
    const size_t last = editor->clipping.part_count - 1, position = replacement->position;
    size_t number;
    replacement->pasting = editor;
    insert_part(replacement, parts[0]);
    if (!last) {
        fresh[0] = build_paragraph(replacement, behind, 0, outcome_length(replacement), WHOLE);
        return fresh[0] != NULL;
    }
    fresh[0] = build_paragraph(replacement, parts[0], 0, position + parts[0]->text_length, FIRST_HALF);
    for (number = 1; number < last; ++number) fresh[number] = pasted_block(editor, parts[number]);
    insert_part(replacement, parts[last]);
    fresh[last] = build_paragraph(replacement, behind, position, outcome_length(replacement), SECOND_HALF);
    for (number = 0; number <= last; ++number) if (!fresh[number]) return 0;
    return 1;
}

/* 1 if a paragraph belongs to a footnote. Their texts come after all of the main text. */
static int inside_note(const Document *document, size_t paragraph) {
    size_t number;
    for (number = 0; number <= paragraph; ++number) if (begins_note(document->paragraphs[number])) return 1;
    return 0;
}

int edit_paste(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to) {
    const Clipping *clipping = &editor->clipping;
    const size_t parts = clipping->part_count, blocks = parts + clipping->note_count;
    Replacement replacement;
    Edit edit;
    TextPlace after;
    size_t number;
    int result, complete;
    if (!parts) return EDIT_NOTHING;
    if (clipping->note_count && inside_note(&editor->document, from.paragraph)) return EDIT_BLOCKED;
    result = begin_replacement(editor, from, to, &replacement, &edit);
    if (result != EDIT_DONE) return result;
    edit.fresh = memory_resize(NULL, blocks * sizeof *edit.fresh);
    if (!edit.fresh) return EDIT_NO_MEMORY;
    memset(edit.fresh, 0, blocks * sizeof *edit.fresh);
    edit.fresh_notes = edit.fresh + parts;
    edit.added = parts; edit.notes_added = clipping->note_count; edit.kind = SINGLE_STEP;
    complete = build_pasted(editor, &replacement, edit.fresh);
    for (number = parts; number < blocks; ++number) {
        edit.fresh[number] = pasted_block(editor, clipping->blocks[number]);
        if (!edit.fresh[number]) complete = 0;
    }
    after.paragraph = from.paragraph + parts - 1;
    after.place = clipping->blocks[parts - 1]->text_length + (parts == 1 ? from.place : 0);
    result = complete ? commit_edit(editor, cursor, after, &edit) : EDIT_NO_MEMORY;
    if (result != EDIT_DONE) for (number = 0; number < blocks; ++number) memory_free(edit.fresh[number]);
    memory_free(edit.fresh);
    return result;
}

void edit_select_all(const Editor *editor, TextPlace cursor, TextPlace *from, TextPlace *to) {
    const Document *document = &editor->document;
    const Paragraph *last;
    from->paragraph = cursor.paragraph; from->place = 0;
    to->paragraph = cursor.paragraph;
    while (from->paragraph && !begins_note(document->paragraphs[from->paragraph])) --from->paragraph;
    while (to->paragraph + 1 < document->paragraph_count && !begins_note(document->paragraphs[to->paragraph + 1])) ++to->paragraph;
    last = document->paragraphs[to->paragraph];
    to->place = last->text_length - (size_t)paragraph_ends_in_break(last);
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
    return inside_note(document, document->paragraph_count - 1);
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
    if (result == EDIT_DONE) {
        const Edit edit = {.first = first, .removed = count, .added = added, .fresh = fresh, .kind = SINGLE_STEP};
        result = commit_edit(editor, &cursor, cursor, &edit);
    }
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
