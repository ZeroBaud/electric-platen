/* Looks up spelling records on disk, retaining only their small block index. */
#include "words.h"
#include "store.h"
#include "memory.h"
#include <string.h>
#ifdef __WATCOMC__
#include <i86.h>
#endif

struct Words {
    int file;
    uint16_t blocks;
    uint32_t first_block;
    uint8_t *keys;
    char language[WORDS_NAME];
};

/* The high place bit marks the first result of a walk; all bits set mark a failed seek. */
enum { FIRST_RESULT = 0x400, BAD_PLACE = 0x7FF };

/* Reads a number whose low byte comes first. */
static uint32_t get_number(const uint8_t *bytes, unsigned count) {
    uint32_t value = 0;
    unsigned shift = 0;
    while (count--) { value |= (uint32_t)*bytes++ << shift; shift += 8; }
    return value;
}

/* Recognizes the small letters permitted in a packed spelling. */
static int is_letter(unsigned letter) { return letter == '\'' || (letter >= 'a' && letter <= 'z'); }

/* Gives back the file and both allocations, also after an unfinished open. */
void words_close(Words *words) {
    if (!words) return;
    store_release_file(words->file);
    memory_free(words->keys);
    memory_free(words);
}

/* Opens a list after checking its header, exact size, key order and zero padding. */
Words *words_open(const char *path, const char **problem) {
    uint32_t size, key_bytes, first_block, records;
    size_t available;
    const uint8_t *page;
    Words *words;
    char language[WORDS_NAME];
    unsigned number, blocks, ended = 0;
    int file = store_open_file(path, &size);
    if (problem) *problem = "The word list cannot be read.";
    if (file < 0) return NULL;
    page = size >= WORDS_BLOCK ? store_view(file, 0, &available) : NULL;
    if (!page || available < WORDS_BLOCK) { store_release_file(file); return NULL; }
    blocks = (unsigned)get_number(page + 8, 2);
    records = get_number(page + 12, 4);
    key_bytes = ((uint32_t)blocks * WORD_KEY + WORDS_BLOCK - 1) / WORDS_BLOCK * WORDS_BLOCK;
    first_block = WORDS_BLOCK + key_bytes;
    if (memcmp(page, "EPWORDS1", 8) || page[10] || page[11] || size != first_block + (uint32_t)blocks * WORDS_BLOCK ||
        (!blocks && records) || (blocks && (records < blocks || records > (uint32_t)blocks * WORDS_BLOCK))) goto bad_header;
    for (number = 16; number < WORDS_BLOCK; ++number) {
        if (number >= 16 + WORDS_NAME || ended) { if (page[number]) goto bad_header; }
        else if (!page[number]) ended = 1;
    }
    if (!ended) goto bad_header;
    memcpy(language, page + 16, WORDS_NAME);
    words = memory_resize(NULL, sizeof(*words));
    if (!words) goto no_memory;
    words->file = file;
    words->blocks = (uint16_t)blocks;
    words->first_block = first_block;
    words->keys = NULL;
    memcpy(words->language, language, WORDS_NAME);
#if SIZE_MAX < UINT32_MAX
    if ((uint32_t)blocks * WORD_KEY > SIZE_MAX) { words_close(words); goto memory_problem; }
#endif
    if (blocks) {
        words->keys = memory_resize(NULL, (size_t)blocks * WORD_KEY);
        if (!words->keys) { words_close(words); goto memory_problem; }
        if (!store_read(file, WORDS_BLOCK, words->keys, (size_t)blocks * WORD_KEY)) { words_close(words); return NULL; }
    }
    for (number = 0; number < blocks; ++number) {
        unsigned letter;
        const uint8_t *key = words->keys + (size_t)number * WORD_KEY;
        ended = 0;
        for (letter = 0; letter < WORD_KEY; ++letter) {
            if (!key[letter]) ended = 1;
            else if (ended || !is_letter(key[letter])) goto bad_keys;
        }
        if (!key[0] || (number && memcmp(key - WORD_KEY, key, WORD_KEY) > 0)) goto bad_keys;
    }
    if (key_bytes > (uint32_t)blocks * WORD_KEY) {
        uint32_t place = WORDS_BLOCK + (uint32_t)blocks * WORD_KEY;
        page = store_view(file, place, &available);
        if (!page || available < key_bytes - (uint32_t)blocks * WORD_KEY) { words_close(words); return NULL; }
        for (number = 0; number < available; ++number) if (page[number]) goto bad_keys;
    }
    if (problem) *problem = NULL;
    return words;
bad_keys:
    words_close(words);
    if (problem) *problem = "The word list has a damaged block index.";
    return NULL;
bad_header:
    store_release_file(file);
    if (problem) *problem = "The word list has a damaged header or the wrong size.";
    return NULL;
no_memory:
    store_release_file(file);
memory_problem:
    if (problem) *problem = "There is not enough memory to open the word list.";
    return NULL;
}

