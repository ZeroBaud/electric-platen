/* Finds nearby spellings with one sequential walk and a few exact seeks. */
#include "suggest.h"
#include "memory.h"
#include <stddef.h>
#include <string.h>
#ifdef __WATCOMC__
#include <i86.h>
#endif

/* Costs leave room for common spellings to outrank slightly cheaper rare ones. */
enum { EDIT_COST = 100, GAP_COST = 90, APOSTROPHE_COST = 60, DOUBLE_COST = 55, SWAP_COST = 60, RARE_COST = 90, FIRST_COST = 60, INFINITE_COST = 30000 };

/* For the quick search: one row for each letter of a word of the list. A Reach in it says which beginnings of the typed word the letters so far
   can stand for: bit 0 is the one of `number` - 2 letters, bit 4 that of `number` + 2. Others are too far away for two mistakes. */
typedef struct {
    uint8_t same_as[0x60];       /* By the letter's bits 0x5F: a Reach of the places where the typed word has that letter. */
    uint8_t with[3];             /* The Reach with no, one and two mistakes, each holding the one before. */
    uint8_t same;                /* same_as[] of this row's letter. */
    uint8_t columns[3];          /* The Reach of all that there is, for one and two mistakes. 0 for more mistakes than allowed. */
    uint8_t whole;               /* The bit of the whole typed word, or 0. */
    uint8_t letter, number;      /* `letter` has bit 7 set if it is the word's last one. */
} Row;

/* The assembly below knows these places. `rows` has one more at the end, without columns, where any word stops. */
typedef struct {
    uint16_t end;                /* Where the block ends, as an offset on DOS. */
    uint8_t flags, lowest;       /* The record's first byte; the fewest letters that a word kept since `lowest` was set. */
    Row rows[LONGEST_WORD + 2];
    uint16_t found;              /* On DOS: the offset of the found word's last row, or 0. */
} Search;
#ifdef __WATCOMC__
/* Fails to compile if the places in the assembly are wrong. */
typedef char RightPlaces[sizeof(Row) == 0x6A && offsetof(Row, with) == 0x60 && offsetof(Row, whole) == 0x67 && offsetof(Row, number) == 0x69 &&
    offsetof(Search, rows) == 4 && offsetof(Search, found) == 0xAC8 ? 1 : -1];
#endif

/* All sizable scratch space belongs to one call and is released before returning. */
typedef struct {
    uint16_t rows[LONGEST_WORD + 1][LONGEST_WORD + 1][3];
    Search search;
    unsigned scores[MOST_SUGGESTIONS];
    uint8_t forms[MOST_SUGGESTIONS];
    uint32_t masks[MOST_SUGGESTIONS];
    char small[LONGEST_WORD + 1], original[LONGEST_WORD + 1], ending[3];
    char probe[LONGEST_WORD + 1], rendered[SUGGESTION_ROOM], left[LONGEST_WORD + 1];
    WordWalk walk, exact;
    Words *words;
    Suggestions *out;
    int (*must_stop)(void);
    unsigned length, limit, scored, capital, all_capitals, stopped;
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
    for (column = 0; column <= LONGEST_WORD; ++column) {
        Row *const row = &work->search.rows[column];
        unsigned bit, mask = 0;
        for (bit = 0; bit < 5; ++bit) {
            if (column + bit >= 2 && column + bit - 2 <= work->length) mask |= 1u << bit;
            if (column + bit == work->length + 2) row->whole = (uint8_t)(1u << bit);
            /* Here the typed word's letter number column + bit - 2, counted from 1. */
            if (column + bit >= 3 && column + bit - 3 < work->length) row->same_as[work->small[column + bit - 3] & 0x5F] |= (uint8_t)(1u << bit);
        }
        row->columns[1] = (uint8_t)mask;
        row->columns[2] = (uint8_t)(work->limit == 2 ? mask : 0);
        row->number = (uint8_t)column;
    }
    work->search.rows[LONGEST_WORD + 1].number = LONGEST_WORD + 1;
    work->search.rows[0].with[0] = 4;
    work->search.rows[0].with[1] = 12 & work->search.rows[0].columns[1];
    work->search.rows[0].with[2] = 28 & work->search.rows[0].columns[2];
}

