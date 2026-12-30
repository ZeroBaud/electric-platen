#ifndef EP_EDIT_PARTS_H
#define EP_EDIT_PARTS_H
/* What edit.c shares with insert.c. Not for the rest of the program. */
#include "edit.h"

/* How a change goes into the history: letters typed or erased one after another become one step. */
enum { TYPE_STEP = 1, BACK_STEP, DELETE_STEP, SINGLE_STEP, SECTION_STEP /* Only section formats changed, from its place on. */,
       STYLE_STEP /* Another style sheet; each side's pieces.place is where its attachment is stored. */ };

/* A stretch of text and what comes in its place. */
typedef struct {
    uint32_t from, to, inserted;
    Piece before, after; /* Left out if their length is 0; the list goes between them. */
    StoredList pieces;
    int (*fill)(void *context, BlockWriter *writer); /* Gives the pieces instead of the list, if set: see PieceSource. */
    void *context;
    StoredList links;    /* Their places count from `from`. */
    uint32_t first_note; /* AT_LAST_NOTE: footnotes from here on go. */
    uint16_t paragraph_format, mark_format; /* Of the last paragraph from now on. */
    uint8_t behaviour, is_split;
} Replacement;

/* What was last cut or copied. The texts of its footnotes stand apart, without the last one's mark. */
typedef struct {
    StoredList pieces, links, note_pieces, note_links;
    uint32_t length, note_length;
    uint16_t note_paragraph_format, note_mark_format;
    uint16_t files;      /* A bit for each file that is kept open for it. */
    int code_page, is_full;
} Clipping;

/* What these do is said at each of them in edit.c. */
int store_links(const Link *links, size_t count, StoredList *list);
int make_mark(Piece *piece, unsigned letters, unsigned paragraphs);
void begin_replacement(const Document *document, Replacement *edit, uint32_t from, uint32_t to);
int crosses_note(const Document *document, uint32_t from, uint32_t to);
uint32_t note_place(const Document *document, size_t ordinal);
int in_annotation_mark(TextReader *reader, uint32_t place);
int typed_format(const Editor *editor, uint32_t from, uint32_t to);
unsigned mark_format(TextReader *reader, uint32_t place);
int letters_changed(const Editor *editor, uint32_t place, unsigned format, const int *values);
int replace_with_notes(Editor *editor, uint32_t *cursor, const Replacement *edit, unsigned kind, const Clipping *pasted);
int make_clipping(const Editor *editor, uint32_t from, uint32_t to, Clipping *copy);
void release_clipping(Clipping *old);
int paste_clipping(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const Clipping *source, const Piece *after);
size_t find_section_end(const Document *document, uint32_t place);
size_t section_of(const Document *document, uint32_t place);
void read_section(const Document *document, size_t link, uint8_t *section);
/* Puts links, and a format for the last section, in the place of others. The text stays. */
typedef struct { uint32_t from; size_t first, removed, added; const Link *links; uint16_t final_section; } LinkChange;
int change_links(Editor *editor, uint32_t cursor, const LinkChange *wanted, unsigned kind, int with_previous);
void join_last_change(Editor *editor);   /* Makes it one undo step with the change before it. */
int take_back_change(Editor *editor);    /* As if the last change, or part of a step, had never been. 0 without room. */
void take_back_step(Editor *editor, uint32_t *cursor); /* The same for a whole step. */
void set_step_cursor(Editor *editor, uint32_t cursor); /* Where Redo puts the cursor. */

/* insert.c, for entries.c and lists.c too. */
int make_piece(Piece *piece, const void *bytes, size_t length, unsigned letters, unsigned paragraphs);
int to_code_page(const Document *document, const char *text, uint8_t *bytes, size_t room);
int single_format(int table, int property, int value);
#endif
