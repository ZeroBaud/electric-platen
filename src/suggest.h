#ifndef EP_SUGGEST_H
#define EP_SUGGEST_H
/* Words that may have been meant by an unknown one, for Spelling. */
#include "words.h"

/* A suggestion can be two words with a space between them: alot, a lot. */
enum { MOST_SUGGESTIONS = 8, SUGGESTION_ROOM = LONGEST_WORD + 4 };

typedef struct {
    char words[MOST_SUGGESTIONS][SUGGESTION_ROOM]; /* The best one first, with the capitals to use, each ending with a 0. */
    int count;
} Suggestions;

/* Finds suggestions for a word that words_find() doesn't know, or knows with other capitals. `must_stop` may be NULL; it is asked
   now and then, and if it says 1 what was found so far is given. Returns 1, or WORD_UNREADABLE. */
int suggest(Words *words, const char *word, size_t length, Suggestions *suggestions, int (*must_stop)(void));
#endif
