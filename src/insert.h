#ifndef EP_INSERT_H
#define EP_INSERT_H
/* What the Insert menu puts into a document. As in edit.h, `from` up to `to` is the selection, or both are the cursor;
 * each call is one undo step, moves `*cursor` to where it belongs, and returns an EDIT_ result. */
#include "edit.h"

enum { BREAK_PAGE, BREAK_COLUMN, BREAK_NEXT_PAGE, BREAK_SAME_PAGE, BREAK_EVEN_PAGE, BREAK_ODD_PAGE };
/* Puts in a break of a BREAK_ kind. */
int insert_break(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, int kind);

/* ---- Footnotes and annotations ---- */
enum { LONGEST_ANNOTATION_MARK = 20 };
enum { NOT_IN_NOTE, IN_FOOTNOTE, IN_ANNOTATION };
int note_around(const Editor *editor, uint32_t place);
/* Adds a number at a place and goes to the new note's text. `mark` is NULL for a footnote; `stamp` is the text a note begins with. */
int insert_note(Editor *editor, uint32_t *cursor, uint32_t place, const char *mark, const char *stamp);
int note_number_at(const Editor *editor, uint32_t place); /* 1 if the letter there belongs to a note's number. */
/* From a note's text to behind its number, or from beside a number to the text. 0 if the cursor is at neither. */
int note_other_end(const Editor *editor, uint32_t *cursor);

/* ---- Bookmarks ---- */
enum { LONGEST_BOOKMARK_NAME = 31 };
typedef struct { uint32_t from, to; uint16_t name; /* Of the table NAMES in formats.h. */ } Bookmark;
/* All bookmarks in the order of their places; `*list` is for the caller to give back, NULL if there are none.
   Returns how many, or EDIT_NO_ROOM. */
int bookmark_list(const Editor *editor, Bookmark **list);
const char *bookmark_problem(const char *name); /* What is wrong with a new name, or NULL. */
int same_bookmark(unsigned name, const char *text); /* Capitals don't matter. */
/* Names a stretch or a place. A bookmark that had this name moves here. The cursor stays. */
int bookmark_set(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const char *name);
int bookmark_delete(Editor *editor, uint32_t cursor, const char *name);

/* ---- Files and pictures ---- */
/* Puts all of another file in the place of the selection. `*problem` gets a sentence if it is refused, or a remark if it
   is done, or NULL. */
int insert_file(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char *path, const char **problem);
/* A paragraph of its own with a link to a picture. `name` is UTF-8, `kind` one of picture_kinds; the size is in twips.
   `*problem` gets a sentence if it is refused. */
int insert_picture(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, const char *name, const char *kind,
                   int32_t width, int32_t height, const char **problem);
#endif
