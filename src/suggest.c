/* Finds nearby spellings with one sequential walk and a few exact seeks. */
#include "suggest.h"
#include "memory.h"
#include <string.h>

/* Costs leave room for common spellings to outrank slightly cheaper rare ones. */
enum { EDIT_COST = 100, GAP_COST = 90, APOSTROPHE_COST = 60, DOUBLE_COST = 55, SWAP_COST = 60, RARE_COST = 90, FIRST_COST = 60, INFINITE_COST = 30000 };

/* All sizable scratch space belongs to one call and is released before returning. */
typedef struct {
    uint16_t rows[LONGEST_WORD + 1][LONGEST_WORD + 1][3];
    unsigned scores[MOST_SUGGESTIONS];
    uint8_t forms[MOST_SUGGESTIONS];
    uint32_t masks[MOST_SUGGESTIONS];
    char small[LONGEST_WORD + 1], original[LONGEST_WORD + 1], ending[3];
    char probe[LONGEST_WORD + 1], rendered[SUGGESTION_ROOM], left[LONGEST_WORD + 1];
    WordWalk walk, exact;
    Words *words;
    Suggestions *out;
    int (*must_stop)(void);
    unsigned length, limit, depth, blocked, capital, all_capitals, stopped;
    unsigned offered_form, left_form, left_rare;
    uint32_t offered_mask, left_mask;
} SuggestWork;

/* Converts only the ASCII capitals accepted by the word list. */
static char small_letter(char letter) {
    return letter >= 'A' && letter <= 'Z' ? (char)(letter + ('a' - 'A')) : letter;
}

/* Converts an ASCII small letter, leaving punctuation alone. */
static char capital_letter(char letter) {
    return letter >= 'a' && letter <= 'z' ? (char)(letter - ('a' - 'A')) : letter;
}

/* Polls at seek boundaries and periodically during the sequential walk. */
static int stopped(SuggestWork *work) {
    if (work->must_stop && work->must_stop()) work->stopped = 1;
    return work->stopped != 0;
}

/* Orders equal scores by list spelling, with the list's small form first. */
static int list_order(SuggestWork *work, unsigned place) {
    const char *left = work->rendered, *right = work->out->words[place];
    unsigned number = 0;
    int difference;
    while (left[number] && right[number]) {
        difference = (unsigned char)small_letter(left[number]) - (unsigned char)small_letter(right[number]);
        if (difference) return difference;
        ++number;
    }
    if (left[number] != right[number]) return (unsigned char)left[number] - (unsigned char)right[number];
    if (work->offered_form != work->forms[place]) return work->offered_form < work->forms[place] ? -1 : 1;
    return work->offered_mask < work->masks[place] ? -1 : work->offered_mask != work->masks[place];
}

/* Applies a stored form without making sentence capitals inside a split word. */
static void written_form(const WordWalk *walk, char *text) {
    unsigned number;
    for (number = 0; number < walk->length; ++number)
        text[number] = walk->capitals & ((uint32_t)1 << number) ? capital_letter(walk->letters[number]) : walk->letters[number];
    text[walk->length] = 0;
}