/* Goes through a block from `place` on to the next word that the typed one can stand for with the mistakes allowed: exactly those to which
   extend_row() gives a cost, but far quicker. Each letter's row comes from the two before it: the same letter keeps a bit where it is, and so
   does a wrong one with one mistake more; one too many moves it down, one too few up, and a swapped pair comes from two rows before. Where
   nothing is left, all words that begin like this are passed. Returns the place behind the word's letters, with `*found` its last row, or the
   place of the end, with NULL. More than WORDS_BLOCK: the block is damaged. */
#ifdef __WATCOMC__
extern unsigned search_quickly(const uint8_t __far *from, Search __far *search);
/* DS:DI is the row, DS:BP the Search, ES:SI the record. Row: with 60h, same 63h, columns 64h, whole 67h, letter 68h,
   number 69h, its size 6Ah. */
#pragma aux search_quickly = \
    "push ds" \
    "push bp" \
    "mov ds, dx" \
    "mov bp, di" \
    "cld" \
    "jmp short record" \
    "capitals: mov al, ds:[bp+2]" \
    "and al, 30h" \
    "cmp al, 30h" \
    "jne record" \
    "add si, 3" \
    "record: cmp si, ds:[bp]" \
    "jae no_more" \
    "lods byte ptr es:[si]" \
    "cmp al, 0FFh" \
    "jne is_record" \
    "dec si" \
    "no_more: jmp none" \
    "is_record: mov ds:[bp+2], al" \
    "test al, al" \
    "js capitals" /* Another form of a word that isn't near. */ \
    "and al, 15" \
    "cmp al, ds:[bp+3]" \
    "jae kept" \
    "mov ds:[bp+3], al" \
    "kept: mov ah, 6Ah" \
    "mul ah" \
    "add ax, bp" \
    "add ax, 4" \
    "mov di, ax" \
    "xor bh, bh" \
    "letter: lods byte ptr es:[si]" \
    "mov dh, al" \
    "mov bl, al" \
    "and bl, 5Fh" \
    "add di, 6Ah" \
    "mov [di+68h], al" \
    "mov ch, [di+bx]" \
    "mov [di+63h], ch" \
    "mov dl, ch" \
    "shl dl, 1" \
    "mov al, [di-7]" \
    "shr al, 1" \
    "and dl, al" /* Where a swapped pair ends; 0 in the first row. */ \
    "mov al, [di-0Ah]" \
    "mov bl, al" \
    "and bl, ch" \
    "mov [di+60h], bl" \
    "mov ah, al" \
    "shr al, 1" \
    "or al, ah" \
    "shl bl, 1" \
    "or al, bl" \
    "mov cl, [di-9]" \
    "mov ah, cl" \
    "and ah, ch" \
    "or al, ah" \
    "test dl, dl" \
    "je single" \
    "mov ah, [di-74h]" \
    "and ah, dl" \
    "or al, ah" \
    "single: and al, [di+65h]" \
    "mov [di+61h], al" \
    "mov bl, al" \
    "shl al, 1" \
    "or al, cl" \
    "shr cl, 1" \
    "or al, cl" \
    "mov ah, [di-8]" \
    "and ah, ch" \
    "or al, ah" \
    "test dl, dl" \
    "je double" \
    "mov ah, [di-73h]" \
    "and ah, dl" \
    "or al, ah" \
    "double: and al, [di+66h]" \
    "mov [di+62h], al" \
    "or al, bl" \
    "je dead" \
    "test dh, dh" \
    "js at_end" \
    "jmp letter" \
    "at_end:" \
    "test al, [di+67h]" \
    "jne done" \
    "jmp capitals" \
    "dead: mov dl, [di+69h]" \
    "mov ah, ds:[bp+2]" \
    "test dh, dh" \
    "js passed" \
    "pass: lods byte ptr es:[si]" \
    "test al, al" \
    "jns pass" \
    "passed: and ah, 30h" \
    "cmp ah, 30h" \
    "jne following" \
    "add si, 3" \
    "following: cmp si, ds:[bp]" \
    "jae none" \
    "lods byte ptr es:[si]" \
    "mov ah, al" \
    "cmp al, 0FFh" \
    "je none_back" \
    "test al, al" \
    "js passed" \
    "and al, 15" \
    "cmp al, dl" \
    "jae pass" \
    "dec si" \
    "jmp record" \
    "none_back: dec si" \
    "none: xor di, di" \
    "done: mov ds:[bp+0AC8h], di" \
    "pop bp" \
    "pop ds" \
    __parm [__es __si] [__dx __di] __value [__si] __modify __exact [__ax __bx __cx __dx __si __di];

