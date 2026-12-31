/* Editing a list of pieces, and a history that keeps the pieces and links each change took away. */
#include "edit_parts.h"
#include "styles.h"
#include "style_files.h"
#include "codepage.h"
#include "memory.h"
#include "store.h"
#include "view_settings.h"
#include "hidden_text.h"
#include <string.h>

enum { TYPED_ROOM = STORE_PAGE, MOST_MERGED = 25, SPECIAL_MARK_BYTE = 3, SPECIAL_MARK = 0x40, FIRST_REAL_LETTER = 128 };

/* How the links around a replaced stretch behave. */
enum {
    IN_TEXT,             /* Those on erased letters go, but a bookmark's ends stay at the edge. */
    JOINING,             /* The same, but a link on the erased mark itself stays. */
    AMONG_NOTES,         /* Whole footnotes are replaced; the one behind them moves. */
    AT_LAST_NOTE,        /* The same at the end of the document. */
    SAME_TEXT            /* The text stays, only its formats change. */
};

static Clipping clipping;

/* ---- Lists in the scratch file ---- */

/* Counts pieces, or writes them one after another to a stored list. */
typedef struct {
    StoredList list;
    uint32_t written;
    uint16_t files;      /* Of all pieces seen. */
    const FormatChange *changes; /* If set, the pieces are given new formats on the way. */
    int change_count, table;
    unsigned sheet;      /* Whose styles are written out before those changes, or 0. */
} ListWriter;

/* Puts changes on top of an old one, after writing out the styles of a sheet. Returns the number of all together, or -1
   without memory. */
static int add_changes(int table, unsigned sheet, unsigned letters, int number, const FormatChange *changes, int count) {
    int done;
    if (sheet) {
        FormatChange direct;
        memset(&direct, 0, sizeof direct);
        direct.kind = CHANGE_STYLES;
        direct.values[0] = (int)sheet;
        direct.values[1] = (int)letters;
        number = change_number(table, (unsigned)number, &direct);
    }
    for (done = 0; done < count && number >= 0; ++done) number = change_number(table, (unsigned)number, changes + done);
    return number;
}

/* The letters that the style of the paragraph around a place gives. */
static unsigned letters_around(TextReader *reader, unsigned sheet, uint32_t place) {
    return sheet ? letters_of_paragraph(sheet, format_of_paragraph(reader, place)) : 0;
}

/* Counts a piece for a list, and notes which file it comes from. */
static int count_piece(void *context, const Piece *piece) {
    ListWriter *writer = context;
    ++writer->list.count;
    writer->files |= (uint16_t)(1u << piece->source);
    return 1;
}

/* Gives a piece a changed format, for which the styles of a sheet are written out first. Returns 0 without memory. */
static int change_piece(Piece *piece, int table, unsigned sheet, unsigned letters, const FormatChange *changes, int count) {
    uint16_t *format = table == LETTER_FORMATS ? &piece->letters : &piece->paragraphs;
    int number = add_changes(table, sheet, letters, piece->source == SCRATCH ? 0 : *format, changes, count);
    if (piece->source == SCRATCH && number >= 0) number = format_changed(table, *format, (unsigned)number, NULL);
    if (number < 0) return 0;
    *format = (uint16_t)number;
    return 1;
}

/* Writes a piece to its list in the scratch file, with its changed format. Returns 0 without room. */
static int write_piece(void *context, const Piece *piece) {
    ListWriter *writer = context;
    Piece copy = *piece;
    if (writer->changes && !change_piece(&copy, writer->table, writer->sheet, 0, writer->changes, writer->change_count)) return 0;
    return store_write(writer->list.place + writer->written++ * (uint32_t)sizeof copy, &copy, sizeof copy);
}

/* Room for a list. Small ones share pages. */
static uint32_t list_room(uint32_t bytes) {
    static const uint8_t zeros[sizeof(Piece) * MOST_MERGED] = {0};
    return bytes <= sizeof zeros ? store_add(zeros, (size_t)bytes) : store_reserve(bytes);
}

/* Stores the pieces between two places, with changed formats if `changes` is set: of paragraphs, or a style for letters. Other changes
   of letters go through change_letters(). A style that is applied replaces the whole format, so then no older style needs to be written out. */
static int store_changed_pieces(const Document *document, uint32_t from, uint32_t to, int table, const FormatChange *changes,
                                int change_count, StoredList *list, uint16_t *files) {
    ListWriter writer;
    memset(&writer, 0, sizeof writer);
    if (changes && changes->kind != CHANGE_REFERENCE) writer.sheet = document->shown_sheet;
    writer.table = table;
    writer.changes = changes;
    writer.change_count = change_count;
    list->place = list->count = 0;
    if (from >= to) return 1;
    if (!pieces_between(document, from, to, count_piece, &writer)) return 0;
    writer.list.place = list_room(writer.list.count * (uint32_t)sizeof(Piece));
    if (writer.list.place == NO_ROOM || !pieces_between(document, from, to, write_piece, &writer)) return 0;
    *list = writer.list;
    if (files) *files |= writer.files;
    return 1;
}

/* The same as they are. */
static int store_pieces(const Document *document, uint32_t from, uint32_t to, StoredList *list, uint16_t *files) {
    return store_changed_pieces(document, from, to, 0, NULL, 0, list, files);
}

/* Puts links into the scratch file. Returns 0 without room. */
int store_links(const Link *links, size_t count, StoredList *list) {
    list->count = (uint32_t)count;
    list->place = count ? list_room((uint32_t)(count * sizeof *links)) : 0;
    return !count || (list->place != NO_ROOM && store_write(list->place, links, count * sizeof *links));
}

/* ---- Changing the document ---- */

/* Finds where the footnotes begin, from a link that has none of their texts before it. */
static void find_main_end(Document *document, size_t number) {
    const Link *link = document->links + number;
    document->main_end = document->length;
    for (; number < document->link_count; ++number, ++link)
        if (link->kind == NOTE_TEXT) { document->main_end = link->place; return; }
}

/* Exchanges some links for others, which are in order, and moves those behind them. There is room for them. Returns a link before which
   there is no footnote's text: a long document has hundreds of links, and every letter typed comes here. */
static size_t put_links(Document *document, size_t first, size_t removed, const Link *links, size_t added, uint32_t shift) {
    const size_t behind = document->link_count - first - removed, old_notes = first_link_from(document, document->main_end);
    size_t number;
    Link *link;
    for (number = 0; number < removed; ++number) document->section_ends -= document->links[first + number].kind == SECTION_END;
    for (number = 0; number < added; ++number) document->section_ends += links[number].kind == SECTION_END;
    if (behind) memmove(document->links + first + added, document->links + first + removed, behind * sizeof *links);
    if (added) memcpy(document->links + first, links, added * sizeof *links);
    document->link_count = first + added + behind;
    if (shift) for (number = behind, link = document->links + first + added; number; --number, ++link) link->place += shift;
    if (old_notes <= first) return old_notes;
    for (number = 0; number < added; ++number) if (links[number].kind == NOTE_TEXT) return first + number;
    return old_notes < first + removed ? first + added : old_notes - removed + added;
}

/* Makes sure that a number of links fits. */
static int room_for_links(Document *document, size_t added) {
    return !added || memory_grow((void **)&document->links, &document->link_room, document->link_count + added, sizeof *document->links);
}

/* Notes that a stretch is about to be replaced, for edit_changes(). */
static void note_change(Editor *editor, uint32_t from, uint32_t to) {
    const uint32_t behind = editor->document.length - to;
    if (from < editor->changed_from) editor->changed_from = from;
    if (behind < editor->unchanged_behind) editor->unchanged_behind = behind;
}

int edit_changes(Editor *editor, uint32_t *from, uint32_t *behind) {
    const uint32_t length = editor->document.length;
    if (editor->changed_from == 0xFFFFFFFFul) return 0;
    *from = editor->changed_from < length ? editor->changed_from : length;
    *behind = editor->unchanged_behind < length - *from ? editor->unchanged_behind : length - *from;
    editor->changed_from = editor->unchanged_behind = 0xFFFFFFFFul;
    return 1;
}

Attachment edit_attachment(const Editor *editor) {
    Attachment present;
    memcpy(present.name, editor->document.style_sheet, sizeof present.name);
    present.sheet = editor->document.shown_sheet;
    present.file = editor->style_file;
    return present;
}

void edit_set_attachment(Editor *editor, const Attachment *attachment) {
    Document *document = &editor->document;
    memcpy(document->style_sheet, attachment->name, sizeof document->style_sheet);
    document->shown_sheet = attachment->sheet;
    editor->style_file = attachment->file;
    if (attachment->file) editor->style_files[attachment->file - 1].working = attachment->sheet;
    note_change(editor, 0, document->length);
}

/* Goes from one side of a change to the other. Returns 0, with nothing changed, if there is no room. */
static int swap_sides(Editor *editor, Change *change, int undoing) {
    Document *document = &editor->document;
    const ChangeSide *present = undoing ? &change->new_side : &change->old_side;
    const ChangeSide *wanted = undoing ? &change->old_side : &change->new_side;
    const size_t link_count = (size_t)wanted->links.count;
    const uint32_t behind = change->from + present->length;
    size_t notes;
    PieceSource source;
    Link *links;
    int done;
    if (change->kind == STYLE_STEP) {
        Attachment attachment;
        if (!store_read(SCRATCH, wanted->pieces.place, &attachment, sizeof attachment)) return 0;
        edit_set_attachment(editor, &attachment);
        return 1;
    }
    if (!change->has_new_lists) {
        if (!store_pieces(document, change->from, behind, &change->new_side.pieces, NULL) ||
            !store_links(document->links + change->first_link, (size_t)change->new_side.links.count, &change->new_side.links)) return 0;
        change->has_new_lists = 1;
    }
    if (!room_for_links(document, link_count)) return 0;
    links = memory_resize(NULL, (link_count + 1) * sizeof *links);
    if (!links) return 0;
    memset(&source, 0, sizeof source);
    source.list = wanted->pieces;
    note_change(editor, change->from, change->kind == SECTION_STEP ? document->length : behind);
    done = (!link_count || store_read(SCRATCH, wanted->links.place, links, link_count * sizeof *links)) &&
        pieces_put(document, change->from, behind, &source);
    if (done) {
        notes = put_links(document, (size_t)change->first_link, (size_t)present->links.count, links, link_count, wanted->length - present->length);
        document->last_paragraph_format = wanted->paragraph_format;
        document->last_mark_format = wanted->mark_format;
        document->final_section = wanted->final_section;
        find_main_end(document, notes);
    }
    memory_free(links);
    return done;
}

/* ---- Links around an edit ---- */

/* Where a link goes when the stretch it touches is replaced, or NO_PLACE if it goes away. */
#define NO_PLACE 0xFFFFFFFFul
static uint32_t link_after(const Replacement *edit, const Link *link) {
    const uint32_t place = link->place, moved = place - (edit->to - edit->from) + edit->inserted;
    if (edit->behaviour == SAME_TEXT || place < edit->from) return place;
    if (link->kind == NOTE_TEXT) {
        if (edit->behaviour == AT_LAST_NOTE) return place < edit->first_note ? place : NO_PLACE;
        if (edit->behaviour == AMONG_NOTES) return place < edit->to ? NO_PLACE : moved;
        return place == edit->from ? place : moved;
    }
    if (link->kind == SECTION_END) /* It belongs to the break before it. */
        return place == edit->from ? place : place <= edit->to ? NO_PLACE : moved;
    if (edit->behaviour == AT_LAST_NOTE)
        return place == edit->from || link->kind <= BOOKMARK_END ? edit->from : NO_PLACE;
    if (place >= edit->to) return moved;
    if (link->kind <= BOOKMARK_END) return edit->from + (edit->is_split ? edit->inserted : 0);
    return edit->behaviour == JOINING && place == edit->from ? place : NO_PLACE;
}

