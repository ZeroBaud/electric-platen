#ifndef EP_SPELLING_H
#define EP_SPELLING_H
/* Spelling's session and streaming document walk; no screen or editing code.
   Call store_open() before opening a session. All strings supplied by callers are UTF-8.
   A session owns its list, cache and choices, and may check different documents in turn. */
#include "document.h"
#include "suggest.h"

typedef struct Spelling Spelling;
enum { SPELLING_TEXT_ROOM = LONGEST_WORD * 4 + 1 };

/* A found word's length is in document bytes, including any internal soft hyphens.
   REPLACE takes precedence over other faults, then REPEATED, then UNKNOWN/CAPITALS.
   replacement is UTF-8, is used only for REPLACE, and may be empty.
   letters is the accent-folded spelling used by the list and session choices. */
enum { SPELLING_UNKNOWN, SPELLING_CAPITALS, SPELLING_REPEATED, SPELLING_REPLACE };
typedef struct {
    uint32_t start, length;
    int fault;
    char letters[LONGEST_WORD + 1];
    char replacement[SPELLING_TEXT_ROOM];
} SpellingWord;

/* The cursor is always owned by the caller. END advances it to until; FOUND advances it
   just behind the word. STOPPED leaves the next unchecked word for a later call.
   READ_ERROR means the document could not be read; LIST_UNREADABLE means the list failed. */
enum { SPELLING_LIST_UNREADABLE = -2, SPELLING_READ_ERROR = -1, SPELLING_END, SPELLING_FOUND, SPELLING_STOPPED };

/* NULL on failure, with a sentence in *problem (if non-NULL). Missing own_words_path is normal;
   NULL disables persistence. Lines that aren't one word are passed over; more than 16 KB is refused. The file is never rewritten. */
Spelling *spelling_open(const char *list_path, const char *own_words_path, const char **problem);
/* Releases everything; NULL is allowed. */
void spelling_close(Spelling *spelling);
/* Checks complete words starting at *place and ending at or before until (exclusive, clipped
   to document->length). A start inside a word skips its remainder. No document positions survive
   a call: after editing, pass the new place and new until. Repetition also examines preceding text
   outside the range, but never crosses a paragraph. must_stop may be NULL; polled at least every
   64 eligible words or 4096 scanned bytes, including long words and blanks. On a list/read error,
   *place stays at the unchecked word. Ignore All suppresses every fault, including repetitions. */
int spelling_next(Spelling *spelling, const Document *document, uint32_t *place, uint32_t until,
                  SpellingWord *word, int (*must_stop)(void));
/* Session choices take folded spellings such as word.letters, or UTF-8 words, up to LONGEST_WORD
   letters. Ignore All ignores case. Change All matches exact case, then a first capital of a
   stored lowercase initial (teh -> the also gives Teh -> The). Replacement is UTF-8, at most
   SPELLING_TEXT_ROOM-1 bytes; it may be empty. Returns 1, or 0 for invalid input/no memory.
   Each growing choice block is limited to 32 KB; reaching it also returns 0. */
int spelling_ignore(Spelling *spelling, const char *word);
int spelling_change_always(Spelling *spelling, const char *word, const char *replacement);
/* Returns 1 on disk, 0 on failure with *problem. A write failure keeps the word for this session;
   validation, size or allocation failure does not add it. Own words follow words_find's capitals
   and possessive rules. Appends CR LF, inserting a line end first if the file needs one.
   Never retries a failed append; a partial disk write may need repair in a text editor. */
int spelling_add(Spelling *spelling, const char *word, const char **problem);
/* Suggestions have room for an entire UTF-8 own word; allocate this larger result on the heap. */
typedef struct {
    char words[MOST_SUGGESTIONS][SPELLING_TEXT_ROOM];
    int count;
} SpellingSuggestions;

/* Calls suggest(), then fronts own words one insertion/deletion/substitution/transposition away,
   without duplicates. Returns 1 or WORD_UNREADABLE; cancellation keeps suggestions found so far. */
int spelling_suggest(Spelling *spelling, const char *word, SpellingSuggestions *suggestions, int (*must_stop)(void));
/* Copies the original found letters as UTF-8, without soft hyphens, and ends with 0.
   Returns 1, or 0 on read error/insufficient room. Use before editing the found range. */
int spelling_word(const Document *document, const SpellingWord *word, char *text, size_t room);
/* Cumulative complete eligible words examined and actual words_find calls, for measurement.
   The cache is 4 KB of hashes: an unknown word passes for a known one in one of four million cases. */
void spelling_counts(const Spelling *spelling, uint32_t *words, uint32_t *lookups);
#endif
