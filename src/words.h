#ifndef EP_WORDS_H
#define EP_WORDS_H
/* The list of known words for Spelling. It stays on the disk and is read through store.h, a page at a time.
 *
 * The file is made by tools/make_words.c from a text with one word to a line. Numbers have their low byte first.
 *
 *   Page 0         "EPWORDS1", the number of blocks (2 bytes), 2 bytes 0, the number of records (4 bytes), the language's name
 *                  (WORDS_NAME bytes, filled up with 0). The rest is 0.
 *   Then the keys  For each block the first WORD_KEY letters of its first word, filled up with 0. Filled up with 0 to a whole page.
 *   Then blocks    Each is one page (WORDS_BLOCK bytes) of whole records, and is filled up with WORD_END.
 *
 * Words are compared, and sorted, by their small letters as bytes: ' and a to z are all there is. A record is:
 *
 *   1 byte         Bits 0-3: how many letters it shares with the word before (at most 15; 0 for the first in a block).
 *                  Bits 4-5: a WordForm. Bit 6: WORD_COMMON. Bit 7: WORD_AGAIN.
 *   letters        The small letters after the shared ones, at least one; the last one has bit 7 set.
 *                  With WORD_AGAIN there are none, and the shared count is 0: it is the word before once more, in another form (march, March).
 *   3 bytes        Only for FORM_MIXED: a bit for each capital, the first letter's is bit 0.
 *
 * A word's records with WORD_AGAIN are always in the same block as the word. Words that end in 's are left out if the word without it
 * is there in the same form, since words_find() knows that rule. */
#include <stddef.h>
#include <stdint.h>

enum { WORDS_BLOCK = 512, WORDS_NAME = 32, WORD_KEY = 8, LONGEST_WORD = 24, WORD_END = 0xFF, WORD_COMMON = 0x40, WORD_AGAIN = 0x80 };

/* How a word is written: house, London, NASA, McDonald. A word of one capital letter is FORM_CAPITAL. */
typedef enum { FORM_SMALL, FORM_CAPITAL, FORM_ALL_CAPITALS, FORM_MIXED } WordForm;

typedef struct Words Words;

/* Opens a list. The keys stay in memory until it is closed, some 5 KB. NULL on failure, and then `*problem` is a sentence for the user. */
Words *words_open(const char *path, const char **problem);
void words_close(Words *words); /* NULL is allowed. */
const char *words_language(const Words *words);

/* What words_find() says. */
enum { WORD_UNREADABLE = -1, WORD_UNKNOWN, WORD_WRONG_CAPITALS, WORD_KNOWN };

/* Looks a word up. Its letters are A-Z, a-z and '. A word may always be written with a first capital, as at the start of a sentence,
   if the list has it in small letters, and any word may be in capitals only. Otherwise capitals must be as in the list:
   london is WORD_WRONG_CAPITALS. A known word with 's or, after an s, with ' behind it is known too. */
int words_find(Words *words, const char *word, size_t length);

/* Goes through the list in order, for suggestions. */
typedef struct {
    char letters[LONGEST_WORD + 1]; /* The small letters, and a 0. */
    uint8_t length, shared;         /* `shared`: how many first letters are the same as those of the word given before. 0 for the first. */
    uint8_t form, is_common;
    uint32_t capitals;              /* A bit for each capital letter, for every form. */
    uint16_t block, place;          /* Where the next record is. For words_next(), and for searches with words_block(). */
} WordWalk;

/* Starts at the first word that isn't before `start` (small letters, which may be just the beginning of a word). */
void words_begin(Words *words, WordWalk *walk, const char *start, size_t length);
/* The next record. 1, or 0 at the end, or WORD_UNREADABLE. A word in another form comes as a record of its own, with all letters shared. */
int words_next(Words *words, WordWalk *walk);
/* For a quicker search of one's own: gives the whole block that a walk is in, with the next record at `place`. The page is good until the store is
   used again. To go on, set `place` to 0 and add 1 to `block`. 1, or 0 behind the last block, or WORD_UNREADABLE. */
int words_block(Words *words, WordWalk *walk, const uint8_t **page);
/* Fills in `form`, `is_common` and `capitals` from a record's first byte and, for FORM_MIXED, the 3 bytes behind its letters, when `letters` and
   `length` are known. Returns 1, or WORD_UNREADABLE. */
int words_details(WordWalk *walk, unsigned flags, const uint8_t *capitals);
#endif