/* 1 if a bookmark had some text and has none left. */
static int is_collapsed(const Replacement *edit, const Link *links, size_t count, const Link *link) {
    size_t number;
    if (edit->from == edit->to || edit->behaviour == SAME_TEXT || link->kind > BOOKMARK_END) return 0;
    for (number = 0; number < count; ++number) {
        const Link *other = links + number;
        if (other->name != link->name || other->kind != (link->kind ^ 1)) continue;
        return (link->kind == BOOKMARK_START ? link->place < other->place : other->place < link->place) &&
            link_after(edit, link) == link_after(edit, other);
    }
    return 0;
}

/* 1 if the document has a link of a kind with this name. */
static int has_named_link(const Link *links, size_t count, unsigned kind, unsigned name) {
    size_t number;
    for (number = 0; number < count; ++number) if (links[number].kind == kind && links[number].name == name) return 1;
    return 0;
}

/* Adds a link to a list in the order of their places, after those at the same place. */
static void add_link(Link *list, size_t *count, Link link) {
    size_t slot = (*count)++;
    while (slot && list[slot - 1].place > link.place) { list[slot] = list[slot - 1]; --slot; }
    list[slot] = link;
}

/* Adds the links that come with a replacement. A bookmark comes along if both its ends do and the document
   hasn't got it any more, so that cutting and pasting moves it. */
static void add_new_links(const Document *document, const Replacement *edit, const Link *fresh, Link *list, size_t *count) {
    const size_t fresh_count = (size_t)edit->links.count;
    size_t number;
    for (number = 0; number < fresh_count; ++number) {
        Link link = fresh[number];
        if (link.kind <= BOOKMARK_END && (!has_named_link(fresh, fresh_count, link.kind ^ 1u, link.name) ||
            has_named_link(document->links, document->link_count, link.kind, link.name))) continue;
        link.place += edit->from;
        add_link(list, count, link);
    }
}

/* Lists the links around the stretch as they will be. `old` are those there now. */
static size_t new_links(const Document *document, const Replacement *edit, const Link *old, size_t old_count,
                        const Link *fresh, Link *list) {
    size_t number, count = 0;
    int behind;
    for (behind = 0; behind < 2; ++behind) {
        for (number = 0; number < old_count; ++number) {
            Link link = old[number];
            const uint32_t place = link_after(edit, &link);
            if (place == NO_PLACE || (place > edit->from) != behind || is_collapsed(edit, old, old_count, &link)) continue;
            link.place = place;
            add_link(list, &count, link);
        }
        if (!behind) add_new_links(document, edit, fresh, list, &count);
    }
    return count;
}

/* ---- History ---- */

/* Writes the change at `done` to its place again. */
static int store_current(Editor *editor) {
    return store_write(editor->done, &editor->current, sizeof editor->current);
}

/* 1 if this change goes on where the last one ended. */
static int continues_step(const Editor *editor, const Change *change) {
    const Change *last = &editor->current;
    if (!editor->step_open || editor->done == NO_CHANGE || change->kind == SINGLE_STEP || change->with_previous ||
        last->kind != change->kind || last->cursor_after != change->cursor_before) return 0;
    if (change->kind == TYPE_STEP) return !change->old_side.length && change->from == last->from + last->new_side.length;
    return !change->new_side.length && !last->new_side.length &&
        last->old_side.pieces.count + change->old_side.pieces.count <= MOST_MERGED &&
        last->old_side.links.count + change->old_side.links.count <= MOST_MERGED &&
        (change->kind == BACK_STEP ? change->from + change->old_side.length == last->from : change->from == last->from);
}

/* Makes one list of two small ones. */
static int join_pieces(const StoredList *first, const StoredList *second, StoredList *joined) {
    Piece pieces[MOST_MERGED];
    size_t count = (size_t)first->count, number, kept = 0;
    if (count && !store_read(SCRATCH, first->place, pieces, count * sizeof *pieces)) return 0;
    if (second->count && !store_read(SCRATCH, second->place, pieces + count, (size_t)second->count * sizeof *pieces)) return 0;
    count += (size_t)second->count;
    for (number = 1; number < count; ++number) {
        const Piece *piece = pieces + number;
        Piece *last = pieces + kept;
        if (piece->source == last->source && piece->letters == last->letters && piece->paragraphs == last->paragraphs &&
            piece->place == last->place + last->length) last->length += piece->length;
        else pieces[++kept] = *piece;
    }
    joined->count = (uint32_t)kept + 1;
    joined->place = store_add(pieces, (size_t)joined->count * sizeof *pieces);
    return joined->place != NO_ROOM;
}

/* The same for the links that deletions took away or moved. Both changes list those at the place where they meet. */
static int join_links(const Change *last, const Change *change, StoredList *joined) {
    Link links[MOST_MERGED], old[MOST_MERGED];
    const int backwards = change->kind == BACK_STEP;
    const StoredList *first = backwards ? &change->old_side.links : &last->old_side.links;
    const StoredList *second = backwards ? &last->old_side.links : &change->old_side.links;
    size_t number, count = 0;
    if (first->count && !store_read(SCRATCH, first->place, old, (size_t)first->count * sizeof *old)) return 0;
    for (number = 0; number < first->count; ++number)
        if (!backwards || old[number].place < last->from) links[count++] = old[number];
    if (second->count && !store_read(SCRATCH, second->place, old, (size_t)second->count * sizeof *old)) return 0;
    for (number = 0; number < second->count; ++number) {
        if (!backwards && old[number].place <= last->from) continue;
        links[count] = old[number];
        if (!backwards) links[count].place += last->old_side.length;
        ++count;
    }
    return store_links(links, count, joined);
}

/* Lets the last step take in another change. Returns 0 if there is no room. */
static int extend_step(Editor *editor, const Change *change) {
    Change joined = editor->current;
    if (change->kind == TYPE_STEP) joined.new_side.length += change->new_side.length;
    else {
        const int backwards = change->kind == BACK_STEP;
        const ChangeSide *last = &editor->current.old_side;
        if (!join_pieces(backwards ? &change->old_side.pieces : &last->pieces, backwards ? &last->pieces : &change->old_side.pieces,
                         &joined.old_side.pieces) || !join_links(&editor->current, change, &joined.old_side.links)) return 0;
        joined.old_side.length += change->old_side.length;
        joined.from = change->from;
        joined.first_link = change->first_link;
        joined.new_side.links = change->new_side.links;
    }
    joined.cursor_after = change->cursor_after;
    editor->current = joined;
    store_current(editor); /* It counts from memory; the disk is for later. */
    return 1;
}

/* Finds room for the next change in the history. */
static int reserve_record(Editor *editor) {
    static const Change empty = {0};
    if (editor->next_record == NO_CHANGE) editor->next_record = store_add(&empty, sizeof empty);
    return editor->next_record != NO_CHANGE;
}

/* The state of the document as it is now; 0 as it was opened. */
static uint32_t edit_state(const Editor *editor) { return editor->done == NO_CHANGE ? 0 : editor->current.state; }

/* Adds a change to the history, in the room reserved for it. */
static void record_change(Editor *editor, Change *change) {
    if (continues_step(editor, change) && extend_step(editor, change)) return;
    if (change->kind == STYLE_STEP && !change->has_new_lists) change->state = edit_state(editor);
    else change->state = ++editor->last_state;
    change->previous = editor->done;
    change->next = NO_CHANGE;
    editor->done = editor->next_record;
    editor->next_record = NO_CHANGE;
    editor->current = *change;
    store_current(editor);
}

/* Takes the last change back. Returns 0 without room. */
static int undo_change(Editor *editor) {
    if (!swap_sides(editor, &editor->current, 1)) return 0;
    editor->current.next = editor->redo;
    if (!store_current(editor)) { /* Then it can't be redone. */
        store_failed();
        editor->redo = NO_CHANGE;
    } else editor->redo = editor->done;
    editor->done = editor->current.previous;
    if (editor->done != NO_CHANGE && !store_read(SCRATCH, editor->done, &editor->current, sizeof editor->current)) editor->done = NO_CHANGE;
    return 1;
}

void join_last_change(Editor *editor) {
    editor->current.with_previous = 1;
    store_current(editor);
}

int take_back_change(Editor *editor) {
    if (!undo_change(editor)) return 0;
    editor->redo = NO_CHANGE;
    editor->step_open = 0;
    return 1;
}

void take_back_step(Editor *editor, uint32_t *cursor) {
    edit_undo(editor, cursor);
    editor->redo = NO_CHANGE;
}

void set_step_cursor(Editor *editor, uint32_t cursor) {
    editor->current.cursor_after = cursor;
    store_current(editor);
}

/* Replaces a stretch of the document and records it, or changes nothing. */
static int apply(Editor *editor, const Replacement *edit, uint32_t cursor_before, uint32_t cursor_after, unsigned kind, int with_previous) {
    Document *document = &editor->document;
    const int is_same = edit->behaviour == SAME_TEXT;
    /* Links don't notice a change of formats, nor a mark that is added at the very end. */
    const size_t first = is_same ? document->link_count : first_link_from(document, edit->from);
    const size_t old_count = is_same ? 0 : first_link_from(document, edit->to + 1) - first;
    const uint32_t old_from = editor->changed_from, old_behind = editor->unchanged_behind;
    const size_t fresh_count = (size_t)edit->links.count;
    Link *links = memory_resize(NULL, (old_count + 2 * fresh_count + 1) * sizeof *links), *fresh;
    size_t new_count = 0, notes;
    PieceSource source;
    Change change;
    int done;
    if (!links) return EDIT_NO_ROOM;
    fresh = links + old_count + fresh_count;
    memset(&change, 0, sizeof change);
    change.from = edit->from;
    change.first_link = (uint32_t)first;
    change.cursor_before = cursor_before;
    change.cursor_after = cursor_after;
    change.kind = (uint8_t)kind;
    change.with_previous = (uint8_t)with_previous;
    change.old_side.length = edit->to - edit->from;
    change.old_side.paragraph_format = document->last_paragraph_format;
    change.old_side.mark_format = document->last_mark_format;
    change.old_side.final_section = change.new_side.final_section = document->final_section;
    change.new_side.length = edit->inserted;
    change.new_side.paragraph_format = edit->paragraph_format;
    change.new_side.mark_format = edit->mark_format;
    memset(&source, 0, sizeof source);
    source.first = &edit->before;
    source.first_count = 1;
    source.list = edit->pieces;
    source.fill = edit->fill;
    source.context = edit->context;
    source.last = edit->after;
    note_change(editor, edit->from, edit->to);
    /* All that can fail comes before the document changes. */
    done = reserve_record(editor) && store_pieces(document, edit->from, edit->to, &change.old_side.pieces, NULL) &&
        store_links(document->links + first, old_count, &change.old_side.links) &&
        (!fresh_count || store_read(SCRATCH, edit->links.place, fresh, fresh_count * sizeof *fresh)) &&
        room_for_links(document, fresh_count) && pieces_put(document, edit->from, edit->to, &source);
    if (done) {
        if (!is_same) new_count = new_links(document, edit, document->links + first, old_count, fresh, links);
        notes = put_links(document, first, old_count, links, new_count, edit->inserted - change.old_side.length);
        document->last_paragraph_format = edit->paragraph_format;
        document->last_mark_format = edit->mark_format;
        find_main_end(document, notes);
        change.new_side.links.count = (uint32_t)new_count;
        record_change(editor, &change);
    }
    memory_free(links);
    if (!done) { /* Then nothing needs to be drawn again either. */
        editor->changed_from = old_from;
        editor->unchanged_behind = old_behind;
        return EDIT_NO_ROOM;
    }
    editor->redo = NO_CHANGE;
    editor->step_open = kind != SINGLE_STEP;
    editor->typing_format = -1;
    return EDIT_DONE;
}

