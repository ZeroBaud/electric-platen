#ifndef EP_EDIT_H
#define EP_EDIT_H
/* Typing and deleting, with undo and redo. All changes to an open document go through here. */
#include "document.h"

/* What happened. Below zero nothing was changed. */
enum {
    EDIT_DONE = 1,
    EDIT_NOTHING = 0,       /* Nothing to do here, such as Backspace at the very beginning. */
    EDIT_NO_MEMORY = -1,
    EDIT_WRONG_LETTER = -2, /* The document's code page hasn't got this letter. */
    EDIT_BLOCKED = -3       /* It would join the main text to a footnote, or one footnote to another. */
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

typedef struct {
    Document document;
    Change *changes;       /* The first `done` stand; those after them can be redone. */
    size_t change_count, change_room, done;
    size_t kept_bytes;     /* What all kept paragraphs take. */
    size_t saved_at;       /* `done` when the document was last saved, or NEVER_SAVED. */
    int step_open;         /* 1 while the next letter may still join the last step. */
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
int edit_undo(Editor *editor, TextPlace *cursor);
int edit_redo(Editor *editor, TextPlace *cursor);

void edit_cursor_moved(Editor *editor); /* The next letter starts a new undo step. */
int edit_unsaved(const Editor *editor); /* 1 if the document differs from the saved one. */
void edit_saved(Editor *editor);
#endif