static unsigned search_block(Search *search, const uint8_t *page, unsigned place, Row **found) {
    const unsigned start = FP_OFF(page);
    unsigned behind;
    search->end = (uint16_t)(start + WORDS_BLOCK);
    behind = search_quickly(page + place, search);
    *found = search->found ? (Row *)MK_FP(FP_SEG(search), search->found) : NULL;
    return behind - start;
}
#else
static unsigned search_block(Search *search, const uint8_t *page, unsigned place, Row **found) {
    unsigned dead = 0; /* Words that share this many letters with the last one are passed. 0: none. */
    *found = NULL;
    while (place < WORDS_BLOCK && page[place] != WORD_END) {
        const unsigned flags = page[place++];
        if (!(flags & WORD_AGAIN)) {
            if (dead && (flags & 15) >= dead) {
                do if (place >= WORDS_BLOCK) return WORDS_BLOCK + 1; while (!(page[place++] & 0x80));
            } else {
                Row *row = &search->rows[flags & 15];
                unsigned now = 0;
                dead = 0;
                search->flags = (uint8_t)flags;
                if ((flags & 15) < search->lowest) search->lowest = (uint8_t)(flags & 15);
                do {
                    const Row *const before = row++;
                    unsigned number, swapped;
                    if (place >= WORDS_BLOCK) return WORDS_BLOCK + 1;
                    row->letter = page[place++];
                    row->same = row->same_as[row->letter & 0x5F];
                    swapped = (row->same << 1) & (before->same >> 1); /* Where a swapped pair ends; 0 in the first row. */
                    row->with[0] = before->with[0] & row->same;
                    for (number = 1; number <= 2; ++number) {
                        const unsigned old = before->with[number - 1];
                        now = old | (old >> 1) | (row->with[number - 1] << 1) | (before->with[number] & row->same);
                        if (swapped) now |= row[-2].with[number - 1] & swapped;
                        row->with[number] = (uint8_t)(now & row->columns[number]);
                    }
                    now = row->with[1] | row->with[2];
                } while (now && !(row->letter & 0x80));
                if (!now) {
                    dead = row->number;
                    if (!(row->letter & 0x80)) do if (place >= WORDS_BLOCK) return WORDS_BLOCK + 1; while (!(page[place++] & 0x80));
                } else if (now & row->whole) { *found = row; return place; }
            }
        }
        if ((flags & 0x30) == FORM_MIXED << 4) place += 3;
    }
    return place;
}
#endif

/* Lowers a cost. A macro, because it is in the innermost loop. */
#define LOWER(cost, before, added) { const unsigned sum = (before) + (added); if (sum < (cost)) (cost) = sum; }

/* Extends one prefix row, keeping separate costs for zero, one and two mistakes. With `limit` mistakes a beginning of `row` letters can only
   stand for one that is at most `limit` letters longer or shorter, so only those columns count; the one on each side is made unreachable. */