/* Sets up a replacement that leaves the last paragraph's formats alone. */
void begin_replacement(const Document *document, Replacement *edit, uint32_t from, uint32_t to) {
    memset(edit, 0, sizeof *edit);
    edit->from = from;
    edit->to = to;
    edit->paragraph_format = document->last_paragraph_format;
    edit->mark_format = document->last_mark_format;
}

/* ---- Footnotes ---- */

/* The footnotes whose numbers stand in a stretch of the main text. */
typedef struct {
    size_t before, count;
    uint32_t start, behind;  /* Their texts, up to the next footnote or the document's end. */
    int is_last;             /* 1 if no footnote follows them. */
} NoteRange;

/* The place of a footnote's text by its order, or the document's end. */
uint32_t note_place(const Document *document, size_t ordinal) {
    size_t number = first_link_from(document, document->main_end); /* None is before that. */
    for (; number < document->link_count; ++number)
        if (document->links[number].kind == NOTE_TEXT && !ordinal--) return document->links[number].place;
    return NO_PLACE;
}

/* Finds the footnotes whose numbers stand in a stretch of text, and where their own texts are. */
static void find_notes(const Document *document, uint32_t from, uint32_t to, NoteRange *notes) {
    size_t number;
    memset(notes, 0, sizeof *notes);
    for (number = 0; number < document->link_count && document->links[number].place < to; ++number) {
        if (document->links[number].kind != NOTE_NUMBER) continue;
        if (document->links[number].place < from) ++notes->before; else ++notes->count;
    }
    notes->start = note_place(document, notes->before);
    notes->behind = note_place(document, notes->before + notes->count);
    notes->is_last = notes->behind == NO_PLACE;
    if (notes->start == NO_PLACE) notes->start = document->length;
    if (notes->is_last) notes->behind = document->length;
}

/* 1 if a stretch of text runs into another footnote, or from the main text into one. */
int crosses_note(const Document *document, uint32_t from, uint32_t to) {
    size_t number;
    for (number = first_link_from(document, from + 1); number < document->link_count && document->links[number].place <= to; ++number)
        if (document->links[number].kind == NOTE_TEXT) return 1;
    return 0;
}

/* The two bytes of a paragraph mark with these formats, as a piece. Returns 0 without room. */
int make_mark(Piece *piece, unsigned letters, unsigned paragraphs) {
    static const uint8_t mark[] = {LETTER_CR, LETTER_LF};
    memset(piece, 0, sizeof *piece);
    piece->place = store_add(mark, sizeof mark);
    piece->length = sizeof mark;
    piece->letters = (uint16_t)letters;
    piece->paragraphs = (uint16_t)paragraphs;
    piece->source = SCRATCH;
    return piece->place != NO_ROOM;
}

/* 1 if some text in a list of pieces ends in a break, and so needs no mark. */
static int ends_in_break(const StoredList *list) {
    Piece piece;
    uint8_t byte = 0;
    if (!list->count || !store_read(SCRATCH, list->place + (list->count - 1) * (uint32_t)sizeof piece, &piece, sizeof piece)) return 0;
    return store_read((int)piece.source, piece.place + piece.length - 1, &byte, 1) && byte == LETTER_BREAK;
}

/* Takes the last footnotes away, with the mark before them. That mark's paragraph becomes the document's last. */
static void remove_last_notes(const Document *document, const NoteRange *notes, Replacement *edit) {
    TextReader reader;
    uint32_t mark = notes->start;
    reader_begin(&reader, document, notes->start);
    if (notes->start) {
        const int is_break = text_byte(&reader, notes->start - 1) == LETTER_BREAK;
        edit->paragraph_format = (uint16_t)paragraph_format_at(&reader, notes->start - 1, NULL);
        mark = notes->start - (is_break ? 0 : 2);
        edit->mark_format = (uint16_t)letter_format_at(&reader, is_break ? notes->start - 1 : mark, NULL);
    }
    edit->from = mark;
}

/* Replaces footnotes' texts by those of the clipping, or by nothing. */
static int replace_notes(Editor *editor, uint32_t cursor, const NoteRange *notes, const Clipping *pasted) {
    Document *document = &editor->document;
    const int adds = pasted && pasted->note_links.count;
    Replacement edit;
    if (!notes->count && !adds) return EDIT_NOTHING;
    begin_replacement(document, &edit, notes->start, notes->behind);
    edit.behaviour = notes->is_last ? AT_LAST_NOTE : AMONG_NOTES;
    edit.first_note = notes->count ? notes->start : NO_PLACE;
    if (adds) {
        edit.pieces = pasted->note_pieces;
        edit.links = pasted->note_links;
        edit.inserted = pasted->note_length;
        if (!notes->is_last) {
            if (!ends_in_break(&pasted->note_pieces) &&
                !make_mark(&edit.after, pasted->note_mark_format, pasted->note_paragraph_format)) return EDIT_NO_ROOM;
            edit.inserted += edit.after.length;
        } else {
            edit.paragraph_format = pasted->note_paragraph_format;
            edit.mark_format = pasted->note_mark_format;
        }
        if (notes->is_last && !notes->count) { /* The paragraph that was the last now needs its mark. */
            if (!make_mark(&edit.before, document->last_mark_format, document->last_paragraph_format)) return EDIT_NO_ROOM;
            edit.inserted += edit.before.length;
        }
    } else if (notes->is_last) remove_last_notes(document, notes, &edit);
    if (edit.before.length) {
        /* The clipping's places count from its own start, which is behind the mark. */
        Link *links = memory_resize(NULL, (size_t)edit.links.count * sizeof *links);
        size_t number;
        int done = links && store_read(SCRATCH, edit.links.place, links, (size_t)edit.links.count * sizeof *links);
        for (number = 0; done && number < edit.links.count; ++number) links[number].place += edit.before.length;
        done = done && store_links(links, (size_t)edit.links.count, &edit.links);
        memory_free(links);
        if (!done) return EDIT_NO_ROOM;
    }
    return apply(editor, &edit, cursor, cursor, SINGLE_STEP, 0);
}

/* Applies a replacement in the text, together with the footnotes that go or come with it. */
int replace_with_notes(Editor *editor, uint32_t *cursor, const Replacement *edit, unsigned kind, const Clipping *pasted) {
    const uint32_t before = *cursor, after = edit->from + edit->inserted;
    Replacement text = *edit;
    NoteRange notes;
    int result, has_notes;
    if (crosses_note(&editor->document, edit->from, edit->to)) return EDIT_BLOCKED;
    find_notes(&editor->document, edit->from, edit->to, &notes);
    /* A footnote can't stand in a footnote's text, nor lose it to the same stroke. */
    if (notes.count && notes.start < edit->to) return EDIT_BLOCKED;
    result = replace_notes(editor, before, &notes, pasted);
    if (result < 0) return result;
    has_notes = result == EDIT_DONE;
    text.paragraph_format = editor->document.last_paragraph_format;
    text.mark_format = editor->document.last_mark_format;
    result = apply(editor, &text, before, after, has_notes ? (unsigned)SINGLE_STEP : kind, has_notes);
    if (result == EDIT_DONE) *cursor = after;
    else if (has_notes) {
        undo_change(editor);
        editor->redo = NO_CHANGE;
    }
    return result;
}

/* ---- Beginning and end ---- */

void editor_begin(Editor *editor, const Document *document) {
    memset(editor, 0, sizeof *editor);
    editor->document = *document;
    editor->changed_from = editor->unchanged_behind = 0xFFFFFFFFul;
    editor->done = editor->redo = editor->next_record = NO_CHANGE;
    editor->typing_format = -1;
}

void editor_free(Editor *editor) {
    style_files_free(editor);
    document_free(&editor->document);
    memset(editor, 0, sizeof *editor);
}

/* ---- Typing and deleting ---- */

/* The letter format at a place; at the end of the text that of the last paragraph's mark. */
static unsigned format_at(TextReader *reader, uint32_t place) {
    return place < reader->document->length ? letter_format_at(reader, place, NULL) : reader->document->last_mark_format;
}

/* 1 if a letter behind an annotation's number belongs to its mark: Word gives it the number's style, and it may be raised. */
int in_annotation_mark(TextReader *reader, uint32_t place) {
    enum { ANNOTATION_STYLE = 0x35 };
    size_t length;
    const uint8_t *bytes = format_bytes(LETTER_FORMATS, letter_format_at(reader, place, NULL), &length);
    return (length && bytes[0] == ANNOTATION_STYLE) || letter_property(bytes, length, RAISED_HALF_POINTS) > 0;
}

/* The place of the note number that a letter is or whose mark it belongs to, or NO_ROOM. */
static uint32_t note_number_at(TextReader *reader, uint32_t place) {
    enum { ANNOTATION_NUMBER = 4, LONGEST_MARK = 20 };
    const Document *document = reader->document;
    size_t number = first_link_from(document, place + 1);
    uint32_t start, letter;
    while (number && document->links[number - 1].kind != NOTE_NUMBER && place - document->links[number - 1].place < LONGEST_MARK) --number;
    if (!number || document->links[number - 1].kind != NOTE_NUMBER) return NO_ROOM;
    start = document->links[number - 1].place;
    if (start == place) return start;
    if (place - start > LONGEST_MARK || text_byte(reader, start) != ANNOTATION_NUMBER) return NO_ROOM;
    for (letter = start + 1; letter <= place; ++letter) if (!in_annotation_mark(reader, letter)) return NO_ROOM;
    return start;
}

/* The format of the letter that a new one at this place takes after. Behind a footnote's number that is the text before
   the number, which is raised itself, or if the paragraph begins with the number, the text or mark behind it. */
static unsigned neighbour_format(const Editor *editor, uint32_t place) {
    TextReader reader;
    if (editor->typing_format >= 0) return (unsigned)editor->typing_format;
    reader_begin(&reader, &editor->document, place);
    while (!starts_paragraph(&reader, place)) {
        const uint32_t number = note_number_at(&reader, place - 1);
        if (number == NO_ROOM) { --place; break; }
        place = number;
    }
    while (place < editor->document.length && note_number_at(&reader, place) != NO_ROOM) ++place;
    return format_at(&reader, place);
}

/* The format for a letter typed over a stretch: that of the first letter or mark it replaces, or else its
   neighbour's. A footnote number's special mark is taken off. Returns -1 without memory. */
