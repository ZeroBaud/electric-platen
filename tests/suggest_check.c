/* For cost accounting, compile a temporary copy of words.c with only the definitions
   of words_begin and words_next renamed counted_begin and counted_next. Calls stay
   unchanged, so the wrappers below also count records decoded inside a seek.
   Link that object with this check, suggest.c, the real store.c and memory.c. */
#include "../src/suggest.h"
#include "../src/store.h"
#include "../src/memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void counted_begin(Words *words, WordWalk *walk, const char *start, size_t length);
int counted_next(Words *words, WordWalk *walk);
static unsigned long walked, begins;
static uint32_t random_state = 0x53A719C2ul;
static unsigned stop_calls;

/* Counts real seeks, including those used by the implementation's exact probes. */
void words_begin(Words *words, WordWalk *walk, const char *start, size_t length) {
    ++begins;
    counted_begin(words, walk, start, length);
}

/* Counts decoded records even when the real seek consumes them internally. */
int words_next(Words *words, WordWalk *walk) {
    int result = counted_next(words, walk);
    if (result > 0) ++walked;
    return result;
}

/* Stops on a failed condition and names the input which caused it. */
static void require(int condition, const char *reason, const char *word) {
    if (!condition) { fprintf(stderr, "suggest_check: %s: %s\n", reason, word); exit(1); }
}

/* Supplies a reproducible generator with exactly 32 bits of state. */
static uint32_t next_random(void) {
    random_state = random_state * 1664525ul + 1013904223ul;
    return random_state;
}

/* Validates result bounds, termination, uniqueness and exclusion of the input. */
static void check_results(const Suggestions *out, const char *word) {
    int number, previous;
    require(out->count >= 0 && out->count <= MOST_SUGGESTIONS, "invalid count", word);
    for (number = 0; number < out->count; ++number) {
        require(memchr(out->words[number], 0, SUGGESTION_ROOM) != NULL, "unterminated result", word);
        require(out->words[number][0] && strcmp(out->words[number], word), "empty result or original word", word);
        for (previous = 0; previous < number; ++previous)
            require(strcmp(out->words[number], out->words[previous]), "duplicate result", word);
    }
}

/* Checks one handwritten expectation and optionally prints its first three results and costs. */
static void example(Words *words, Suggestions *out, const char *word, const char *wanted, int first, int costs) {
    unsigned long before = memory_in_use();
    int number, found = 0;
    walked = begins = 0;
    require(suggest(words, word, strlen(word), out, NULL) == 1, "suggest failed", word);
    require(memory_in_use() == before, "suggest leaked memory", word);
    check_results(out, word);
    if (costs) {
        fprintf(stderr, "%s:", word);
        for (number = 0; number < out->count && number < 3; ++number) fprintf(stderr, " [%s]", out->words[number]);
        fprintf(stderr, "; %lu records, %lu begins\n", walked, begins);
    }
    if (!wanted) { require(!out->count, "expected no suggestions", word); return; }
    for (number = 0; number < out->count; ++number) if (!strcmp(out->words[number], wanted)) found = 1;
    require(found, "wanted suggestion absent", word);
    if (first) require(!strcmp(out->words[0], wanted), "wanted suggestion is not first", word);
}

/* Makes cancellation deterministic, including cancellation after some candidates exist. */
static int cancel_search(void) { return ++stop_calls >= 3; }

/* Runs random spellings with apostrophes and checks cancellation and input boundaries. */
static void random_checks(Words *words, Suggestions *out) {
    char word[LONGEST_WORD + 2];
    unsigned trial, number, length;
    unsigned long before = memory_in_use();
    for (trial = 0; trial < 2000; ++trial) {
        length = 1 + (next_random() >> 16) % LONGEST_WORD;
        for (number = 0; number < length; ++number) {
            unsigned letter = (next_random() >> 8) % 27;
            word[number] = letter == 26 ? '\'' : (char)('a' + letter);
        }
        word[length] = 0;
        require(suggest(words, word, length, out, NULL) == 1, "random suggest failed", word);
        check_results(out, word);
        require(memory_in_use() == before, "random suggest leaked memory", word);
    }
    memset(word, 'a', sizeof(word) - 1);
    word[sizeof(word) - 1] = 0;
    require(suggest(words, word, strlen(word), out, NULL) == 1 && !out->count, "overlong word accepted", word);
    require(suggest(words, "", 0, out, NULL) == 1 && !out->count, "empty word accepted", "");
    stop_calls = 0;
    require(suggest(words, "recieve", 7, out, cancel_search) == 1 && stop_calls == 3, "cancellation failed", "recieve");
    check_results(out, "recieve");
    require(memory_in_use() == before, "boundary or cancellation leak", "");
}

/* Exercises the real packed list and real store without reading the source dictionary. */
int main(int argc, char **argv) {
    const char *problem = NULL;
    Words *words;
    Suggestions *out;
    unsigned long before = memory_in_use();
    int costs = argc == 3;
    require(argc == 2 || argc == 3, "usage: suggest_check FILE.lex [costs]", "");
    require(store_open(4), "cannot open store", "");
    words = words_open(argv[1], &problem);
    require(words != NULL, problem ? problem : "cannot open list", argv[1]);
    out = memory_resize(NULL, sizeof(*out));
    require(out != NULL, "cannot allocate results", "");
    example(words, out, "teh", "the", 1, costs);
    example(words, out, "recieve", "receive", 1, costs);
    example(words, out, "seperate", "separate", 1, costs);
    example(words, out, "definately", "definitely", 1, costs);
    example(words, out, "occured", "occurred", 1, costs);
    example(words, out, "accomodate", "accommodate", 1, costs);
    example(words, out, "wich", "which", 1, costs);
    example(words, out, "becuase", "because", 1, costs);
    example(words, out, "freind", "friend", 1, costs);
    example(words, out, "untill", "until", 1, costs);
    example(words, out, "tommorow", "tomorrow", 1, costs);
    example(words, out, "dont", "don't", 1, costs);
    example(words, out, "london", "London", 1, costs);
    example(words, out, "Teh", "The", 1, costs);
    example(words, out, "TEH", "THE", 1, costs);
    example(words, out, "recieve's", "receive's", 1, costs);
    example(words, out, "thier", "their", 1, costs);
    example(words, out, "adress", "address", 1, costs);
    example(words, out, "beleive", "believe", 1, costs);
    example(words, out, "goverment", "government", 1, costs);
    example(words, out, "alot", "a lot", 1, costs);
    require(!strcmp(out->words[1], "allot"), "only one split belongs in front", "alot");
    example(words, out, "Alot", "A lot", 1, costs);
    example(words, out, "nife", "knife", 0, costs);
    example(words, out, "rite", "write", 0, costs);
    example(words, out, "fone", "phone", 0, costs);
    example(words, out, "kat", "cat", 0, costs);
    example(words, out, "qzxvjkqz", NULL, 0, costs);
    random_checks(words, out);
    memory_free(out);
    words_close(words);
    store_close();
    require(memory_in_use() == before, "check leaked memory", "");
    puts("suggest_check: all checks passed");
    return 0;
}