static void extend_row(SuggestWork *work, unsigned row) {
    enum { CELLS = 3 };
    const unsigned limit = work->limit;
    const char *const candidate = work->walk.letters, *const typed = work->small;
    const char letter = candidate[row - 1], letter_before = row > 1 ? candidate[row - 2] : 0;
    const unsigned insertion = letter == '\'' ? APOSTROPHE_COST : letter == letter_before ? DOUBLE_COST : GAP_COST;
    unsigned column = row > limit ? row - limit : 0, last = row + limit, edits;
    uint16_t *cell = work->rows[row][column];
    const uint16_t *above = work->rows[row - 1][column]; /* The same column, one letter less of the candidate. */
    const uint16_t *two_above = row > 1 ? work->rows[row - 2][column] : NULL;
    if (column) for (edits = 0; edits <= limit; ++edits) cell[(int)edits - CELLS] = INFINITE_COST;
    if (last > work->length) last = work->length;
    else if (last < work->length) for (edits = 0; edits <= limit; ++edits) work->rows[row][last + 1][edits] = INFINITE_COST;
    for (; column <= last; ++column) {
        const char wanted = column ? typed[column - 1] : 0, wanted_before = column > 1 ? typed[column - 2] : 0;
        const unsigned deletion = wanted == '\'' ? APOSTROPHE_COST : wanted == wanted_before ? DOUBLE_COST : GAP_COST;
        const int is_swap = two_above && wanted_before && letter == wanted_before && letter_before == wanted;
        for (edits = 0; edits <= limit; ++edits) {
            unsigned cost = column && letter == wanted ? above[(int)edits - CELLS] : INFINITE_COST;
            if (edits) {
                LOWER(cost, above[edits - 1], insertion)
                if (column) {
                    LOWER(cost, cell[(int)edits - 1 - CELLS], deletion)
                    if (letter != wanted) LOWER(cost, above[(int)edits - 1 - CELLS], EDIT_COST)
                }
                if (is_swap) LOWER(cost, two_above[(int)edits - 1 - 2 * CELLS], SWAP_COST)
            }
            if (cost > INFINITE_COST) cost = INFINITE_COST;
            cell[edits] = (uint16_t)cost;
        }
        cell += CELLS;
        above += CELLS;
        if (two_above) two_above += CELLS;
    }
}

/* Offers a word that the quick search found, with its cost, and its other forms, whose records follow. Returns the place behind them, or 0 for a
   damaged block. */
static unsigned offer_found(SuggestWork *work, const uint8_t *page, unsigned place, const Row *last) {
    const unsigned length = last->number;
    unsigned flags = work->search.flags, edits, number, best = INFINITE_COST;
    for (number = 0; number < length; ++number) work->walk.letters[number] = (char)(work->search.rows[number + 1].letter & 0x7F);
    work->walk.letters[length] = 0;
    work->walk.length = (uint8_t)length;
    if (work->scored > work->search.lowest) work->scored = work->search.lowest;
    while (work->scored < length) extend_row(work, ++work->scored);
    work->search.lowest = LONGEST_WORD;
    for (edits = 0; edits <= work->limit; ++edits)
        if (work->rows[length][work->length][edits] < best) best = work->rows[length][work->length][edits];
    for (;;) {
        const unsigned capitals = place;
        if ((flags & 0x30) == FORM_MIXED << 4) place += 3;
        if (place > WORDS_BLOCK || words_details(&work->walk, flags, page + capitals) < 0) return 0;
        if (best < INFINITE_COST) offer_word(work, &work->walk, best, 0);
        if (place == WORDS_BLOCK || page[place] == WORD_END || !(page[place] & WORD_AGAIN)) return place;
        flags = page[place++];
    }
}

/* Searches all words with the typed one's first letter. */
static int walk_initial(SuggestWork *work) {
    start_rows(work);
    work->search.lowest = LONGEST_WORD;
    words_begin(work->words, &work->walk, work->small, 1);
    for (;;) {
        const uint8_t *page;
        unsigned place;
        int result;
        if (stopped(work)) return 1;
        result = words_block(work->words, &work->walk, &page);
        if (result <= 0) return result < 0 ? WORD_UNREADABLE : 1;
        place = work->walk.place;
        if (!place && (page[1] & 0x7F) > (unsigned char)work->small[0]) return 1; /* A block's first word is all there. */
        while (place < WORDS_BLOCK) {
            Row *found;
            place = search_block(&work->search, page, place, &found);
            if (place > WORDS_BLOCK) return WORD_UNREADABLE;
            if (!found) break;
            if ((work->search.rows[1].letter & 0x7F) != work->small[0]) return 1;
            place = offer_found(work, page, place, found);
            if (!place) return WORD_UNREADABLE;
        }
        ++work->walk.block;
        work->walk.place = 0;
    }
}

/* Visits only exact forms at a seek target, optionally remembering the first part of a split. */
static int exact_probe(SuggestWork *work, unsigned cost, int save_left) {
    int result, found = 0;
    if (stopped(work)) return 0;
    result = words_find(work->words, work->probe, strlen(work->probe)); /* Quicker, and nearly all of them aren't there. */
    if (result == WORD_UNREADABLE || result == WORD_UNKNOWN) return result;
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
