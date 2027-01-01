/* Streaming spelling, session choices and the user's editable UTF-8 word list. */
#include "spelling.h"
#include "codepage.h"
#include "memory.h"
#include "files.h"
#include <errno.h>
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { CACHE_SLOTS = 1024, OWN_LIMIT = 16384, READ_ROOM = 128 };
#define BLOCK_LIMIT ((size_t)32768u)
/* Byte classes distinguish word contents, ignored hyphens and permissible repetition separators. */
enum { OTHER, LETTER, UNFOLDABLE, DIGIT, APOSTROPHE, SOFT, BLANK };

/* One copied stretch stays valid while the dictionary uses the store. Rebuilt on every call. */
typedef struct {
    TextReader reader;
    uint32_t from;
    unsigned count;
    uint8_t bytes[READ_ROOM];
    uint8_t kinds[256], plain[256];
    int failed;
    Suggestions suggestions; /* Temporary output from suggest(), too large for the DOS stack. */
} Reading;

/* Packed own records are original UTF-8 NUL, sorted by normalized spelling.
   Ignore records are spelling NUL; change records are spelling NUL replacement NUL. */
struct Spelling {
    Words *list;
    Reading *reading;
    uint32_t *cache; /* The hashes of words found known lately, each in the slot that it gives itself or the one beside that; 0 is an empty one. */
    char *own, *ignored, *changes, *path;
    size_t own_size, ignored_size, changes_size;
    uint8_t own_initials[32]; /* 1 for each first letter of an own word, by its last five bits. Most words of a text needn't be compared. */
    uint32_t examined, lookups;
};