/* Gives the language name kept in the validated header. */
const char *words_language(const Words *words) { return words ? words->language : ""; }

/* Compares a small-letter word with a possibly shorter beginning. */
static int compare_word(const char *letters, size_t length, const char *wanted, size_t wanted_length) {
    size_t common = length < wanted_length ? length : wanted_length;
    int order = memcmp(letters, wanted, common);
    if (order) return order;
    return length < wanted_length ? -1 : length != wanted_length;
}

/* Finds the last strictly smaller key, so equal keys in earlier blocks are not missed. */
static uint16_t starting_block(const Words *words, const char *start, size_t length) {
    uint8_t key[WORD_KEY] = {0};
    uint16_t low = 0, high = words->blocks;
    memcpy(key, start, length < WORD_KEY ? length : WORD_KEY);
    while (low < high) {
        uint16_t middle = (uint16_t)(low + (high - low) / 2);
        if (memcmp(words->keys + (size_t)middle * WORD_KEY, key, WORD_KEY) < 0) low = (uint16_t)(middle + 1);
        else high = middle;
    }
    return low ? (uint16_t)(low - 1) : 0;
}

/* Decodes one record directly into the walk, or checks the block's remaining padding. */
static int read_record(const Words *words, WordWalk *walk, const uint8_t *page) {
    unsigned place = walk->place, first = !place, flags, prefix, length, shared, number, form;
    unsigned previous_length = walk->length, previous_form = walk->form;
    uint32_t capitals = 0, letter_bits = 0, previous_capitals = walk->capitals;
    int order = 0, again;
    if (place > WORDS_BLOCK || previous_length > LONGEST_WORD) return WORD_UNREADABLE;
    if (place == WORDS_BLOCK || page[place] == WORD_END) {
        if (first) return WORD_UNREADABLE;
        while (place < WORDS_BLOCK) if (page[place++] != WORD_END) return WORD_UNREADABLE;
        return 0;
    }
    flags = page[place++];
    prefix = flags & 15;
    form = (flags >> 4) & 3;
    again = flags & WORD_AGAIN;
    if ((first && (prefix || again)) || prefix > previous_length || (again && prefix)) return WORD_UNREADABLE;
    shared = again ? previous_length : prefix;
    length = again ? previous_length : prefix;
    if (!again) {
        unsigned letter;
        do {
            if (place == WORDS_BLOCK || length == LONGEST_WORD) return WORD_UNREADABLE;
            letter = page[place++];
            if (!is_letter(letter & 0x7F)) return WORD_UNREADABLE;
            if (!order && length < previous_length) order = (int)(letter & 0x7F) - (unsigned char)walk->letters[length];
            if (shared == length && length < previous_length && walk->letters[length] == (char)(letter & 0x7F)) ++shared;
            walk->letters[length++] = (char)(letter & 0x7F);
        } while (!(letter & 0x80));
        if (!order) order = length < previous_length ? -1 : length != previous_length;
        if (previous_length && order <= 0) return WORD_UNREADABLE;
    }
    if (!length) return WORD_UNREADABLE;
    walk->letters[length] = 0;
    if (form == FORM_MIXED || form == FORM_ALL_CAPITALS)
        for (number = 0; number < length; ++number) if (walk->letters[number] != '\'') letter_bits |= (uint32_t)1 << number;
    if (form == FORM_MIXED) {
        if (WORDS_BLOCK - place < 3) return WORD_UNREADABLE;
        capitals = get_number(page + place, 3);
        place += 3;
        if ((capitals & ~letter_bits) || !capitals || capitals == 1 || capitals == letter_bits) return WORD_UNREADABLE;
    } else if (form == FORM_CAPITAL) {
        if (walk->letters[0] == '\'') return WORD_UNREADABLE;
        capitals = 1;
    } else if (form == FORM_ALL_CAPITALS) {
        if (!letter_bits || letter_bits == 1) return WORD_UNREADABLE;
        capitals = letter_bits;
    }
    if (again && (form < previous_form || (form == previous_form && (form != FORM_MIXED || capitals <= previous_capitals))))
        return WORD_UNREADABLE;
    if (first) {
        const uint8_t *key = words->keys + (size_t)walk->block * WORD_KEY;
        for (number = 0; number < WORD_KEY; ++number)
            if (key[number] != (number < length ? (uint8_t)walk->letters[number] : 0)) return WORD_UNREADABLE;
    }
    walk->place = (uint16_t)place;
    walk->length = (uint8_t)length;
    walk->shared = (uint8_t)shared;
    walk->form = (uint8_t)form;
    walk->capitals = capitals;
    walk->is_common = (flags & WORD_COMMON) != 0;
    return 1;
}