/* Inserts a distinct result in the bounded list, restoring the input's capitals and ending. */
static void offer(SuggestWork *work, unsigned score) {
    unsigned number, place, length = (unsigned)strlen(work->rendered), ending = (unsigned)strlen(work->ending);
    Suggestions *out = work->out;
    if (length + ending >= SUGGESTION_ROOM) return;
    if (work->all_capitals) {
        for (number = 0; number < length; ++number) work->rendered[number] = capital_letter(work->rendered[number]);
    } else if (work->capital) work->rendered[0] = capital_letter(work->rendered[0]);
    memcpy(work->rendered + length, work->ending, ending + 1);
    /* Behind another letter than s, the owner's mark needs its s: childrens', children's. */
    if (ending == 1 && small_letter(work->rendered[length - 1]) != 's' && length + 2 < SUGGESTION_ROOM)
        strcpy(work->rendered + length, work->all_capitals ? "'S" : "'s");
    if (!strcmp(work->rendered, work->original)) return;
    for (number = 0; number < (unsigned)out->count; ++number) {
        if (!strcmp(work->rendered, out->words[number])) {
            if (score >= work->scores[number]) return;
            for (; number + 1 < (unsigned)out->count; ++number) {
                strcpy(out->words[number], out->words[number + 1]);
                work->scores[number] = work->scores[number + 1];
                work->forms[number] = work->forms[number + 1];
                work->masks[number] = work->masks[number + 1];
            }
            --out->count;
            break;
        }
    }
    for (place = 0; place < (unsigned)out->count; ++place)
        if (score < work->scores[place] || (score == work->scores[place] && list_order(work, place) < 0)) break;
    if (place == MOST_SUGGESTIONS) return;
    if (out->count < MOST_SUGGESTIONS) ++out->count;
    for (number = (unsigned)out->count - 1; number > place; --number) {
        strcpy(out->words[number], out->words[number - 1]);
        work->scores[number] = work->scores[number - 1];
        work->forms[number] = work->forms[number - 1];
        work->masks[number] = work->masks[number - 1];
    }
    strcpy(out->words[place], work->rendered);
    work->scores[place] = score;
    work->forms[place] = (uint8_t)work->offered_form;
    work->masks[place] = work->offered_mask;
}

/* Adds the commonness and length preferences to a single stored spelling. */
static void offer_word(SuggestWork *work, const WordWalk *walk, unsigned cost, unsigned first) {
    unsigned score = cost ? cost + first + (walk->is_common ? 0 : RARE_COST) + (walk->length == work->length ? 0 : 5) : 0;
    work->offered_form = walk->form;
    work->offered_mask = walk->capitals;
    written_form(walk, work->rendered);
    offer(work, score);
}

/* Lowers one comparison cell without overflowing an unreachable cost. */
static void lower_cost(uint16_t *cell, unsigned before, unsigned added) {
    unsigned cost = before + added;
    if (cost < *cell) *cell = (uint16_t)cost;
}

/* Starts the edit table with deletion-only ways to reach an empty candidate. */
static void start_rows(SuggestWork *work) {
    unsigned column, edits;
    for (column = 0; column <= work->length; ++column) {
        for (edits = 0; edits <= work->limit; ++edits) work->rows[0][column][edits] = INFINITE_COST;
        if (column <= work->limit) {
            unsigned cost = 0, number;
            for (number = 0; number < column; ++number)
                cost += work->small[number] == '\'' ? APOSTROPHE_COST :
                    number && work->small[number] == work->small[number - 1] ? DOUBLE_COST : GAP_COST;
            work->rows[0][column][column] = (uint16_t)cost;
        }
    }
}

/* Extends one prefix row, keeping separate costs for zero, one and two mistakes. */
static int extend_row(SuggestWork *work, unsigned row) {
    unsigned column, edits, reachable = 0;
    const char *candidate = work->walk.letters, *typed = work->small;
    for (column = 0; column <= work->length; ++column) {
        for (edits = 0; edits <= work->limit; ++edits) {
            uint16_t *cell = &work->rows[row][column][edits];
            *cell = INFINITE_COST;
            if (column && candidate[row - 1] == typed[column - 1])
                lower_cost(cell, work->rows[row - 1][column - 1][edits], 0);
            if (edits) {
                unsigned insertion = candidate[row - 1] == '\'' ? APOSTROPHE_COST :
                    row > 1 && candidate[row - 1] == candidate[row - 2] ? DOUBLE_COST : GAP_COST;
                unsigned deletion = column && typed[column - 1] == '\'' ? APOSTROPHE_COST :
                    column > 1 && typed[column - 1] == typed[column - 2] ? DOUBLE_COST : GAP_COST;
                lower_cost(cell, work->rows[row - 1][column][edits - 1], insertion);
                if (column) {
                    lower_cost(cell, work->rows[row][column - 1][edits - 1], deletion);
                    if (candidate[row - 1] != typed[column - 1])
                        lower_cost(cell, work->rows[row - 1][column - 1][edits - 1], EDIT_COST);
                }
                if (row > 1 && column > 1 && candidate[row - 1] == typed[column - 2] && candidate[row - 2] == typed[column - 1])
                    lower_cost(cell, work->rows[row - 2][column - 2][edits - 1], SWAP_COST);
            }
            if (*cell < INFINITE_COST) reachable = 1;
        }
    }
    return reachable != 0;
}