int typed_format(const Editor *editor, uint32_t from, uint32_t to) {
    TextReader reader;
    unsigned format = neighbour_format(editor, from);
    uint8_t bytes[255];
    size_t length;
    const uint8_t *stored;
    reader_begin(&reader, &editor->document, from);
    if (from < to && editor->typing_format < 0) format = format_at(&reader, from);
    stored = format_bytes(LETTER_FORMATS, format, &length);
    if (length <= SPECIAL_MARK_BYTE || !(stored[SPECIAL_MARK_BYTE] & SPECIAL_MARK)) return (int)format;
    memcpy(bytes, stored, length);
    bytes[SPECIAL_MARK_BYTE] &= (uint8_t)~SPECIAL_MARK;
    return format_number(LETTER_FORMATS, bytes, length);
}

/* Stores a typed letter right behind the one before. Returns its place or NO_ROOM. */
static uint32_t store_typed(Editor *editor, uint8_t byte) {
    if (!editor->typed_room) {
        editor->typed_place = store_reserve(TYPED_ROOM);
        if (editor->typed_place == NO_ROOM) return NO_ROOM;
        editor->typed_room = TYPED_ROOM;
    }
    if (!store_write(editor->typed_place, &byte, 1)) return NO_ROOM;
    --editor->typed_room;
    return editor->typed_place++;
}

int edit_letter(Editor *editor, uint32_t *cursor, uint32_t letter) {
    return edit_letter_over(editor, cursor, *cursor, *cursor, letter);
}

int edit_letter_over(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, uint32_t letter) {
    const int byte = (letter < 32 && letter != LETTER_TAB) || letter == 127 ? -1 : byte_from_letter(letter, editor->document.code_page);
    Replacement edit;
    int format;
    if (byte < 0) return EDIT_WRONG_LETTER;
    if (crosses_note(&editor->document, from, to)) return EDIT_BLOCKED;
    format = typed_format(editor, from, to);
    if (format < 0) return EDIT_NO_ROOM;
    begin_replacement(&editor->document, &edit, from, to);
    edit.before.place = store_typed(editor, (uint8_t)byte);
    if (edit.before.place == NO_ROOM) return EDIT_NO_ROOM;
    edit.before.length = edit.inserted = 1;
    edit.before.letters = (uint16_t)format;
    return replace_with_notes(editor, cursor, &edit, TYPE_STEP, NULL);
}

int edit_enter(Editor *editor, uint32_t *cursor) { return edit_enter_over(editor, cursor, *cursor, *cursor); }

/* The letter format for a mark that Enter types: that of the paragraph's own mark, or if that is far away,
   which would mean reading a long way, the one the letters have here. */
unsigned mark_format(TextReader *reader, uint32_t place) {
    enum { FAR_AHEAD = 1000 };
    uint32_t scan = place;
    while (scan < place + FAR_AHEAD) {
        unsigned count, number;
        const uint8_t *bytes = text_run(reader, scan, &count);
        if (!bytes) return format_at(reader, scan);
        for (number = 0; number < count; ++number, ++scan)
            if (bytes[number] == LETTER_BREAK || (bytes[number] == LETTER_CR && text_byte(reader, scan + 1) == LETTER_LF)) return format_at(reader, scan);
            else if (bytes[number] == LETTER_CR) { ++scan; break; } /* The reader has moved. */
    }
    return format_at(reader, place);
}

/* Gives an empty paragraph that Enter just made the looks to go on with, as part of the same step. */
static int format_empty_paragraph(Editor *editor, uint32_t cursor, unsigned format) {
    Document *document = &editor->document;
    TextReader reader;
    Replacement edit;
    FormatChange change;
    uint32_t to = cursor;
    reader_begin(&reader, document, cursor);
    if (cursor < document->length) {
        if (text_byte(&reader, cursor) != LETTER_CR || text_byte(&reader, cursor + 1) != LETTER_LF) return EDIT_NOTHING;
        to += 2;
    }
    if (format_at(&reader, cursor) == format) return EDIT_NOTHING;
    begin_replacement(document, &edit, cursor, to);
    if (to == cursor) edit.mark_format = (uint16_t)format;
    memset(&change, 0, sizeof change);
    change.kind = CHANGE_REFERENCE;
    change.values[0] = (int)format;
    edit.behaviour = SAME_TEXT;
    edit.inserted = to - cursor;
    if (!store_changed_pieces(document, cursor, to, LETTER_FORMATS, &change, 1, &edit.pieces, NULL)) return EDIT_NO_ROOM;
    return apply(editor, &edit, cursor, cursor, SINGLE_STEP, 1);
}

int edit_enter_over(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    TextReader reader;
    Replacement edit;
    int format, result;
    if (crosses_note(&editor->document, from, to)) return EDIT_BLOCKED;
    format = typed_format(editor, from, to);
    if (format < 0) return EDIT_NO_ROOM;
    reader_begin(&reader, &editor->document, to);
    begin_replacement(&editor->document, &edit, from, to);
    /* Both halves get the mark that the paragraph had; of several erased ones, that of the last. */
    if (!make_mark(&edit.before, mark_format(&reader, to), format_of_paragraph(&reader, to))) return EDIT_NO_ROOM;
    edit.inserted = edit.before.length;
    edit.is_split = 1;
    result = replace_with_notes(editor, cursor, &edit, SINGLE_STEP, NULL);
    if (result != EDIT_DONE) return result;
    format_empty_paragraph(editor, *cursor, (unsigned)format); /* If there is no room for that, the text is still right. */
    editor->typing_format = format; /* What is typed next goes on in the same looks. */
    return EDIT_DONE;
}

/* Takes a stretch of text away. */
static int remove_text(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, unsigned kind, int behaviour) {
    Replacement edit;
    begin_replacement(&editor->document, &edit, from, to);
    edit.behaviour = (uint8_t)behaviour;
    return replace_with_notes(editor, cursor, &edit, kind, NULL);
}

int edit_erase(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    return from == to ? EDIT_NOTHING : remove_text(editor, cursor, from, to, SINGLE_STEP, IN_TEXT);
}

int edit_backspace(Editor *editor, uint32_t *cursor) {
    if (!view_settings.hidden_text) {
        uint32_t from, until;
        if (!hidden_erase_range(&editor->document, *cursor, 1, &from, &until)) return EDIT_NOTHING;
        return remove_text(editor, cursor, from, until, SINGLE_STEP, until - from == 2 ? JOINING : IN_TEXT);
    }
    const uint32_t place = *cursor;
    TextReader reader;
    int is_break;
    if (!place) return EDIT_NOTHING;
    reader_begin(&reader, &editor->document, place);
    if (!starts_paragraph(&reader, place)) return remove_text(editor, cursor, place - 1, place, BACK_STEP, IN_TEXT);
    is_break = text_byte(&reader, place - 1) == LETTER_BREAK;
    return remove_text(editor, cursor, place - (is_break ? 1 : 2), place, SINGLE_STEP, is_break ? IN_TEXT : JOINING);
}

int edit_delete(Editor *editor, uint32_t *cursor) {
    if (!view_settings.hidden_text) {
        uint32_t from, until;
        if (!hidden_erase_range(&editor->document, *cursor, 0, &from, &until)) return EDIT_NOTHING;
        return remove_text(editor, cursor, from, until, SINGLE_STEP, until - from == 2 ? JOINING : IN_TEXT);
    }
    const uint32_t place = *cursor;
    TextReader reader;
    if (place >= editor->document.length) return EDIT_NOTHING;
    reader_begin(&reader, &editor->document, place);
    if (text_byte(&reader, place) == LETTER_BREAK) return remove_text(editor, cursor, place, place + 1, SINGLE_STEP, IN_TEXT);
    if (text_byte(&reader, place) == LETTER_CR && text_byte(&reader, place + 1) == LETTER_LF)
        return remove_text(editor, cursor, place, place + 2, SINGLE_STEP, JOINING);
    return remove_text(editor, cursor, place, place + 1, DELETE_STEP, IN_TEXT);
}

/* ---- Cutting, copying and pasting ---- */

/* Lets go of the files that a clipping keeps open. */
void release_clipping(Clipping *old) {
    int file;
    for (file = 1; file < MOST_FILES; ++file) if (old->files >> file & 1) store_release_file(file);
    memset(old, 0, sizeof *old);
}

void clipping_free(void) { release_clipping(&clipping); }

int edit_can_paste(void) { return clipping.is_full; }

/* 1 if a link goes along when the stretch around it is copied. */
static int is_copied(const Link *link, uint32_t from, uint32_t to, int is_note) {
    if (link->place < from || link->place > to) return 0;
    if (link->kind <= BOOKMARK_END) return 1;
    if (link->kind == SECTION_END) return link->place > from;
    if (link->kind == NOTE_TEXT) return is_note;
    return link->place < to;
}

/* Stores the links of a copied stretch, their places counted from its start. */
static int copy_links(const Document *document, uint32_t from, uint32_t to, int is_note, StoredList *list) {
    const size_t first = first_link_from(document, from), most = first_link_from(document, to + 1) - first;
    Link *links = memory_resize(NULL, (most + 1) * sizeof *links);
    size_t number, count = 0;
    int done;
    if (!links) return 0;
    for (number = first; number < first + most; ++number) {
        if (!is_copied(document->links + number, from, to, is_note)) continue;
        links[count] = document->links[number];
        links[count++].place -= from;
    }
    done = store_links(links, count, list);
    memory_free(links);
    return done;
}

/* Copies the texts of footnotes, but for the last one's mark, whose formats are noted instead. */
static int copy_notes(const Document *document, const NoteRange *notes, Clipping *copy) {
    uint32_t end = notes->behind;
    TextReader reader;
    copy->note_paragraph_format = document->last_paragraph_format;
    copy->note_mark_format = document->last_mark_format;
    if (!notes->is_last) {
        reader_begin(&reader, document, end - 1);
        copy->note_paragraph_format = (uint16_t)paragraph_format_at(&reader, end - 1, NULL);
        if (text_byte(&reader, end - 1) != LETTER_BREAK) end -= 2;
        copy->note_mark_format = (uint16_t)letter_format_at(&reader, end < notes->behind ? end : end - 1, NULL);
    }
    copy->note_length = end - notes->start;
    return store_pieces(document, notes->start, end, &copy->note_pieces, &copy->files) &&
        copy_links(document, notes->start, end, 1, &copy->note_links);
}

/* Copies a stretch of text into a clipping of its own, and keeps the files open that it comes from. */
int make_clipping(const Editor *editor, uint32_t from, uint32_t to, Clipping *result) {
    const Document *document = &editor->document;
    Clipping copy;
    NoteRange notes;
    int file;
    if (from == to) return EDIT_NOTHING;
    if (crosses_note(document, from, to)) return EDIT_BLOCKED;
    find_notes(document, from, to, &notes);
    if (notes.count && notes.start < to) return EDIT_BLOCKED;
    memset(&copy, 0, sizeof copy);
    copy.length = to - from;
    copy.code_page = document->code_page;
    copy.is_full = 1;
    if (!store_pieces(document, from, to, &copy.pieces, &copy.files) ||
        !copy_links(document, from, to, 0, &copy.links) || (notes.count && !copy_notes(document, &notes, &copy))) return EDIT_NO_ROOM;
    copy.files &= (uint16_t)~1u; /* The scratch file is always open. */
    for (file = 1; file < MOST_FILES; ++file) if (copy.files >> file & 1) store_use_file(file);
    *result = copy;
    return EDIT_DONE;
}