/* Passes the records behind `place` that share at least `depth` letters with the one before, and other forms of the same word. Returns the
   place of the next one or of the block's end, or more than WORDS_BLOCK if the block is damaged. Most of the list goes through here. */
#ifdef __WATCOMC__
extern unsigned pass_quickly(const uint8_t __far *from, unsigned end, unsigned char depth);
#pragma aux pass_quickly = \
    "record: cmp si, bx" \
    "jae done" \
    "lods byte ptr es:[si]" \
    "mov ah, al" \
    "cmp al, 0FFh" \
    "je back" \
    "test al, al" \
    "js capitals" \
    "and al, 15" \
    "cmp al, dl" \
    "jb back" \
    "letter: lods byte ptr es:[si]" \
    "test al, al" \
    "jns letter" \
    "capitals: and ah, 30h" \
    "cmp ah, 30h" \
    "jne record" \
    "add si, 3" \
    "jmp record" \
    "back: dec si" \
    "done:" \
    __parm [__es __si] [__bx] [__dl] __value [__si] __modify __exact [__ax __si];

static unsigned pass_records(const uint8_t *page, unsigned place, unsigned depth) {
    const unsigned start = FP_OFF(page);
    return pass_quickly(page + place, start + WORDS_BLOCK, (unsigned char)depth) - start;
}
#else
static unsigned pass_records(const uint8_t *page, unsigned place, unsigned depth) {
    while (place < WORDS_BLOCK && page[place] != WORD_END) {
        const unsigned flags = page[place];
        if (!(flags & WORD_AGAIN)) {
            if ((flags & 15) < depth) break;
            do if (++place >= WORDS_BLOCK) return WORDS_BLOCK + 1; while (!(page[place] & 0x80));
        }
        ++place;
        if ((flags & 0x30) == FORM_MIXED << 4) place += 3;
    }
    return place;
}
#endif