/* Walks one initial, retaining shared rows and abandoning impossible prefix branches. */
static int walk_initial(SuggestWork *work) {
    unsigned records = 0;
    int result;
    start_rows(work);
    words_begin(work->words, &work->walk, work->small, 1);
    while ((result = words_next(work->words, &work->walk)) > 0) {
        unsigned row, best = INFINITE_COST, edits, length = work->walk.length;
        if (work->walk.letters[0] != work->small[0]) break;
        if (!(records++ & 63) && stopped(work)) break;
        if (work->depth > work->walk.shared) work->depth = work->walk.shared;
        if (work->blocked > work->walk.shared) work->blocked = 0;
        if (length + work->limit < work->length || length > work->length + work->limit) continue;
        /* An impossible shared row also rules out every extension of that prefix. */
        if (work->blocked) continue;
        for (row = work->depth + 1; row <= length; ++row) {
            work->depth = row;
            if (!extend_row(work, row)) { work->blocked = row; break; }
        }
        if (row <= length) continue;
        for (edits = 0; edits <= work->limit; ++edits)
            if (work->rows[length][work->length][edits] < best) best = work->rows[length][work->length][edits];
        if (best < INFINITE_COST) offer_word(work, &work->walk, best, 0);
    }
    return result < 0 ? result : 1;
}

/* Visits only exact forms at a seek target, optionally remembering the first part of a split. */
static int exact_probe(SuggestWork *work, unsigned cost, int save_left) {
    int result, found = 0;
    if (stopped(work)) return 0;
    words_begin(work->words, &work->exact, work->probe, strlen(work->probe));
    while ((result = words_next(work->words, &work->exact)) > 0) {
        if (strcmp(work->probe, work->exact.letters)) break;
        if (save_left) {
            if (!found || (work->left_rare && work->exact.is_common)) {
                written_form(&work->exact, work->left);
                work->left_rare = !work->exact.is_common;
                work->left_form = work->exact.form;
                work->left_mask = work->exact.capitals;
            }
        } else if (work->left[0]) {
            unsigned length = (unsigned)strlen(work->left);
            memcpy(work->rendered, work->left, length);
            work->rendered[length] = ' ';
            written_form(&work->exact, work->rendered + length + 1);
            work->offered_form = work->left_form;
            work->offered_mask = work->left_mask;
            /* "alot" is such a common mistake that "a lot" comes first; other missing spaces are less likely than a wrong letter. */
            offer(work, !strcmp(work->rendered, "a lot") ? 1 : 260 + work->left_rare * RARE_COST + (work->exact.is_common ? 0 : RARE_COST));
        } else offer_word(work, &work->exact, cost, 0);
        found = 1;
    }
    return result < 0 ? result : found;
}

/* Replaces a leading sound by another spelling, seeking the unchanged remainder only. */
static int sound_probe(SuggestWork *work, const char *before, const char *after) {
    unsigned removed = (unsigned)strlen(before), added = (unsigned)strlen(after);
    if (strncmp(work->small, before, removed) || work->length - removed + added > LONGEST_WORD) return 0;
    memcpy(work->probe, after, added);
    strcpy(work->probe + added, work->small + removed);
    return exact_probe(work, EDIT_COST + FIRST_COST, 0);
}