int edit_copy(const Editor *editor, uint32_t from, uint32_t to) {
    Clipping copy;
    const int result = make_clipping(editor, from, to, &copy);
    if (result != EDIT_DONE) return result;
    release_clipping(&clipping);
    clipping = copy;
    return EDIT_DONE;
}

int edit_cut(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    const int result = edit_copy(editor, from, to);
    return result == EDIT_DONE ? edit_erase(editor, cursor, from, to) : result;
}

/* Code page 0 in a file means 437. */
static int same_code_page(int first, int second) { return (first ? first : 437) == (second ? second : 437); }

/* Adds text to a document's end in another code page. Stretches of plain letters stay in their files. */
static int translate_stretch(Document *to, TextReader *reader, uint32_t place, size_t *length, int code_page) {
    uint8_t bytes[64];
    uint32_t letters_until, paragraphs_until;
    size_t count = text_copy(reader, place, bytes, sizeof bytes), number;
    Piece piece;
    memset(&piece, 0, sizeof piece);
    piece.source = SCRATCH;
    piece.letters = (uint16_t)letter_format_at(reader, place, &letters_until);
    piece.paragraphs = (uint16_t)paragraph_format_at(reader, place, &paragraphs_until);
    if (count > letters_until - place) count = (size_t)(letters_until - place);
    if (count > paragraphs_until - place) count = (size_t)(paragraphs_until - place);
    if (!count) return EDIT_NO_ROOM;
    for (number = 0; number < count; ++number) {
        int byte;
        if (bytes[number] < FIRST_REAL_LETTER) continue;
        byte = byte_from_letter(letter_from_byte(bytes[number], reader->document->code_page), code_page);
        if (byte < 0) return EDIT_WRONG_LETTER;
        bytes[number] = (uint8_t)byte;
    }
    piece.place = store_add(bytes, count);
    piece.length = (uint32_t)count;
    *length = count;
    return piece.place != NO_ROOM && pieces_replace(to, to->length, to->length, &piece, 1) ? EDIT_DONE : EDIT_NO_ROOM;
}

/* Makes a list of pieces with the same text in another code page. */
static int translate_list(StoredList *list, int from_page, int to_page) {
    Document source, result;
    PieceSource pieces;
    TextReader reader;
    uint32_t place = 0;
    size_t length = 0;
    int outcome = EDIT_DONE;
    if (!list->count) return EDIT_DONE;
    document_begin(&source);
    document_begin(&result);
    source.code_page = from_page;
    memset(&pieces, 0, sizeof pieces);
    pieces.list = *list;
    if (!pieces_put(&source, 0, 0, &pieces)) outcome = EDIT_NO_ROOM;
    reader_begin(&reader, &source, 0);
    for (; outcome == EDIT_DONE && place < source.length; place += (uint32_t)length)
        outcome = translate_stretch(&result, &reader, place, &length, to_page);
    if (outcome == EDIT_DONE && !store_pieces(&result, 0, result.length, list, NULL)) outcome = EDIT_NO_ROOM;
    document_free(&source);
    document_free(&result);
    return outcome;
}

int edit_paste(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to) {
    return paste_clipping(editor, cursor, from, to, &clipping, NULL);
}

/* Puts a clipping in the place of a stretch, with one more piece behind it unless `after` is NULL. */
int paste_clipping(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const Clipping *source, const Piece *after) {
    Document *document = &editor->document;
    Clipping pasted = *source;
    Replacement edit;
    int result = EDIT_DONE;
    if (!pasted.is_full) return EDIT_NOTHING;
    if (crosses_note(document, from, to) || (pasted.note_links.count && note_place(document, 0) <= from)) return EDIT_BLOCKED;
    if (!same_code_page(pasted.code_page, document->code_page)) {
        result = translate_list(&pasted.pieces, pasted.code_page, document->code_page);
        if (result == EDIT_DONE) result = translate_list(&pasted.note_pieces, pasted.code_page, document->code_page);
        if (result != EDIT_DONE) return result;
    }
    begin_replacement(document, &edit, from, to);
    edit.pieces = pasted.pieces;
    edit.links = pasted.links;
    edit.inserted = pasted.length;
    if (after) {
        edit.after = *after;
        edit.inserted += after->length;
    }
    return replace_with_notes(editor, cursor, &edit, SINGLE_STEP, &pasted);
}

void edit_select_all(const Editor *editor, uint32_t cursor, uint32_t *from, uint32_t *to) {
    const Document *document = &editor->document;
    TextReader reader;
    size_t number;
    *from = 0;
    *to = document->length;
    for (number = 0; number < document->link_count; ++number) {
        if (document->links[number].kind != NOTE_TEXT) continue;
        if (document->links[number].place <= cursor) *from = document->links[number].place;
        else {
            /* Stops before the mark or break that ends the text. */
            *to = document->links[number].place;
            reader_begin(&reader, document, *to);
            *to -= text_byte(&reader, *to - 1) == LETTER_BREAK ? 1 : 2;
            return;
        }
    }
}

/* ---- Formatting ---- */

/* Finds out what a change would do to one format: EDIT_DONE, EDIT_NOTHING, or a failure. A style sheet has no say in
   what is a header. */
static int try_change(int table, unsigned format, unsigned change, int kind) {
    size_t length;
    const uint8_t *bytes;
    int number, problem;
    number = format_changed(table, format, change, &problem);
    if (number >= 0) bytes = format_bytes(table, (unsigned)number, &length);
    /* Of a paragraph whose style isn't known, nobody knows what else that style says. */
    if (table == PARAGRAPH_FORMATS && number >= 0 && kind != CHANGE_HEADER && kind != CHANGE_REFERENCE && properties_use_style(bytes, length)) return EDIT_STYLED;
    return problem ? problem : number < 0 ? EDIT_NO_ROOM : (unsigned)number == format ? EDIT_NOTHING : EDIT_DONE;
}

/* What was worked out for some formats, each with the letters its paragraph's style gives. A long text has the same few again and
   again, and one takes a slow PC over a millisecond. */
enum { MOST_TRIED = 32 };
typedef struct { unsigned format, letters, result; int is_used; } TriedFormat;

/* The entry for a format. If it isn't filled yet, it has another one's or none, and `*known` is 0. */
static TriedFormat *find_tried(TriedFormat *tried, unsigned format, unsigned letters, int *known) {
    TriedFormat *entry = &tried[(format + letters * 5) % MOST_TRIED];
    *known = entry->is_used && entry->format == format && entry->letters == letters;
    return entry;
}

/* Fills an entry. */
static void note_tried(TriedFormat *entry, unsigned format, unsigned letters, unsigned result) {
    entry->format = format;
    entry->letters = letters;
    entry->result = result;
    entry->is_used = 1;
}

/* The same for all paragraphs of a stretch, which it must hold whole: EDIT_DONE if any changes. Only their marks count, as what is
   stored for their letters means nothing. `change` is the number of all changes together. */
static int try_paragraphs(const Document *document, uint32_t from, uint32_t to, unsigned change, int kind) {
    TextReader reader;
    TriedFormat tried[MOST_TRIED], *entry;
    uint32_t place, until;
    int outcome = EDIT_NOTHING, known;
    memset(tried, 0, sizeof tried);
    reader_begin(&reader, document, from);
    for (place = from; place < to; place = until) {
        const unsigned format = format_of_paragraphs(&reader, place, &until);
        int result;
        entry = find_tried(tried, format, 0, &known);
        if (known) continue;
        note_tried(entry, format, 0, 0);
        result = try_change(PARAGRAPH_FORMATS, format, change, kind);
        if (result < 0) return result;
        if (result == EDIT_DONE) outcome = EDIT_DONE;
    }
    return outcome;
}

/* A change of letters while it goes through the text. All of it happens on one way: a long text has hundreds of formats and paragraphs,
   and going through them takes far longer than the change itself. */
typedef struct {
    const Document *document;
    const FormatChange *change;
    BlockWriter *blocks;    /* Where the changed pieces go. NULL while it only looks for something to change. */
    uint32_t from, to, place; /* The last is where the next piece stands. */
    unsigned sheet;         /* Whose styles are written out before the change, or 0. */
    TextReader paragraphs;
    StoredRuns letter_runs, paragraph_runs; /* Of a piece that comes from a file. */
    TriedFormat tried[MOST_TRIED], scratch[MOST_TRIED], stored[MOST_TRIED]; /* The formats; and what the numbers in pieces became, of formats and of changes. */
    unsigned letters;       /* What the paragraph's style gives where `number` was worked out. */
    int number;             /* Of the change, styles included. -1 before the first. */
    int outcome;            /* What it came to so far, as an EDIT_ value. */
} LetterChange;

/* Changes a piece in which all paragraphs' styles give the same letters. Each of its formats is tried, which also makes sure that
   there is memory for what it becomes. Returns 0 if that fails, or if it only looked and found something to change. */
static int change_part(LetterChange *work, const Piece *piece, unsigned letters) {
    const uint32_t end = work->place + piece->length;
    Piece changed = *piece;
    TriedFormat *entry;
    uint32_t place, until;
    int known;
    for (place = work->place; place < end; place = until) {
        unsigned format = piece->letters;
        int result;
        until = end;
        if (piece->source != SCRATCH) {
            const uint32_t stored = piece->place + (place - work->place);
            while (work->letter_runs.until <= stored) runs_next(&work->letter_runs);
            if (work->letter_runs.until - stored < end - place) until = place + (work->letter_runs.until - stored);
            result = format_changed(LETTER_FORMATS, work->letter_runs.format, piece->letters, NULL);
            format = result < 0 ? 0 : (unsigned)result;
        }
        entry = find_tried(work->tried, format, letters, &known);
        if (known) continue;
        note_tried(entry, format, letters, 0);
        if (work->number < 0 || work->letters != letters) work->number = add_changes(LETTER_FORMATS, work->sheet, letters, 0, work->change, 1);
        work->letters = letters;
        result = work->number < 0 ? EDIT_NO_ROOM : try_change(LETTER_FORMATS, format, (unsigned)work->number, work->change->kind);
        if (result < 0) { work->outcome = result; return 0; }
        if (result == EDIT_DONE) work->outcome = EDIT_DONE;
        if (!work->blocks && result == EDIT_DONE) return 0;
    }
    work->place = end;
    if (!work->blocks) return 1;
    entry = find_tried(piece->source == SCRATCH ? work->scratch : work->stored, piece->letters, letters, &known);
    if (known) changed.letters = (uint16_t)entry->result;
    else {
        if (!change_piece(&changed, LETTER_FORMATS, work->sheet, letters, work->change, 1)) { work->outcome = EDIT_NO_ROOM; return 0; }
        note_tried(entry, piece->letters, letters, changed.letters);
    }
    if (!pieces_add(work->blocks, &changed)) { work->outcome = EDIT_NO_ROOM; return 0; }
    return 1;
}

/* The letters that the style of a paragraph in a piece gives, and up to where at least that stays so. `start` is where the piece stands. */
static unsigned style_letters(LetterChange *work, const Piece *piece, uint32_t start, uint32_t place, uint32_t *next) {
    if (piece->source != SCRATCH) {
        StoredRuns *runs = &work->paragraph_runs;
        const uint32_t stored = piece->place + (place - start);
        while (runs->until <= stored) runs_next(runs);
        if (runs->until <= piece->place + piece->length) { /* In a Word file such a stretch ends with a paragraph, which then ends in this piece. */
            const int format = format_changed(PARAGRAPH_FORMATS, runs->format, piece->paragraphs, NULL);
            *next = start + (runs->until - piece->place);
            return letters_of_paragraph(work->sheet, format < 0 ? 0 : (unsigned)format);
        }
    }
    return letters_of_paragraph(work->sheet, format_of_paragraphs(&work->paragraphs, place, next));
}