/* Advances one record, fetching a page only while its store pointer is valid. */
int words_next(Words *words, WordWalk *walk) {
    int first_result = (walk->place & FIRST_RESULT) != 0;
    if (!words || walk->place == BAD_PLACE) return WORD_UNREADABLE;
    walk->place &= (uint16_t)~FIRST_RESULT;
    while (walk->block < words->blocks) {
        size_t available;
        const uint8_t *page = store_view(words->file, words->first_block + (uint32_t)walk->block * WORDS_BLOCK, &available);
        int result;
        if (!page || available < WORDS_BLOCK) { walk->place = BAD_PLACE; return WORD_UNREADABLE; }
        result = read_record(words, walk, page);
        if (result) {
            if (result < 0) walk->place = BAD_PLACE;
            else if (first_result) walk->shared = 0;
            return result;
        }
        ++walk->block;
        walk->place = 0;
    }
    return 0;
}

/* Gives the page of a walk's block. */
int words_block(Words *words, WordWalk *walk, const uint8_t **page) {
    size_t available;
    if (!words || walk->place == BAD_PLACE) return WORD_UNREADABLE;
    if (walk->block >= words->blocks) return 0;
    walk->place &= (uint16_t)~FIRST_RESULT;
    *page = store_view(words->file, words->first_block + (uint32_t)walk->block * WORDS_BLOCK, &available);
    return *page && available >= WORDS_BLOCK ? 1 : WORD_UNREADABLE;
}

/* Tests the letters and works the capitals out. */
int words_details(WordWalk *walk, unsigned flags, const uint8_t *capitals) {
    uint32_t letter_bits = 0, bit = 1;
    unsigned number;
    const unsigned form = (flags >> 4) & 3;
    for (number = 0; number < walk->length; ++number, bit <<= 1) {
        if (!is_letter((unsigned char)walk->letters[number])) return WORD_UNREADABLE;
        if (walk->letters[number] != '\'') letter_bits |= bit;
    }
    walk->capitals = form == FORM_SMALL ? 0 : form == FORM_CAPITAL ? 1 : form == FORM_MIXED ? get_number(capitals, 3) : letter_bits;
    if (walk->capitals & ~letter_bits) return WORD_UNREADABLE;
    walk->form = (uint8_t)form;
    walk->is_common = (flags & WORD_COMMON) != 0;
    return 1;
}

/* Seeks without losing the previous spelling needed to decode the first returned record. */
void words_begin(Words *words, WordWalk *walk, const char *start, size_t length) {
    WordWalk before;
    int result;
    memset(walk, 0, sizeof(*walk));
    if (!words) { walk->place = BAD_PLACE; return; }
    walk->block = starting_block(words, start, length);
    for (;;) {
        before = *walk;
        result = words_next(words, walk);
        if (result <= 0) return;
        if (compare_word(walk->letters, walk->length, start, length) >= 0) {
            *walk = before;
            walk->place |= FIRST_RESULT;
            return;
        }
    }
}

/* Passes the letters of a record. Returns the place behind them, or 0 if they don't end in this block. */
static unsigned pass_letters(const uint8_t *page, unsigned place) {
    const uint8_t *letter = page + place;
    const uint8_t *const end = page + WORDS_BLOCK;
    while (letter < end) if (*letter++ & 0x80) return (unsigned)(letter - page);
    return 0;
}

/* Compares a record's form with the capitals that are wanted. `bits` has one for each letter that can be a capital. */
static int form_fits(unsigned form, uint32_t mixed, uint32_t capitals, uint32_t bits) {
    const uint32_t stored = form == FORM_MIXED ? mixed : form == FORM_ALL_CAPITALS ? bits : form == FORM_CAPITAL;
    return capitals == stored || (bits && capitals == bits) || (form == FORM_SMALL && capitals == 1);
}

/* Looks for a spelling in all its forms, without unpacking the words on the way. `matched` letters of the wanted word are also those of the
   word before, which comes earlier in the alphabet: a word that shares more with it does too, and one that shares less comes later than both. */