/* Gives an ASCII accent stand-in, preserving capitals, or zero for letters without one. */
static int plain_letter(uint32_t letter) {
    static const char latin[] = "AAAAAA\0CEEEEIIII\0NOOOOO\0\0UUUUY\0\0aaaaaa\0ceeeeiiii\0nooooo\0\0uuuuy\0y";
    if ((letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z')) return (int)letter;
    if (letter >= 0xC0 && letter <= 0xFF) return latin[letter - 0xC0];
    if (letter == 0x131) return 'i';
    return 0;
}

/* Folds ASCII capitals without depending on the host locale. */
static int small_letter(int letter) { return letter >= 'A' && letter <= 'Z' ? letter + 32 : letter; }

/* Recognizes letters present in the supported document pages, including uncheckable letters. */
static int unicode_letter(uint32_t letter) {
    return plain_letter(letter) || (letter >= 0xC0 && letter <= 0xFF && letter != 0xD7 && letter != 0xF7) ||
        (letter >= 0x391 && letter <= 0x3C9) || letter == 0xB5 || letter == 0x192 || letter == 0xAA || letter == 0xBA || letter == 0x207F;
}

/* Decodes strict UTF-8, leaving the pointer just after one character; zero signals invalid input. */
static uint32_t utf8_letter(const char **text) {
    const unsigned char *bytes = (const unsigned char *)*text;
    uint32_t letter;
    unsigned left, first = *bytes++;
    if (first < 128) { *text = (const char *)bytes; return first; }
    if (first >= 0xC2 && first <= 0xDF) { left = 1; letter = first & 31; }
    else if (first >= 0xE0 && first <= 0xEF) { left = 2; letter = first & 15; }
    else if (first >= 0xF0 && first <= 0xF4) { left = 3; letter = first & 7; }
    else return 0;
    while (left--) {
        unsigned next = *bytes++;
        if (next < 0x80 || next > 0xBF) return 0;
        letter = (letter << 6) | (next & 63);
    }
    if ((first >= 0xE0 && letter < 0x800) || (first >= 0xF0 && letter < 0x10000) ||
        (letter >= 0xD800 && letter <= 0xDFFF) || letter > 0x10FFFF) return 0;
    *text = (const char *)bytes;
    return letter;
}

/* Converts a caller's single word to the dictionary alphabet, accepting internal apostrophes only. */
static int normalize(const char *text, char *plain) {
    unsigned used = 0;
    int previous_letter = 0;
    while (*text) {
        uint32_t letter = utf8_letter(&text);
        int folded = plain_letter(letter);
        if (!folded && (letter == '\'' || letter == 0x2019) && previous_letter && *text) folded = '\'';
        if (!folded || used == LONGEST_WORD) return 0;
        plain[used++] = (char)folded;
        previous_letter = folded != '\'';
    }
    plain[used] = 0;
    return used && previous_letter;
}

/* Compares spellings without capitals. */
static int same_small(const char *first, const char *second) {
    while (*first && small_letter((unsigned char)*first) == small_letter((unsigned char)*second)) { ++first; ++second; }
    return !*first && !*second;
}

/* Allocates an enlarged packed block without exceeding a DOS segment or losing the old block. */
static int grow_block(char **block, size_t used, size_t extra, size_t limit) {
    char *larger;
    if (extra > limit - used) return 0;
    larger = memory_resize(*block, used + extra);
    if (!larger) return 0;
    *block = larger;
    return 1;
}

/* Inserts an own word in its sorted packed block, retaining its UTF-8 spelling for suggestions. */
static int own_insert(Spelling *spelling, const char *plain, const char *written) {
    char existing[LONGEST_WORD + 1];
    size_t place = 0, extra = strlen(written) + 1;
    while (place < spelling->own_size) {
        int order;
        normalize(spelling->own + place, existing);
        order = strcmp(existing, plain);
        if (!order) return 1;
        if (order > 0) break;
        place += strlen(spelling->own + place) + 1;
    }
    if (!grow_block(&spelling->own, spelling->own_size, extra, OWN_LIMIT)) return 0;
    memmove(spelling->own + place + extra, spelling->own + place, spelling->own_size - place);
    strcpy(spelling->own + place, written);
    spelling->own_size += extra;
    spelling->own_initials[plain[0] & 31] = 1;
    return 1;
}

/* Imports trimmed lines with bounded stack space. A line that isn't one word is passed over and stays in the file; too large a file is refused. */
static int read_own(Spelling *spelling, const char **problem) {
    char line[SPELLING_TEXT_ROOM], plain[LONGEST_WORD + 1];
    unsigned used = 0;
    int is_bad = 0, trailing_space = 0; /* `is_bad`: the rest of this line doesn't matter. */
    uint32_t total = 0;
    int file, got = 0;
    unsigned position = 0, available = 0;
    char byte;
    if (!spelling->path) return 1;
    file = open(spelling->path, O_RDONLY | O_BINARY);
    if (file < 0) return errno == ENOENT;
    for (;;) {
        if (position == available) {
            got = read(file, spelling->reading->bytes, READ_ROOM);
            if (got < 0) break;
            position = 0; available = (unsigned)got;
        }
        got = position < available;
        byte = got ? (char)spelling->reading->bytes[position++] : 0;
        if (!got || byte == '\r' || byte == '\n') {
            const char *start = line;
            line[used] = 0;
            if (!strncmp(line, "\xEF\xBB\xBF", 3)) start += 3; /* The mark that some editors put before UTF-8 text. */
            if (*start && !is_bad && normalize(start, plain) && !own_insert(spelling, plain, start)) break;
            used = 0; trailing_space = 0; is_bad = 0;
            if (!got) return close(file) == 0;
        } else if (byte == ' ' || byte == '\t') {
            if (used) trailing_space = 1;
        } else {
            if (!byte || trailing_space || used == sizeof(line) - 1) is_bad = 1;
            else line[used++] = byte;
        }
        if (++total > OWN_LIMIT) {
            if (problem) *problem = "The file of your own words is larger than 16 KB.";
            break;
        }
    }
    close(file);
    return 0;
}

/* Releases even a partially opened session. */
void spelling_close(Spelling *spelling) {
    if (!spelling) return;
    words_close(spelling->list);
    memory_free(spelling->reading); memory_free(spelling->cache); memory_free(spelling->own);
    memory_free(spelling->ignored); memory_free(spelling->changes); memory_free(spelling->path); memory_free(spelling);
}

/* Opens the disk list and allocates the fixed cache and reusable streaming workspace. */
Spelling *spelling_open(const char *list_path, const char *own_words_path, const char **problem) {
    Spelling *spelling = memory_resize(NULL, sizeof(*spelling));
    if (problem) *problem = "There is not enough memory for Spelling.";
    if (!spelling) return NULL;
    memset(spelling, 0, sizeof(*spelling));
    spelling->list = words_open(list_path, problem);
    if (!spelling->list) { spelling_close(spelling); return NULL; }
    if (problem) *problem = "There is not enough memory for Spelling.";
    spelling->reading = memory_resize(NULL, sizeof(*spelling->reading));
    spelling->cache = memory_resize(NULL, CACHE_SLOTS * sizeof(*spelling->cache));
    if (own_words_path && strlen(own_words_path) < BLOCK_LIMIT) {
        spelling->path = memory_resize(NULL, strlen(own_words_path) + 1);
        if (spelling->path) strcpy(spelling->path, own_words_path);
    }
    if (!spelling->reading || !spelling->cache || (own_words_path && !spelling->path)) {
        spelling_close(spelling); return NULL;
    }
    memset(spelling->cache, 0, CACHE_SLOTS * sizeof(*spelling->cache));
    memset(spelling->reading, 0, sizeof(*spelling->reading));
    if (problem) *problem = "Your own words can't be read, or don't fit in 16 KB.";
    if (!read_own(spelling, problem)) { spelling_close(spelling); return NULL; }
    if (problem) *problem = NULL;
    return spelling;
}

/* Builds the byte alphabet on the heap and starts a fresh reader for the current document. */
static void reading_begin(Reading *reading, const Document *document) {
    unsigned byte;
    reader_begin(&reading->reader, document, 0);
    reading->count = 0; reading->failed = 0;
    for (byte = 0; byte < 256; ++byte) {
        uint32_t letter = letter_from_byte((uint8_t)byte, document->code_page);
        int plain = plain_letter(letter), kind = OTHER;
        if (unicode_letter(letter)) kind = plain ? LETTER : UNFOLDABLE;
        if ((letter >= '0' && letter <= '9') || letter == 0xB2 || letter == 0xB3 || letter == 0xB9) kind = DIGIT;
        if (letter == '\'' || letter == 0x2019) kind = APOSTROPHE;
        if (letter == ' ' || letter == 0xA0 || byte == LETTER_TAB || byte == LETTER_NEW_LINE) kind = BLANK;
        if (byte == LETTER_SOFT_HYPHEN || letter == 0xAD) kind = SOFT;
        if (byte < 32 && kind != SOFT && kind != BLANK) kind = OTHER;
        reading->plain[byte] = (uint8_t)plain;
        reading->kinds[byte] = (uint8_t)kind;
    }
}

/* Gives the byte of a place that isn't at hand, and copies those around it. Dictionary accesses can never invalidate the copies. */
static int fetch_byte(Reading *reading, uint32_t place) {
    unsigned available;
    const uint8_t *bytes;
    if (place >= reading->reader.document->length) return -1;
    reading->from = place / READ_ROOM * READ_ROOM;
    bytes = text_run(&reading->reader, reading->from, &available);
    if (!bytes) { reading->failed = 1; reading->count = 0; return -1; }
    if (available > READ_ROOM) available = READ_ROOM;
    memcpy(reading->bytes, bytes, available); reading->count = available;
    if (place - reading->from >= available) {
        reading->from = place;
        bytes = text_run(&reading->reader, place, &available);
        if (!bytes) { reading->failed = 1; reading->count = 0; return -1; }
        if (available > READ_ROOM) available = READ_ROOM;
        memcpy(reading->bytes, bytes, available); reading->count = available;
    }
    return reading->bytes[(unsigned)(place - reading->from)];
}

/* Gives the byte of a place, or -1. */
static int read_byte(Reading *reading, uint32_t place) {
    const uint32_t at = place - reading->from; /* Huge for a place before the copied ones. */
    return at < reading->count ? reading->bytes[(unsigned)at] : fetch_byte(reading, place);
}

/* The bytes from `place` on that are already at hand, and in `count` how many. They stay good until another place is read. */
static const uint8_t *at_hand(const Reading *reading, uint32_t place, unsigned *count) {
    const uint32_t at = place - reading->from;
    *count = at < reading->count ? reading->count - (unsigned)at : 0;
    return reading->bytes + (*count ? (unsigned)at : 0);
}

/* Gives a character kind, including a safe sentinel at the document ends. */
static int kind_at(Reading *reading, uint32_t place) {
    int byte = read_byte(reading, place);
    return byte < 0 ? OTHER : reading->kinds[byte];
}

/* Letters and digits belong to a candidate; apostrophes only bridge letters. */
static int continues(Reading *reading, uint32_t place) {
    int kind = kind_at(reading, place);
    if (kind == LETTER || kind == UNFOLDABLE || kind == DIGIT || kind == SOFT) return 1;
    if (kind != APOSTROPHE || !place) return 0;
    kind = kind_at(reading, place - 1);
    if (kind != LETTER && kind != UNFOLDABLE) return 0;
    kind = kind_at(reading, place + 1);
    return kind == LETTER || kind == UNFOLDABLE;
}

/* Detects address punctuation immediately beside either end of a candidate. */
static int address_edge(Reading *reading, uint32_t start, uint32_t end) {
    int before = start ? read_byte(reading, start - 1) : -1, after = read_byte(reading, end);
    if (before == '@' || before == '/' || before == '\\' || after == '@' || after == '/' || after == '\\') return 1;
    if (after == ':' && read_byte(reading, end + 1) == '/' && read_byte(reading, end + 2) == '/') return 1;
    if (after == '.' && (kind_at(reading, end + 1) == LETTER || kind_at(reading, end + 1) == UNFOLDABLE)) return 1;
    return before == '.' && start > 1 && (kind_at(reading, start - 2) == LETTER || kind_at(reading, start - 2) == UNFOLDABLE);
}

/* Finds a packed session choice, optionally followed by a replacement. */
static const char *choice(const char *block, size_t size, const char *word, int changes, int initial) {
    size_t place = 0;
    while (place < size) {
        const char *stored = block + place;
        int matches = changes ? !strcmp(stored, word) : same_small(stored, word);
        if (changes && initial) matches = stored[0] >= 'a' && stored[0] <= 'z' &&
            word[0] == stored[0] - 32 && !strcmp(word + 1, stored + 1);
        place += strlen(stored) + 1;
        if (matches) return changes ? block + place : stored;
        if (changes) place += strlen(block + place) + 1;
    }
    return NULL;
}

/* Adds a case-insensitive Ignore All choice. */
int spelling_ignore(Spelling *spelling, const char *word) {
    char plain[LONGEST_WORD + 1];
    size_t extra;
    if (!normalize(word, plain)) return 0;
    if (choice(spelling->ignored, spelling->ignored_size, plain, 0, 0)) return 1;
    extra = strlen(plain) + 1;
    if (!grow_block(&spelling->ignored, spelling->ignored_size, extra, BLOCK_LIMIT)) return 0;
    strcpy(spelling->ignored + spelling->ignored_size, plain); spelling->ignored_size += extra;
    return 1;
}

/* Appends Change All choices; a later choice for the exact same spelling replaces the earlier one. */
int spelling_change_always(Spelling *spelling, const char *word, const char *replacement) {
    char plain[LONGEST_WORD + 1];
    const char *old;
    size_t extra, old_place = 0, old_size = 0;
    if (!normalize(word, plain) || strlen(replacement) >= SPELLING_TEXT_ROOM) return 0;
    { const char *letter = replacement; while (*letter) if (!utf8_letter(&letter)) return 0; }
    old = choice(spelling->changes, spelling->changes_size, plain, 1, 0);
    if (old) {
        old_place = (size_t)(old - spelling->changes) - strlen(plain) - 1;
        old_size = strlen(plain) + strlen(old) + 2;
    }
    extra = strlen(plain) + strlen(replacement) + 2;
    if (!grow_block(&spelling->changes, spelling->changes_size, extra, BLOCK_LIMIT)) return 0;
    if (old_size) {
        memmove(spelling->changes + old_place, spelling->changes + old_place + old_size,
                spelling->changes_size - old_place - old_size);
        spelling->changes_size -= old_size;
    }
    strcpy(spelling->changes + spelling->changes_size, plain);
    strcpy(spelling->changes + spelling->changes_size + strlen(plain) + 1, replacement);
    spelling->changes_size += extra;
    return 1;
}

/* Applies the dictionary's capital rules to one own spelling, including a possessive suffix. */
static int own_matches(const char *stored, const char *word) {
    size_t length = strlen(word), base = strlen(stored), number;
    int all = 1, first = 1, stored_small = 1;
    if (length != base && !(length == base + 2 && word[base] == '\'' && small_letter(word[base + 1]) == 's')) return 0;
    for (number = 0; number < base; ++number) {
        if (small_letter(stored[number]) != small_letter(word[number])) return 0;
        if (word[number] >= 'a' && word[number] <= 'z') all = 0;
        if (stored[number] >= 'A' && stored[number] <= 'Z') stored_small = 0;
        if (word[number] != (number ? stored[number] : small_letter(stored[number]) - 32)) first = 0;
    }
    return all || !strncmp(stored, word, base) || (stored_small && first);
}

/* Searches the bounded sorted own-word block, with capital faults distinguished from unknown words. */
static int own_find(const Spelling *spelling, const char *word) {
    size_t place = 0;
    int found = WORD_UNKNOWN;
    char lowered[LONGEST_WORD + 1];
    size_t letter;
    if (!spelling->own_initials[word[0] & 31]) return found;
    for (letter = 0; word[letter]; ++letter) lowered[letter] = (char)small_letter(word[letter]);
    lowered[letter] = 0;
    while (place < spelling->own_size) {
        char stored[LONGEST_WORD + 1], small[LONGEST_WORD + 1];
        size_t number;
        /* One of the first two letters is different for nearly all of them. Letters with an accent are left to normalize(). */
        const char *const own = spelling->own + place;
        if (!((own[0] | (own[0] ? own[1] : 0)) & 0x80) && (((own[0] ^ word[0]) | (own[0] && own[1] && word[1] ? own[1] ^ word[1] : 0)) & 31)) {
            place += strlen(own) + 1;
            continue;
        }
        normalize(spelling->own + place, stored);
        if (own_matches(stored, word)) return WORD_KNOWN;
        for (number = 0; stored[number]; ++number) small[number] = (char)small_letter(stored[number]);
        small[number] = 0;
        if (own_matches(small, lowered)) found = WORD_WRONG_CAPITALS;
        place += strlen(spelling->own + place) + 1;
    }
    return found;
}

/* Puts a known word's hash into its slot, and what was there into the one beside it. */
static void remember(Spelling *spelling, unsigned slot, uint32_t hash) {
    if (spelling->cache[slot]) spelling->cache[slot ^ 1] = spelling->cache[slot];
    spelling->cache[slot] = hash;
}

/* Looks a word up in the cache before touching the disk list. An unknown word passes for a known one only if its 32-bit hash is
   that of one of the 1,024 words there: a chance of one in four million. */
static int find_word(Spelling *spelling, const char *word) {
    uint32_t hash = 2166136261ul;
    const char *letter = word;
    unsigned slot;
    int result, own;
    while (*letter) { hash ^= (unsigned char)*letter++; hash *= 16777619ul; }
    if (!hash) hash = 1;
    slot = (unsigned)(hash % CACHE_SLOTS);
    if (spelling->cache[slot] == hash) return WORD_KNOWN;
    /* Two words that share a slot can stay there together: the older one is moved next to it. */
    if (spelling->cache[slot ^ 1] == hash) {
        spelling->cache[slot ^ 1] = spelling->cache[slot];
        spelling->cache[slot] = hash;
        return WORD_KNOWN;
    }
    own = own_find(spelling, word);
    if (own == WORD_KNOWN) { remember(spelling, slot, hash); return own; }
    ++spelling->lookups;
    result = words_find(spelling->list, word, strlen(word));
    if (result == WORD_KNOWN) remember(spelling, slot, hash);
    if (result == WORD_UNKNOWN && own == WORD_WRONG_CAPITALS) result = own;
    return result;
}

/* Compares a preceding word backwards, crossing blanks but no paragraph mark or punctuation. */
static int repeated(Reading *reading, uint32_t start, const char *word, int (*must_stop)(void)) {
    uint32_t place = start, checked = 0;
    size_t length = strlen(word);
    int separated = 0;
    while (place && kind_at(reading, place - 1) == BLANK) {
        --place; separated = 1;
        if (++checked == 4096) { checked = 0; if (must_stop && must_stop()) return -1; }
    }
    if (!separated) return 0;
    while (place && length) {
        int byte = read_byte(reading, --place), kind = byte < 0 ? OTHER : reading->kinds[byte];
        if (kind == SOFT) continue;
        if ((kind != LETTER && kind != APOSTROPHE) ||
            small_letter(kind == APOSTROPHE ? '\'' : reading->plain[byte]) != small_letter(word[--length])) return 0;
    }
    return !length && (!place || !continues(reading, place - 1));
}

/* Encodes one Unicode character; defined beside the display conversion below. */
static unsigned encode_letter(uint32_t letter, char *text);

/* Preserves a first capital on a UTF-8 automatic replacement, including accented Latin initials. */
static void capital_initial(char *text) {
    const char *after = text;
    uint32_t letter;
    char encoded[3];
    unsigned length;
    if (!*text) return;
    letter = utf8_letter(&after);
    if (letter >= 'a' && letter <= 'z') letter -= 32;
    else if (letter >= 0xE0 && letter <= 0xFE && letter != 0xF7) letter -= 32;
    else return;
    length = encode_letter(letter, encoded);
    memmove(text + length, after, strlen(after) + 1);
    memcpy(text, encoded, length);
}

/* Walks complete candidates with bounded polling using only this call's document positions. */
static int walk_next(Spelling *spelling, const Document *document, uint32_t *place, uint32_t until,
                  SpellingWord *word, int (*must_stop)(void)) {
    Reading *reading = spelling->reading;
    uint32_t cursor = *place, since_poll = 0;
    unsigned candidates = 64;
    int partial;
    if (until > document->length) until = document->length;
    if (cursor > until) cursor = until;
    reading_begin(reading, document);
    partial = cursor && continues(reading, cursor - 1) && continues(reading, cursor);
    while (cursor < until) {
        uint32_t start;
        unsigned length = 0;
        int invalid = partial, result, duplicate;
        const char *replacement;
        partial = 0;
        if (candidates >= 64) {
            candidates = 0;
            if (must_stop && must_stop()) { *place = cursor; return SPELLING_STOPPED; }
        }
        while (cursor < until) {
            const int kind = kind_at(reading, cursor);
            if (kind == LETTER || kind == UNFOLDABLE || kind == DIGIT) break;
            if (reading->failed) { *place = cursor; return SPELLING_READ_ERROR; }
            ++cursor;
            if (++since_poll >= 4096) {
                since_poll = 0;
                if (must_stop && must_stop()) { *place = cursor; return SPELLING_STOPPED; }
            }
        }
        if (cursor == until) break;
        start = cursor;
        for (;;) {
            /* Plain letters, which are nearly all of them, in one go. */
            unsigned count, used = 0;
            const uint8_t *bytes = at_hand(reading, cursor, &count);
            int byte, kind;
            if (count > until - cursor) count = (unsigned)(until - cursor);
            if (count > LONGEST_WORD - length) count = LONGEST_WORD - length;
            while (used < count && reading->kinds[bytes[used]] == LETTER) word->letters[length++] = (char)reading->plain[bytes[used++]];
            cursor += used; since_poll += used;
            if (cursor >= until || !continues(reading, cursor)) break;
            byte = read_byte(reading, cursor);
            kind = byte < 0 ? OTHER : reading->kinds[byte];
            if (kind != SOFT) {
                if (kind == UNFOLDABLE || kind == DIGIT || length == LONGEST_WORD) invalid = 1;
                if (length < LONGEST_WORD) word->letters[length++] = (char)(kind == APOSTROPHE ? '\'' : reading->plain[byte]);
            }
            ++cursor;
            if (++since_poll >= 4096) {
                since_poll = 0;
                if (must_stop && must_stop()) { *place = invalid ? cursor : start; return SPELLING_STOPPED; }
            }
        }
        word->letters[length] = 0;
        if (reading->failed) { *place = start; return SPELLING_READ_ERROR; }
        if (cursor == until && cursor < document->length && continues(reading, cursor)) invalid = 1;
        if (invalid || length <= 1 || address_edge(reading, start, cursor)) continue;
        ++spelling->examined; ++candidates;
        word->start = start; word->length = cursor - start; word->replacement[0] = 0;
        if (choice(spelling->ignored, spelling->ignored_size, word->letters, 0, 0)) continue;
        replacement = choice(spelling->changes, spelling->changes_size, word->letters, 1, 0);
        if (!replacement) {
            replacement = choice(spelling->changes, spelling->changes_size, word->letters, 1, 1);
            if (replacement) {
                strcpy(word->replacement, replacement);
                capital_initial(word->replacement);
            }
        } else strcpy(word->replacement, replacement);
        if (reading->failed) { *place = start; return SPELLING_READ_ERROR; }
        if (replacement) word->fault = SPELLING_REPLACE;
        else {
            duplicate = repeated(reading, start, word->letters, must_stop);
            if (reading->failed) { *place = start; return SPELLING_READ_ERROR; }
            if (duplicate < 0) { *place = start; return SPELLING_STOPPED; }
            if (duplicate) word->fault = SPELLING_REPEATED;
            else {
                result = find_word(spelling, word->letters);
                if (result == WORD_UNREADABLE) { *place = start; return SPELLING_LIST_UNREADABLE; }
                if (result == WORD_KNOWN) continue;
                word->fault = result == WORD_WRONG_CAPITALS ? SPELLING_CAPITALS : SPELLING_UNKNOWN;
            }
        }
        *place = cursor;
        return SPELLING_FOUND;
    }
    *place = cursor;
    return reading->failed ? SPELLING_READ_ERROR : SPELLING_END;
}

/* Discards the reusable reader's positions and document pointer before returning to the caller. */
int spelling_next(Spelling *spelling, const Document *document, uint32_t *place, uint32_t until,
                  SpellingWord *word, int (*must_stop)(void)) {
    int result = walk_next(spelling, document, place, until, word, must_stop);
    memset(&spelling->reading->reader, 0, sizeof(spelling->reading->reader));
    spelling->reading->from = 0; spelling->reading->count = 0;
    return result;
}

/* Appends the original UTF-8 word, keeping a failed write's spelling for this session. */
int spelling_add(Spelling *spelling, const char *word, const char **problem) {
    char plain[LONGEST_WORD + 1], last = '\n';
    int file, fine = 1;
    long end;
    size_t length = strlen(word);
    if (problem) *problem = "The word can't be added: there is no room for more of your own words.";
    if (length >= SPELLING_TEXT_ROOM || !normalize(word, plain) || !own_insert(spelling, plain, word)) return 0;
    if (problem) *problem = "The word is known for now, but it couldn't be saved.";
    if (!spelling->path) return 0;
    file = open(spelling->path, O_RDWR | O_CREAT | O_BINARY, 0666);
    if (file < 0) return 0;
    end = lseek(file, 0, SEEK_END);
    if (end < 0 || (unsigned long)end + length + 4 > OWN_LIMIT) fine = 0;
    if (fine && end) {
        if (lseek(file, -1L, SEEK_END) < 0 || read(file, &last, 1) != 1) fine = 0;
    }
    if (fine && last != '\n' && last != '\r') fine = write(file, "\r\n", 2) == 2;
    if (fine) fine = write(file, word, (unsigned)length) == (int)length;
    if (fine) fine = write(file, "\r\n", 2) == 2;
    if (close(file)) fine = 0;
    if (fine && problem) *problem = NULL;
    return fine;
}

/* Recognizes one edit, including exchanging adjacent letters, without a distance matrix. */
static int one_mistake(const char *first, const char *second) {
    size_t first_length = strlen(first), second_length = strlen(second), prefix = 0;
    if (first_length > second_length + 1 || second_length > first_length + 1) return 0;
    while (first[prefix] && second[prefix] && small_letter(first[prefix]) == small_letter(second[prefix])) ++prefix;
    if (!first[prefix] && !second[prefix]) return 0;
    if (first_length > second_length) return same_small(first + prefix + 1, second + prefix);
    if (second_length > first_length) return same_small(first + prefix, second + prefix + 1);
    if (same_small(first + prefix + 1, second + prefix + 1)) return 1;
    return first[prefix + 1] && second[prefix + 1] && small_letter(first[prefix]) == small_letter(second[prefix + 1]) &&
        small_letter(first[prefix + 1]) == small_letter(second[prefix]) && same_small(first + prefix + 2, second + prefix + 2);
}

/* Fronts bounded own-word suggestions, removing duplicates already supplied by the list. */
int spelling_suggest(Spelling *spelling, const char *word, SpellingSuggestions *suggestions, int (*must_stop)(void)) {
    char plain[LONGEST_WORD + 1];
    size_t place = 0;
    int result, front = 0, number;
    if (!normalize(word, plain)) { suggestions->count = 0; return 1; }
    suggestions->count = 0;
    result = suggest(spelling->list, plain, strlen(plain), &spelling->reading->suggestions, must_stop);
    if (result == WORD_UNREADABLE) return result;
    suggestions->count = spelling->reading->suggestions.count;
    for (number = 0; number < suggestions->count; ++number)
        strcpy(suggestions->words[number], spelling->reading->suggestions.words[number]);
    while (place < spelling->own_size && front < MOST_SUGGESTIONS) {
        const char *written = spelling->own + place;
        char stored[LONGEST_WORD + 1];
        int found = -1;
        normalize(written, stored);
        place += strlen(written) + 1;
        if (must_stop && must_stop()) break;
        if (!one_mistake(plain, stored)) continue;
        for (number = 0; number < suggestions->count; ++number)
            if (same_small(written, suggestions->words[number])) { found = number; break; }
        if (found >= 0) {
            for (number = found; number + 1 < suggestions->count; ++number)
                strcpy(suggestions->words[number], suggestions->words[number + 1]);
            --suggestions->count;
        }
        if (suggestions->count < MOST_SUGGESTIONS) ++suggestions->count;
        for (number = suggestions->count - 1; number > front; --number)
            strcpy(suggestions->words[number], suggestions->words[number - 1]);
        strcpy(suggestions->words[front++], written);
    }
    return result;
}

/* Encodes one document letter into the caller's UTF-8 buffer. */
static unsigned encode_letter(uint32_t letter, char *text) {
    if (letter < 128) { text[0] = (char)letter; return 1; }
    if (letter < 0x800) { text[0] = (char)(0xC0 | (letter >> 6)); text[1] = (char)(0x80 | (letter & 63)); return 2; }
    text[0] = (char)(0xE0 | (letter >> 12)); text[1] = (char)(0x80 | ((letter >> 6) & 63));
    text[2] = (char)(0x80 | (letter & 63)); return 3;
}

/* Reads the found range a stretch at a time, omitting discretionary hyphens. */
int spelling_word(const Document *document, const SpellingWord *word, char *text, size_t room) {
    TextReader reader;
    uint32_t place = word->start, left = word->length;
    size_t used = 0;
    if (!room || place > document->length || left > document->length - place) return 0;
    text[0] = 0;
    reader_begin(&reader, document, place);
    while (left) {
        unsigned count, number;
        const uint8_t *bytes = text_run(&reader, place, &count);
        if (!bytes) return 0;
        if ((uint32_t)count > left) count = (unsigned)left;
        for (number = 0; number < count; ++number) {
            char encoded[3];
            uint32_t letter = letter_from_byte(bytes[number], document->code_page);
            unsigned length;
            if (bytes[number] == LETTER_SOFT_HYPHEN || letter == 0xAD) continue;
            length = encode_letter(letter, encoded);
            if (length >= room - used) return 0;
            memcpy(text + used, encoded, length); used += length; text[used] = 0;
        }
        place += count; left -= count;
    }
    return 1;
}

/* Reports cumulative work without exposing session internals. */
void spelling_counts(const Spelling *spelling, uint32_t *words, uint32_t *lookups) {
    if (words) *words = spelling->examined;
    if (lookups) *lookups = spelling->lookups;
}
