#ifndef EP_SEARCH_H
#define EP_SEARCH_H
/* Finding and replacing text. A match lies within one paragraph. */
#include "edit.h"

enum { LONGEST_SEARCH = 200 };

/* Unicode letters, so that the text can be looked for in documents with other code pages too. */
typedef struct { uint16_t letters[LONGEST_SEARCH]; int length; } SearchText;

typedef struct {
    SearchText wanted, replacement;
    int match_case, whole_word, up;
    /* Made for each search, in the document's code page. */
    uint8_t folded[256];              /* What a byte counts as: itself, or its small letter. */
    uint8_t kinds[256];               /* IS_START if a match may start with this byte, IN_WORD for letters and digits. */
    uint8_t pattern[LONGEST_SEARCH];  /* The folded text to find. */
} Search;

/* Looks from a place on to the end, or with `up` to the beginning, and then on from the other end: that sets `*wrapped`.
   Returns 1 and where the match starts, or 0. */
int search_find(Search *search, const Document *document, uint32_t start, uint32_t *found, int *wrapped);
/* Takes over selected text as the text to find, if it is a short stretch of one paragraph. */
void search_take(Search *search, const Document *document, uint32_t from, uint32_t to);
/* Puts the replacement in the place of a stretch that is a match, with the look of its first letter. EDIT_NOTHING if it isn't one. */
int search_replace(Search *search, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
/* Replaces every match, as one undo step. Returns how many, or what an edit returns if it failed; then nothing was changed. */
long search_replace_all(Search *search, Editor *editor, uint32_t *cursor);
#endif