/* Tries bounded first-letter repairs and common alternative initial sounds. */
static int initial_repairs(SuggestWork *work) {
    unsigned initial;
    char letter;
    int result;
    if (work->length < LONGEST_WORD) {
        for (initial = 0; initial < 27 && !work->stopped; ++initial) {
            work->probe[0] = initial ? (char)('a' + initial - 1) : '\'';
            strcpy(work->probe + 1, work->small);
            result = exact_probe(work, initial ? GAP_COST : APOSTROPHE_COST, 0);
            if (result < 0) return result;
        }
    }
    if (work->length > 1) {
        strcpy(work->probe, work->small + 1);
        if (exact_probe(work, GAP_COST, 0) < 0) return WORD_UNREADABLE;
        strcpy(work->probe, work->small);
        work->probe[0] = work->small[1];
        work->probe[1] = work->small[0];
        if (exact_probe(work, SWAP_COST, 0) < 0) return WORD_UNREADABLE;
    }
    /* Each pair is a general initial spelling alternative, in both directions. */
    for (letter = 'a'; letter <= 'z' && !work->stopped; ++letter) {
        char first = work->small[0];
        int related = ((first == 'c' || first == 'k' || first == 's') && (letter == 'c' || letter == 'k' || letter == 's')) ||
            ((first == 'i' || first == 'e' || first == 'a') && (letter == 'i' || letter == 'e' || letter == 'a')) ||
            ((first == 'g' || first == 'j') && (letter == 'g' || letter == 'j'));
        if (!related || letter == first) continue;
        strcpy(work->probe, work->small);
        work->probe[0] = letter;
        if (exact_probe(work, EDIT_COST + FIRST_COST, 0) < 0) return WORD_UNREADABLE;
    }
    if (sound_probe(work, "f", "ph") < 0 || sound_probe(work, "ph", "f") < 0 ||
        sound_probe(work, "n", "kn") < 0 || sound_probe(work, "kn", "n") < 0 ||
        sound_probe(work, "r", "wr") < 0 || sound_probe(work, "wr", "r") < 0) return WORD_UNREADABLE;
    return 1;
}

/* Checks each legal missing-space position with at most two exact seeks. */
static int split_words(SuggestWork *work) {
    unsigned split;
    for (split = 1; split + 2 <= work->length && !work->stopped; ++split) {
        int result;
        if (split == 1 && work->small[0] != 'a' && work->small[0] != 'i') continue;
        memcpy(work->probe, work->small, split);
        work->probe[split] = 0;
        work->left[0] = 0;
        result = exact_probe(work, 0, 1);
        if (result < 0) return result;
        if (!result) continue;
        strcpy(work->probe, work->small + split);
        result = exact_probe(work, 0, 0);
        work->left[0] = 0;
        if (result < 0) return result;
    }
    return 1;
}

/* Validates the input, strips a possessive, searches, and frees all working memory. */
int suggest(Words *words, const char *word, size_t length, Suggestions *suggestions, int (*must_stop)(void)) {
    SuggestWork *work;
    unsigned number, letters = 0, capitals = 0;
    int result;
    suggestions->count = 0;
    if (!length || length > LONGEST_WORD) return 1;
    for (number = 0; number < length; ++number) {
        char letter = small_letter(word[number]);
        if (letter != '\'' && (letter < 'a' || letter > 'z')) return 1;
        if (letter != '\'') { ++letters; if (word[number] != letter) ++capitals; }
    }
    work = memory_resize(NULL, sizeof(*work));
    if (!work) return WORD_UNREADABLE;
    memset(work, 0, sizeof(*work));
    work->words = words;
    work->out = suggestions;
    work->must_stop = must_stop;
    work->capital = word[0] >= 'A' && word[0] <= 'Z';
    work->all_capitals = letters >= 2 && capitals == letters;
    memcpy(work->original, word, length);
    for (number = 0; number < length; ++number) work->small[number] = small_letter(word[number]);
    work->length = (unsigned)length;
    if (length >= 4 && work->small[length - 2] == '\'' && work->small[length - 1] == 's') work->length -= 2;
    else if (length >= 3 && work->small[length - 1] == '\'' && work->small[length - 2] == 's') --work->length;
    strcpy(work->ending, work->original + work->length);
    work->small[work->length] = 0;
    work->limit = work->length <= 4 ? 1 : 2;
    result = walk_initial(work);
    if (result > 0 && !work->stopped) result = initial_repairs(work);
    if (result > 0 && !work->stopped) result = split_words(work);
    memory_free(work);
    return result < 0 ? WORD_UNREADABLE : 1;
}