/* Cuts a piece where the letters of the paragraphs' styles change, and changes the parts. */
static int change_letters_of_piece(void *context, const Piece *piece) {
    LetterChange *work = context;
    const uint32_t start = work->place, end = start + piece->length;
    Piece part = *piece;
    uint32_t until = start, next = until;
    unsigned letters, next_letters;
    if (piece->source != SCRATCH) {
        runs_begin(&work->letter_runs, (int)piece->source, LETTER_FORMATS, piece->place, 0xFFFFFFFFul);
        if (work->sheet) runs_begin(&work->paragraph_runs, (int)piece->source, PARAGRAPH_FORMATS, piece->place, piece->place + piece->length);
    }
    if (!work->sheet) return change_part(work, piece, 0);
    next_letters = style_letters(work, piece, start, until, &next);
    while (work->place < end) {
        letters = next_letters;
        do {
            until = next;
            if (until < end) next_letters = style_letters(work, piece, start, until, &next);
        } while (until < end && next_letters == letters);
        part.length = (until < end ? until : end) - work->place;
        if (!change_part(work, &part, letters)) return 0;
        part.place += part.length;
    }
    return 1;
}

/* Goes through the stretch. Without a writer it stops at the first thing to change. Returns 0 if that or something else ended it early. */
static int walk_letters(LetterChange *work, BlockWriter *writer) {
    work->blocks = writer;
    work->place = work->from;
    if (pieces_between(work->document, work->from, work->to, change_letters_of_piece, work)) return 1;
    if (work->outcome == EDIT_NOTHING || (writer && work->outcome > 0)) work->outcome = EDIT_NO_ROOM; /* The disk can't be read. */
    return 0;
}

/* Gives pieces_put() the changed pieces. */
static int change_letters(void *context, BlockWriter *writer) { return walk_letters(context, writer); }

/* Changes the formats of a stretch's letters. */
static int format_letters(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const FormatChange *change) {
    LetterChange work;
    Replacement edit;
    memset(&work, 0, sizeof work);
    work.document = &editor->document;
    work.change = change;
    work.from = from;
    work.to = to;
    work.sheet = change->kind == CHANGE_REFERENCE ? 0 : editor->document.shown_sheet;
    work.number = -1;
    reader_begin(&work.paragraphs, &editor->document, from);
    /* First a look whether there is anything to do, or that would leave an empty step and take room on disk. It mostly ends at once. */
    if (walk_letters(&work, NULL) || work.outcome != EDIT_DONE) return work.outcome;
    begin_replacement(&editor->document, &edit, from, to);
    edit.behaviour = SAME_TEXT;
    edit.inserted = to - from;
    edit.fill = change_letters;
    edit.context = &work;
    if (apply(editor, &edit, cursor, cursor, SINGLE_STEP, 0) == EDIT_DONE) return EDIT_DONE;
    return work.outcome == EDIT_DONE ? EDIT_NO_ROOM : work.outcome;
}

/* The format that letters at a place have after a change of theirs, or -1. */
int letters_changed(const Editor *editor, uint32_t place, unsigned format, const int *values) {
    const unsigned sheet = editor->document.shown_sheet;
    FormatChange wanted;
    TextReader reader;
    int change;
    wanted.kind = CHANGE_VALUES;
    memcpy(wanted.values, values, sizeof wanted.values);
    reader_begin(&reader, &editor->document, place);
    change = add_changes(LETTER_FORMATS, sheet, letters_around(&reader, sheet, place), 0, &wanted, 1);
    return change < 0 ? -1 : format_changed(LETTER_FORMATS, format, (unsigned)change, NULL);
}

int edit_format_letters(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values) {
    FormatChange wanted;
    int change, result;
    wanted.kind = CHANGE_VALUES;
    memcpy(wanted.values, values, sizeof wanted.values);
    if (from == to) {
        const unsigned format = neighbour_format(editor, from);
        TextReader reader;
        reader_begin(&reader, &editor->document, from);
        change = add_changes(LETTER_FORMATS, editor->document.shown_sheet, letters_around(&reader, editor->document.shown_sheet, from), 0, &wanted, 1);
        if (change < 0) return EDIT_NO_ROOM;
        result = try_change(LETTER_FORMATS, format, (unsigned)change, CHANGE_VALUES);
        if (result < 0) return result;
        editor->typing_format = format_changed(LETTER_FORMATS, format, (unsigned)change, NULL);
        editor->step_open = 0;
        return EDIT_DONE;
    }
    return format_letters(editor, cursor, from, to, &wanted);
}

int edit_change_paragraphs(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const FormatChange *changes, int count) {
    const Document *document = &editor->document;
    const int kind = count ? changes->kind : (int)CHANGE_VALUES;
    TextReader reader;
    Replacement edit;
    int change, result, last_result = EDIT_NOTHING, includes_last;
    if (!count) return EDIT_NOTHING;
    change = add_changes(PARAGRAPH_FORMATS, kind == CHANGE_REFERENCE ? 0 : document->shown_sheet, 0, 0, changes, count);
    if (change < 0) return EDIT_NO_ROOM;
    reader_begin(&reader, document, from);
    from = paragraph_start(&reader, from);
    includes_last = paragraph_next(&reader, to) == document->length && !(document->length > to && starts_paragraph(&reader, document->length));
    to = paragraph_next(&reader, to);
    begin_replacement(document, &edit, from, to);
    result = try_paragraphs(document, from, to, (unsigned)change, kind);
    if (includes_last) last_result = try_change(PARAGRAPH_FORMATS, document->last_paragraph_format, (unsigned)change, kind);
    if (result < 0) return result;
    if (last_result < 0) return last_result;
    if (result == EDIT_NOTHING && last_result == EDIT_NOTHING) return EDIT_NOTHING;
    if (includes_last) {
        const int format = format_changed(PARAGRAPH_FORMATS, document->last_paragraph_format, (unsigned)change, NULL);
        /* Word can't keep a layout for the very last paragraph, which has no mark in the file. Word 5.5 then
           puts a plain empty paragraph after it, and so does this, but not behind footnotes. */
        if (document_has_notes(document)) edit.paragraph_format = (uint16_t)format;
        else {
            if (!make_mark(&edit.after, document->last_mark_format, (unsigned)format)) return EDIT_NO_ROOM;
            edit.paragraph_format = 0;
            edit.mark_format = 0;
        }
    }
    edit.behaviour = SAME_TEXT;
    edit.inserted = to - from + edit.after.length;
    if (!store_changed_pieces(document, from, to, PARAGRAPH_FORMATS, changes, count, &edit.pieces, NULL)) return EDIT_NO_ROOM;
    return apply(editor, &edit, cursor, cursor, SINGLE_STEP, 0);
}

int edit_format_paragraphs(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values) {
    FormatChange change;
    int property;
    change.kind = CHANGE_VALUES;
    for (property = 0; property < MOST_PROPERTIES; ++property) change.values[property] = property < PARAGRAPH_PROPERTIES ? values[property] : MIXED;
    return edit_change_paragraphs(editor, cursor, from, to, &change, 1);
}

/* Goes on to the next paragraph of a stretch. Returns 0 after its last one. */
static int next_paragraph(TextReader *reader, uint32_t *place, uint32_t to) {
    const uint32_t next = paragraph_next(reader, *place);
    if (next > to || next <= *place || (next == reader->document->length && !starts_paragraph(reader, next))) return 0;
    *place = next;
    return 1;
}

/* Adds one format's values to those found so far; different ones become MIXED. */
static void gather_values(int table, unsigned format, int *values, int *found) {
    const int count = table == LETTER_FORMATS ? (int)LETTER_PROPERTIES : (int)PARAGRAPH_PROPERTIES;
    size_t length;
    const uint8_t *bytes = format_bytes(table, format, &length);
    int property;
    for (property = 0; property < count; ++property) {
        const int value = table == LETTER_FORMATS ? letter_property(bytes, length, property) : paragraph_property(bytes, length, property);
        if (!*found) values[property] = value;
        else if (values[property] != value) values[property] = MIXED;
    }
    *found = 1;
}

/* 1 if a stretch has anything but paragraph marks. */
static int has_letters(TextReader *reader, uint32_t from, uint32_t to) {
    while (from < to) {
        if (text_byte(reader, from) == LETTER_CR && text_byte(reader, from + 1) == LETTER_LF) from += 2;
        else if (text_byte(reader, from) == LETTER_LF && from && text_byte(reader, from - 1) == LETTER_CR) ++from;
        else return 1;
    }
    return 0;
}

/* Gathers the values of all letters of a stretch. With a property in `needed` it stops at the first letter without it. */
static void letter_values(const Editor *editor, uint32_t from, uint32_t to, int *values, int needed) {
    TextReader reader, bytes; /* Two, so that looking at letters doesn't disturb the formats. */
    const unsigned sheet = editor->document.shown_sheet;
    uint32_t place, until;
    unsigned format, gathered = 0;
    int found = 0;
    reader_begin(&reader, &editor->document, from);
    reader_begin(&bytes, &editor->document, from);
    for (place = from; place < to; place = until) {
        const unsigned paragraph = sheet ? format_of_paragraph(&reader, place) : 0;
        const unsigned format = shown_letters(sheet, letter_format_at(&reader, place, &until), paragraph);
        if (sheet && paragraph_next(&reader, place) < until) until = paragraph_next(&reader, place);
        /* Paragraph marks can't be seen, so they count only where there is nothing else. */
        if (found && format == gathered) continue; /* It has nothing to add. */
        if (!has_letters(&bytes, place, until < to ? until : to)) continue;
        gather_values(LETTER_FORMATS, gathered = format, values, &found);
        if (needed != MIXED && values[needed] != 1) return;
    }
    if (found) return;
    format = from < to ? letter_format_at(&reader, from, NULL) : neighbour_format(editor, from);
    gather_values(LETTER_FORMATS, sheet ? shown_letters(sheet, format, format_of_paragraph(&reader, from)) : format, values, &found);
}

void edit_letter_values(const Editor *editor, uint32_t from, uint32_t to, int *values) { letter_values(editor, from, to, values, MIXED); }

int edit_letters_have(const Editor *editor, uint32_t from, uint32_t to, int property) {
    int values[MOST_PROPERTIES];
    letter_values(editor, from, to, values, property);
    return values[property] == 1;
}

void edit_paragraph_values(const Editor *editor, uint32_t from, uint32_t to, int *values) {
    TextReader reader;
    uint32_t place = from;
    int found = 0;
    reader_begin(&reader, &editor->document, from);
    do gather_values(PARAGRAPH_FORMATS, shown_paragraph(editor->document.shown_sheet, format_of_paragraph(&reader, place)), values, &found);
    while (next_paragraph(&reader, &place, to));
}

/* ---- Sections ---- */

/* The sections a stretch touches: some links that end one, and perhaps the last section, which has none. */
typedef struct { size_t first, behind; int has_final; } SectionRange;