static int find_spelling(Words *words, const char *word, size_t length) {
    char small[LONGEST_WORD + 1];
    uint32_t capitals = 0, letter_bits = 0, bit = 1;
    size_t number;
    uint16_t block;
    int found = WORD_UNKNOWN, is_same = 0;
    if (!length || length > LONGEST_WORD) return WORD_UNKNOWN;
    for (number = 0; number < length; ++number, bit <<= 1) {
        unsigned char letter = (unsigned char)word[number];
        if (letter != '\'') letter_bits |= bit;
        if (letter >= 'A' && letter <= 'Z') { capitals |= bit; letter += 'a' - 'A'; }
        small[number] = (char)letter;
    }
    small[length] = 0; /* Less than any letter: a longer word comes later. */
    for (block = starting_block(words, small, length); block < words->blocks; ++block) {
        size_t available;
        const uint8_t *page = store_view(words->file, words->first_block + (uint32_t)block * WORDS_BLOCK, &available);
        unsigned place = 0, matched = 0;
        if (!page || available < WORDS_BLOCK || (*page & (WORD_AGAIN | 15))) return WORD_UNREADABLE;
        for (;;) {
            unsigned flags, form;
            /* A word that shares more with the one before than that does with the wanted one comes before the wanted one too. */
            if (place && !is_same && matched < 15) place = pass_records(page, place, matched + 1);
            if (place > WORDS_BLOCK) return WORD_UNREADABLE;
            if (place == WORDS_BLOCK || page[place] == WORD_END) break;
            flags = page[place++];
            form = (flags >> 4) & 3;
            if (!(flags & WORD_AGAIN)) {
                unsigned same = flags & 15;
                if (is_same) return found;
                if (same < matched && same < 15) return found;
                if (same <= matched) { /* A count of 15 may stand for more; the letters behind it are all there. */
                    unsigned letter = 0;
                    int ended = 0;
                    while (!ended && place < WORDS_BLOCK) {
                        letter = page[place];
                        if ((letter & 0x7F) != (unsigned char)small[same]) break;
                        ++place; ++same;
                        ended = (letter & 0x80) != 0;
                    }
                    matched = same;
                    if (ended) is_same = same == length;
                    else if (place == WORDS_BLOCK) return WORD_UNREADABLE;
                    else if ((letter & 0x7F) > (unsigned char)small[same]) return found;
                    else place = pass_letters(page, place);
                } else place = pass_letters(page, place);
                if (!place) return WORD_UNREADABLE;
            }
            if (form == FORM_MIXED && WORDS_BLOCK - place < 3) return WORD_UNREADABLE;
            if (is_same) {
                if (form_fits(form, form == FORM_MIXED ? get_number(page + place, 3) : 0, capitals, letter_bits)) return WORD_KNOWN;
                found = WORD_WRONG_CAPITALS;
            }
            if (form == FORM_MIXED) place += 3;
        }
        if (!place) return WORD_UNREADABLE;
    }
    return found;
}

/* Checks the written form, then the two possessive endings supplied by the interface. */
int words_find(Words *words, const char *word, size_t length) {
    size_t number;
    int result, found = WORD_UNKNOWN;
    if (!words) return WORD_UNREADABLE;
    if (!length || length > LONGEST_WORD + 2) return WORD_UNKNOWN;
    for (number = 0; number < length; ++number) {
        unsigned char letter = (unsigned char)word[number];
        if (letter >= 'A' && letter <= 'Z') letter += 'a' - 'A';
        if (!is_letter(letter)) return WORD_UNKNOWN;
    }
    for (;;) {
        result = find_spelling(words, word, length);
        if (result == WORD_KNOWN || result == WORD_UNREADABLE) return result;
        if (result == WORD_WRONG_CAPITALS) found = result;
        if (length > 2 && word[length - 2] == '\'' && (word[length - 1] == 's' || word[length - 1] == 'S')) length -= 2;
        else if (length > 1 && word[length - 1] == '\'' && (word[length - 2] == 's' || word[length - 2] == 'S')) --length;
        else return found;
    }
}
