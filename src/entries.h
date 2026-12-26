#ifndef EP_ENTRIES_H
#define EP_ENTRIES_H
/* Words marked for an index or a table of contents, and the lists made from them. The marks are Word 5.5's: a hidden
 * .i. or .c. before the words, and a ; or the end of the paragraph behind them. A finished list stands between two
 * hidden lines, so that Word and this program can find and renew each other's. */
#include "edit.h"
#include "pages.h"

enum { LIST_INDEX, LIST_CONTENTS };
enum { DEEPEST_ENTRY = 9, LONGEST_WORDS = 60 /* Letters that words_at_cursor() offers. */ };

/* How many entries with words are marked; `*has_list` (may be NULL) becomes 1 if a list of this kind was made earlier. */
uint32_t marked_entries(const Editor *editor, int kind, int *has_list);

/* What the box offers as an entry: the selected words, or the word around the cursor. UTF-8. */
void words_at_cursor(const Editor *editor, uint32_t from, uint32_t to, char *text, size_t room);
/* Marks an entry in front of `from`; `under` is its main entry, or empty. All UTF-8. `*moved` gets how far that moves the
   cursor and selection. Returns an EDIT_ result; `*problem` gets a sentence if it can't be done, else NULL. */
int mark_index_entry(Editor *editor, uint32_t *cursor, uint32_t from, const char *words, const char *under, uint32_t *moved, const char **problem);

/* Of the paragraph around a place: 0 if it is no heading, 1 for a main heading, and so on. */
int heading_level(const Editor *editor, uint32_t place);
/* The same for all paragraphs from `from` to `to`, or 0 to take their marks away. One undo step. */
int set_heading_level(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, int level, const char **problem);

enum { NUMBERS_NONE, NUMBERS_RIGHT, NUMBERS_DOTTED, NUMBERS_COMMA };
typedef struct {
    int numbers;    /* How a line shows its page numbers. */
    int indent;     /* Twips for each level. */
    int capitals;   /* Index only: main entries begin with a capital. */
    int at_end;     /* A new list goes to the end of the text, else to the cursor. */
} ListLook;
/* Makes a list, or renews the one made earlier. `pages` is the window's count, which this keeps up to date. One undo step. */
int make_list(Editor *editor, uint32_t *cursor, int kind, const ListLook *look, Pages *pages);
#endif