/* The number of the first link behind a place that ends a section, or the number of links. */
size_t find_section_end(const Document *document, uint32_t place) {
    size_t number = first_link_from(document, place + 1);
    while (number < document->link_count && document->links[number].kind != SECTION_END) ++number;
    return number;
}

/* If nothing stands behind the last break and there is no format for it, that isn't a section of its own. Then this
   gives the number of that break's link, else the number of links. */
static size_t closing_section_end(const Document *document) {
    size_t number = document->link_count;
    if (document->final_section) return document->link_count;
    while (number) if (document->links[--number].kind == SECTION_END) return document->links[number].place == document->length ? number : document->link_count;
    return document->link_count;
}

/* The link that ends the section of a place, or the number of links if it is the last one. */
size_t section_of(const Document *document, uint32_t place) {
    const size_t number = find_section_end(document, place);
    return number < document->link_count ? number : closing_section_end(document);
}

/* Finds the sections that a stretch of text touches. */
static void find_sections(const Document *document, uint32_t from, uint32_t to, SectionRange *range) {
    size_t number = range->first = section_of(document, from);
    range->has_final = 0;
    while (number < document->link_count && document->links[number].place - 1 < to) {
        const size_t next = section_of(document, document->links[number].place);
        if (next == number) break;
        number = next;
    }
    range->has_final = number == document->link_count;
    range->behind = range->has_final ? number : number + 1;
}

/* All settings of the section that a link ends, or of the last one. */
void read_section(const Document *document, size_t link, uint8_t *section) {
    enum { AT_LEFT = 12, AT_WIDTH = 14, INCH = 1440, TEXT_WIDTH = 9360 };
    unsigned format = 0;
    size_t length, number;
    const uint8_t *bytes;
    if (link < document->link_count) format = document->links[link].value;
    else if (document->final_section) format = document->final_section - 1u;
    bytes = format_bytes(SECTION_FORMATS, shown_section(document->shown_sheet, format), &length);
    section_expand(section, bytes, length);
    if (link < document->link_count || document->final_section || !document->text_form || document->text_form & TEXT_FROM_WORD) return;
    for (number = 0; number < document->link_count; ++number) if (document->links[number].kind == SECTION_END) return;
    /* A text without sections has the page it is shown with: margins of an inch. */
    section[AT_LEFT] = INCH & 255;
    section[AT_LEFT + 1] = INCH >> 8;
    section[AT_WIDTH] = TEXT_WIDTH & 255;
    section[AT_WIDTH + 1] = TEXT_WIDTH >> 8;
}

/* Goes through the sections of a range: from the link `*link` to the next. Returns 0 at the end. */
static int next_section(const Document *document, const SectionRange *range, size_t *link) {
    while (*link < document->link_count) {
        ++*link;
        if (*link >= range->behind && *link < document->link_count) return 0;
        if (*link == document->link_count) return range->has_final;
        if (document->links[*link].kind == SECTION_END) return 1;
    }
    return 0;
}

void edit_section_values(const Editor *editor, uint32_t from, uint32_t to, int group, int32_t *values) {
    const Document *document = &editor->document;
    const int count = section_value_count(group);
    uint8_t section[SECTION_SIZE];
    SectionRange range;
    size_t link;
    int value, found = 0;
    find_sections(document, from, to, &range);
    link = range.first;
    do {
        read_section(document, link, section);
        for (value = 0; value < count; ++value) {
            const int32_t setting = section_setting(section, group, value);
            if (!found) values[value] = setting;
            else if (values[value] != setting) values[value] = SECTION_MIXED;
        }
        found = 1;
    } while (next_section(document, &range, &link));
}

/* A change of section formats that is being prepared: links to put in the place of some of the document's. */
typedef struct { SectionRange range; Link *links; uint16_t final_section; int is_different; } SectionEdit;

/* Copies the links of a range. Returns 0 without memory. */
static int begin_sections(const Document *document, SectionEdit *edit) {
    const size_t count = edit->range.behind - edit->range.first;
    edit->links = memory_resize(NULL, (count + 1) * sizeof *edit->links);
    if (!edit->links) return 0;
    if (count) memcpy(edit->links, document->links + edit->range.first, count * sizeof *edit->links);
    edit->final_section = document->final_section;
    edit->is_different = 0;
    return 1;
}

/* Sets one section's new bytes. Returns 0 without memory. */
static int put_section(const Document *document, SectionEdit *edit, size_t link, const uint8_t *section) {
    uint8_t old[SECTION_SIZE];
    int number;
    read_section(document, link, old);
    if (!memcmp(old, section, SECTION_SIZE)) return 1;
    number = format_number(SECTION_FORMATS, section, section_shorten(section));
    if (number < 0) return 0;
    if (link < document->link_count) edit->links[link - edit->range.first].value = (uint16_t)number;
    else edit->final_section = (uint16_t)(number + 1);
    edit->is_different = 1;
    return 1;
}

/* A step of the history that changes only links, or the last section's format. */
int change_links(Editor *editor, uint32_t cursor, const LinkChange *wanted, unsigned kind, int with_previous) {
    Document *document = &editor->document;
    Change change;
    memset(&change, 0, sizeof change);
    change.from = wanted->from;
    change.first_link = (uint32_t)wanted->first;
    change.cursor_before = change.cursor_after = cursor;
    change.kind = (uint8_t)kind;
    change.with_previous = (uint8_t)with_previous;
    change.old_side.paragraph_format = change.new_side.paragraph_format = document->last_paragraph_format;
    change.old_side.mark_format = change.new_side.mark_format = document->last_mark_format;
    change.old_side.final_section = document->final_section;
    change.new_side.final_section = wanted->final_section;
    change.new_side.links.count = (uint32_t)wanted->added;
    if (!reserve_record(editor) || !store_links(document->links + wanted->first, wanted->removed, &change.old_side.links) ||
        !room_for_links(document, wanted->added)) return EDIT_NO_ROOM;
    put_links(document, wanted->first, wanted->removed, wanted->links, wanted->added, 0);
    document->final_section = wanted->final_section;
    note_change(editor, change.from, kind == SECTION_STEP ? document->length : change.from);
    editor->step_open = 0;
    record_change(editor, &change);
    editor->redo = NO_CHANGE;
    editor->typing_format = -1;
    return EDIT_DONE;
}

/* Puts the prepared sections into the document as a step of the history. */
static int apply_sections(Editor *editor, uint32_t cursor, const SectionEdit *edit, int with_previous) {
    const Document *document = &editor->document;
    size_t before = edit->range.first;
    LinkChange wanted;
    while (before && document->links[before - 1].kind != SECTION_END) --before;
    wanted.from = before ? document->links[before - 1].place : 0;
    wanted.first = edit->range.first;
    wanted.removed = wanted.added = edit->range.behind - edit->range.first;
    wanted.links = edit->links;
    wanted.final_section = edit->final_section;
    return change_links(editor, cursor, &wanted, SECTION_STEP, with_previous);
}

int edit_format_sections(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int group, const int32_t *values) {
    const Document *document = &editor->document;
    uint8_t section[SECTION_SIZE];
    SectionEdit edit;
    size_t link;
    int result = EDIT_DONE;
    find_sections(document, from, to, &edit.range);
    if (!begin_sections(document, &edit)) return EDIT_NO_ROOM;
    link = edit.range.first;
    do {
        read_section(document, link, section);
        result = section_change(section, group, values);
        if (result > 0 && !put_section(document, &edit, link, section)) result = EDIT_NO_ROOM;
    } while (result > 0 && next_section(document, &edit.range, &link));
    if (result > 0) result = edit.is_different ? apply_sections(editor, cursor, &edit, 0) : EDIT_NOTHING;
    memory_free(edit.links);
    return result;
}

/* ---- Styles ---- */

/* 1 if a stretch has a letter that stands for a value, such as a date. Then its format says more than how it looks. */
static int has_fields(const Document *document, uint32_t from, uint32_t to) {
    TextReader reader;
    uint32_t place, until;
    reader_begin(&reader, document, from);
    for (place = from; place < to; place = until) {
        size_t length;
        const uint8_t *bytes = format_bytes(LETTER_FORMATS, letter_format_at(&reader, place, &until), &length);
        if (length > SPECIAL_MARK_BYTE && (bytes[SPECIAL_MARK_BYTE] & SPECIAL_MARK)) return 1;
    }
    return 0;
}

/* Gives sections a style. Behind the reference stand the usual settings, as in the files Word writes. */
static int apply_section_style(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int code) {
    const Document *document = &editor->document;
    uint8_t section[SECTION_SIZE];
    SectionEdit edit;
    size_t link;
    int number, result;
    section_expand(section, NULL, 0);
    section[0] = (uint8_t)(code * 2 + 1);
    number = format_number(SECTION_FORMATS, section, section_shorten(section));
    find_sections(document, from, to, &edit.range);
    if (number < 0 || !begin_sections(document, &edit)) return EDIT_NO_ROOM;
    link = edit.range.first;
    do {
        if (link < document->link_count) edit.links[link - edit.range.first].value = (uint16_t)number;
        else edit.final_section = (uint16_t)(number + 1);
    } while (next_section(document, &edit.range, &link));
    result = apply_sections(editor, cursor, &edit, 0);
    memory_free(edit.links);
    return result;
}

int edit_apply_style(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int code) {
    const int kind = style_kind(code), table = kind == STYLE_OF_LETTERS ? LETTER_FORMATS : PARAGRAPH_FORMATS;
    uint8_t reference[4] = {0, 0, NORMAL_STYLE, 0};
    size_t length = 1;
    FormatChange change;
    int number;
    if (!style_find(styles_sheet(editor->document.shown_sheet), code)) return EDIT_NOTHING;
    if (kind == STYLE_OF_SECTIONS) return apply_section_style(editor, cursor, from, to, code);
    if (kind == STYLE_OF_LETTERS && has_fields(&editor->document, from, to)) return EDIT_FIELDS;
    reference[0] = (uint8_t)(code * 2 + 1);
    if (code >= FIRST_HEADING_STYLE && code <= LAST_HEADING_STYLE) { /* These say their outline level too, as in Word's files. */
        reference[3] = (uint8_t)(code - FIRST_HEADING_STYLE + 1);
        length = sizeof reference;
    }
    number = format_number(table, reference, length);
    if (number < 0) return EDIT_NO_ROOM;
    memset(&change, 0, sizeof change);
    change.kind = CHANGE_REFERENCE;
    change.values[0] = number;
    if (kind == STYLE_OF_PARAGRAPHS) return edit_change_paragraphs(editor, cursor, from, to, &change, 1);
    if (from == to) {
        editor->typing_format = number;
        editor->step_open = 0;
        return EDIT_DONE;
    }
    return format_letters(editor, cursor, from, to, &change);
}

int edit_attach(Editor *editor, uint32_t cursor, const Attachment *attachment) {
    const Attachment old = edit_attachment(editor);
    Change change;
    memset(&change, 0, sizeof change);
    change.kind = STYLE_STEP;
    change.cursor_before = change.cursor_after = cursor;
    change.has_new_lists = strcmp(old.name, attachment->name) != 0; /* Then the document's own file changes too. */
    if (!reserve_record(editor)) return EDIT_NO_ROOM;
    change.old_side.pieces.place = store_add(&old, sizeof old);
    change.new_side.pieces.place = store_add(attachment, sizeof *attachment);
    if (change.old_side.pieces.place == NO_ROOM || change.new_side.pieces.place == NO_ROOM) return EDIT_NO_ROOM;
    edit_set_attachment(editor, attachment);
    editor->step_open = 0;
    record_change(editor, &change);
    editor->redo = NO_CHANGE;
    editor->typing_format = -1;
    return EDIT_DONE;
}

