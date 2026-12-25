#ifndef EP_EDIT_H
#define EP_EDIT_H
/* Typing and deleting, with undo and redo. All changes to an open document go through here. */
#include "document.h"
#include "format.h"

/* What happened. Below zero nothing was changed. */
enum {
    EDIT_DONE = 1,
    EDIT_NOTHING = 0,       /* Nothing to do here, such as Backspace at the very beginning. */
    EDIT_NO_MEMORY = -1,
    EDIT_WRONG_LETTER = -2, /* The document's code page hasn't got this letter. */
    EDIT_BLOCKED = -3,      /* It would mix a footnote with the main text or with another footnote. */
    EDIT_STYLED = -4        /* A style sheet decides these looks, and those can't be read yet. */
};

/* One replacement of paragraphs. `kept` holds what isn't in the document now: the old paragraphs
   while the change stands, the new ones after it is undone. */
typedef struct {
    Paragraph **kept;
    size_t first, kept_count, present_count; /* present_count paragraphs from `first` are in the document. */
    TextPlace cursor_before, cursor_after;
    uint8_t kind;       /* Typing, Backspace or Delete, which grow into one step; or a step of its own. */
    uint8_t with_previous; /* 1 if undone and redone together with the change before it. */
} Change;

/* What was last cut or copied: parts of paragraphs of this document, as blocks of their own. Every part
   but the last brings its paragraph's end along, and with it the layout. The texts of the footnotes whose
   numbers are among them come after the parts. */
typedef struct {
    Paragraph **blocks; /* First the parts, then the footnotes' paragraphs. */
    size_t part_count, note_count;
} Clipping;

typedef struct {
    Document document;
    Clipping clipping;
    Change *changes;       /* The first `done` stand; those after them can be redone. */
    size_t change_count, change_room, done;
    size_t kept_bytes;     /* What all kept paragraphs take. */
    size_t saved_at;       /* `done` when the document was last saved, or NEVER_SAVED. */
    int step_open;         /* 1 while the next letter may still join the last step. */
    int typing_format;     /* Letter format chosen for the next letter typed, or -1 for its neighbour's. */
} Editor;
#define NEVER_SAVED ((size_t)-1)
/* The oldest steps are forgotten above this, but never the newest one. */
#define UNDO_LIMIT ((size_t)128 * 1024)

/* Takes over a document that was just read or made; it is the editor's from now on. */
void editor_begin(Editor *editor, const Document *document);
void editor_free(Editor *editor);

/* Each moves `*cursor` to where it belongs afterwards. The cursor stands between letters, and never
   behind a LETTER_BREAK: the place there is the start of the next paragraph. */
int edit_letter(Editor *editor, TextPlace *cursor, uint32_t letter); /* An ordinary letter or LETTER_TAB. */
int edit_enter(Editor *editor, TextPlace *cursor);
int edit_backspace(Editor *editor, TextPlace *cursor);
int edit_delete(Editor *editor, TextPlace *cursor);
/* The same for a selection, from `from` up to `to` in reading order. Each is one undo step, but letters
   typed after edit_letter_over() still join its step. If both places are the same, they work as if there
   were no selection. */
int edit_letter_over(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to, uint32_t letter);
int edit_enter_over(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to);
int edit_erase(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to);
/* Copying changes nothing in the document. What was copied before stays if this one fails. */
int edit_copy(Editor *editor, TextPlace from, TextPlace to);
int edit_cut(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to);
/* Puts the clipping in the place of the selection. The cursor ends up behind it. */
int edit_paste(Editor *editor, TextPlace *cursor, TextPlace from, TextPlace to);
int edit_can_paste(const Editor *editor);
/* All of the text the cursor is in: the main text, or one footnote. */
void edit_select_all(const Editor *editor, TextPlace cursor, TextPlace *from, TextPlace *to);
int edit_undo(Editor *editor, TextPlace *cursor);
int edit_redo(Editor *editor, TextPlace *cursor);

/* Formatting. The places are in reading order; `values` has one entry for each property, MIXED for
   those to leave alone. The cursor isn't moved. Each call that changes something is one undo step. */
/* The letters from `from` up to `to`, with the paragraph marks between. If both are the same place, it
   is for the next letter typed there instead, and no undo step. */
int edit_format_letters(Editor *editor, TextPlace cursor, TextPlace from, TextPlace to, const int *values);
/* If the document's last paragraph is among them, a plain empty one is added after it, as Word does. */
int edit_format_paragraphs(Editor *editor, TextPlace cursor, size_t first, size_t last, const int *values);
/* What the same letters or paragraphs have now: a value for each property, or MIXED. */
void edit_letter_values(const Editor *editor, TextPlace from, TextPlace to, int *values);
void edit_paragraph_values(const Editor *editor, size_t first, size_t last, int *values);

void edit_cursor_moved(Editor *editor); /* The next letter starts a new undo step. */
int edit_unsaved(const Editor *editor); /* 1 if the document differs from the saved one. */
void edit_saved(Editor *editor);
#endif