int edit_last_attached(const Editor *editor) {
    Attachment before;
    return editor->done != NO_CHANGE && editor->redo == NO_CHANGE && editor->current.kind == STYLE_STEP &&
           store_read(SCRATCH, editor->current.old_side.pieces.place, &before, sizeof before) && !before.sheet;
}

void edit_section_at(const Editor *editor, uint32_t place, uint8_t *section) {
    read_section(&editor->document, section_of(&editor->document, place), section);
}

unsigned edit_cursor_format(const Editor *editor, uint32_t place) { return neighbour_format(editor, place); }

/* Lets `visit` correct both attachments of a step that has them. */
static void visit_step(const Change *change, void (*visit)(void *context, Attachment *attachment), void *context) {
    uint32_t places[2];
    Attachment attachment;
    int side;
    if (change->kind != STYLE_STEP) return;
    places[0] = change->old_side.pieces.place;
    places[1] = change->new_side.pieces.place;
    for (side = 0; side < 2; ++side) {
        if (!store_read(SCRATCH, places[side], &attachment, sizeof attachment)) continue;
        visit(context, &attachment);
        store_write(places[side], &attachment, sizeof attachment);
    }
}

void edit_visit_attachments(Editor *editor, void (*change)(void *context, Attachment *attachment), void *context) {
    Change step = editor->current;
    uint32_t place;
    if (editor->done != NO_CHANGE)
        for (visit_step(&step, change, context); step.previous != NO_CHANGE && store_read(SCRATCH, step.previous, &step, sizeof step);)
            visit_step(&step, change, context);
    for (place = editor->redo; place != NO_CHANGE && store_read(SCRATCH, place, &step, sizeof step); place = step.next)
        visit_step(&step, change, context);
}

int edit_paragraph_style(const Editor *editor, uint32_t place) {
    TextReader reader;
    const uint8_t *bytes;
    size_t length;
    reader_begin(&reader, &editor->document, place);
    bytes = format_bytes(PARAGRAPH_FORMATS, format_of_paragraph(&reader, place), &length);
    return length ? bytes[0] >> 1 : NORMAL_STYLE;
}

/* ---- Tabs, borders, positions and headers ---- */

int edit_header_distance(const Editor *editor, uint32_t place, int is_footer) {
    uint8_t section[SECTION_SIZE];
    read_section(&editor->document, section_of(&editor->document, place), section);
    return (int)header_distance(section, is_footer);
}

void edit_extra_values(const Editor *editor, uint32_t from, uint32_t to, int kind, int *values) {
    const int count = kind == CHANGE_BORDERS ? (int)BORDER_VALUES : kind == CHANGE_POSITION ? (int)POSITION_VALUES : (int)HEADER_VALUES;
    TextReader reader;
    uint32_t place = from;
    int found = 0, value;
    reader_begin(&reader, &editor->document, from);
    do {
        size_t length;
        const uint8_t *bytes = format_bytes(PARAGRAPH_FORMATS, shown_paragraph(editor->document.shown_sheet, format_of_paragraph(&reader, place)), &length);
        for (value = 0; value < count; ++value) {
            int number;
            if (kind == CHANGE_HEADER && value == HEADER_DISTANCE) {
                const int type = paragraph_extra(bytes, length, kind, HEADER_KIND);
                number = type ? edit_header_distance(editor, place, type == 2) : MIXED;
            } else number = paragraph_extra(bytes, length, kind, value);
            if (!found) values[value] = number;
            else if (values[value] != number) values[value] = MIXED;
        }
        found = 1;
    } while (next_paragraph(&reader, &place, to));
}

/* Adds one paragraph's stops to those found so far, which are in order of place. Returns how many there are now. */
static int add_stops(TabStop *stops, int count, int most, const TabStop *own, int own_count, int is_first) {
    int number, other;
    for (number = 0; number < count; ++number) {
        for (other = 0; other < own_count && own[other].place != stops[number].place; ++other) {}
        if (other == own_count || own[other].kind != stops[number].kind) stops[number].kind = MIXED;
        if (other == own_count || own[other].leader != stops[number].leader) stops[number].leader = MIXED;
    }
    for (other = 0; other < own_count; ++other) {
        for (number = 0; number < count && stops[number].place < own[other].place; ++number) {}
        if ((number < count && stops[number].place == own[other].place) || count == most) continue;
        memmove(stops + number + 1, stops + number, (size_t)(count - number) * sizeof *stops);
        stops[number] = own[other];
        if (!is_first) stops[number].kind = stops[number].leader = MIXED;
        ++count;
    }
    return count;
}

int edit_tab_stops(const Editor *editor, uint32_t from, uint32_t to, const FormatChange *changes, int count, TabStop *stops, int most) {
    TabStop own[MOST_TAB_STOPS];
    TextReader reader;
    uint32_t place = from;
    unsigned tried = 0xFFFFu;
    int change = add_changes(PARAGRAPH_FORMATS, editor->document.shown_sheet, 0, 0, changes, count), number, found = 0;
    if (change < 0) return EDIT_NO_ROOM;
    reader_begin(&reader, &editor->document, from);
    do {
        const unsigned format = format_of_paragraph(&reader, place);
        const uint8_t *bytes;
        size_t length;
        int problem, own_count;
        if (format == tried) continue;
        number = format_changed(PARAGRAPH_FORMATS, format, (unsigned)change, &problem);
        if (number < 0) return EDIT_NO_ROOM;
        if (problem) return problem;
        bytes = format_bytes(PARAGRAPH_FORMATS, (unsigned)number, &length);
        own_count = tab_stops(bytes, length, own);
        if (own_count < 0) return own_count;
        found = add_stops(stops, found, most, own, own_count, tried == 0xFFFFu);
        tried = format;
    } while (next_paragraph(&reader, &place, to));
    return found;
}

/* Gives the sections of a stretch's headers and footers, as they will be after a change, a new distance. */
static int prepare_distances(const Document *document, uint32_t from, uint32_t to, unsigned change, int distance, SectionEdit *edit) {
    enum { AT_HEADER = 18, AT_FOOTER = 20 };
    uint8_t section[SECTION_SIZE];
    TextReader reader;
    uint32_t place = from;
    reader_begin(&reader, document, from);
    do {
        const size_t link = section_of(document, place);
        const int format = format_changed(PARAGRAPH_FORMATS, format_of_paragraph(&reader, place), change, NULL);
        const uint8_t *bytes;
        size_t length;
        int32_t height, stored = distance;
        int type;
        if (format < 0) return EDIT_NO_ROOM;
        bytes = format_bytes(PARAGRAPH_FORMATS, (unsigned)format, &length);
        type = paragraph_extra(bytes, length, CHANGE_HEADER, HEADER_KIND);
        if (!type) return PROBLEM_NOT_HEADER;
        /* What is prepared for this section already, or what it has. */
        if (link < document->link_count) bytes = format_bytes(SECTION_FORMATS, shown_section(document->shown_sheet, edit->links[link - edit->range.first].value), &length);
        else if (edit->final_section) bytes = format_bytes(SECTION_FORMATS, shown_section(document->shown_sheet, edit->final_section - 1u), &length);
        if (link < document->link_count || edit->final_section) section_expand(section, bytes, length);
        else read_section(document, link, section);
        if (section[0] & 1) return PROBLEM_SECTION_STYLED;
        height = section_setting(section, 1, PAGE_HEIGHT);
        if (distance < 0 || distance > height) return PROBLEM_HEADER_DISTANCE;
        if (type == 2) stored = height - distance;
        section[type == 2 ? AT_FOOTER : AT_HEADER] = (uint8_t)(stored & 255);
        section[(type == 2 ? AT_FOOTER : AT_HEADER) + 1] = (uint8_t)(stored >> 8);
        if (!put_section(document, edit, link, section)) return EDIT_NO_ROOM;
    } while (next_paragraph(&reader, &place, to));
    return EDIT_DONE;
}

int edit_header_footer(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values) {
    const Document *document = &editor->document;
    FormatChange wanted;
    SectionEdit edit;
    uint32_t undone;
    int change, result, value;
    /* The empty line behind the last break isn't in any section. */
    if (to == document->length && closing_section_end(document) < document->link_count) return PROBLEM_LAST_EMPTY;
    wanted.kind = CHANGE_HEADER;
    for (value = 0; value < MOST_PROPERTIES; ++value) wanted.values[value] = value < HEADER_VALUES && value != HEADER_DISTANCE ? values[value] : MIXED;
    if (values[HEADER_DISTANCE] == MIXED) return edit_change_paragraphs(editor, cursor, from, to, &wanted, 1);
    change = add_changes(PARAGRAPH_FORMATS, document->shown_sheet, 0, 0, &wanted, 1);
    if (change < 0) return EDIT_NO_ROOM;
    find_sections(document, from, to, &edit.range);
    if (!begin_sections(document, &edit)) return EDIT_NO_ROOM;
    result = prepare_distances(document, from, to, (unsigned)change, values[HEADER_DISTANCE], &edit);
    if (result > 0) {
        result = edit_change_paragraphs(editor, cursor, from, to, &wanted, 1);
        if (result >= 0 && edit.is_different) {
            const int is_part = result == EDIT_DONE;
            result = apply_sections(editor, cursor, &edit, is_part);
            if (result < 0 && is_part) { /* Never half a step. */
                edit_undo(editor, &undone);
                editor->redo = NO_CHANGE;
            }
        }
    }
    memory_free(edit.links);
    return result;
}

/* ---- Undo and redo ---- */

int edit_undo(Editor *editor, uint32_t *cursor) {
    int is_part = 0;
    edit_cursor_moved(editor);
    if (editor->done == NO_CHANGE) return EDIT_NOTHING;
    do {
        const uint32_t before = editor->current.cursor_before;
        const int was_part = is_part;
        is_part = editor->current.with_previous;
        if (!undo_change(editor)) {
            if (was_part) edit_redo(editor, cursor); /* Never half a step. */
            return EDIT_NO_ROOM;
        }
        *cursor = before;
    } while (is_part);
    return EDIT_DONE;
}

int edit_redo(Editor *editor, uint32_t *cursor) {
    Change change, next;
    int is_part = 0;
    edit_cursor_moved(editor);
    if (editor->redo == NO_CHANGE) return EDIT_NOTHING;
    do {
        if (!store_read(SCRATCH, editor->redo, &change, sizeof change) || !swap_sides(editor, &change, 0)) {
            if (is_part) edit_undo(editor, cursor);
            return EDIT_NO_ROOM;
        }
        is_part = 1;
        editor->done = editor->redo;
        editor->current = change;
        editor->redo = change.next;
        *cursor = change.cursor_after;
    } while (editor->redo != NO_CHANGE && store_read(SCRATCH, editor->redo, &next, sizeof next) && next.with_previous);
    return EDIT_DONE;
}

void edit_cursor_moved(Editor *editor) {
    editor->step_open = 0;
    editor->typing_format = -1;
}

int edit_unsaved(const Editor *editor) { return editor->saved_state != edit_state(editor); }

void edit_saved(Editor *editor) {
    editor->saved_state = edit_state(editor);
    editor->step_open = 0;
}
