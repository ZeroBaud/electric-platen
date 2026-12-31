/* Checks packed spellings against their source, then exercises damaged copies.
   WORDS_CHECK_STANDALONE supplies a small host store when only this step is built. */
#include "../src/words.h"
#include "../src/store.h"
#include "../src/memory.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* An independently expanded source spelling used to check the packed walk. */
typedef struct {
    char written[LONGEST_WORD + 1], small[LONGEST_WORD + 1];
    size_t length;
    uint32_t capitals;
    unsigned form;
    int omitted;
} Expected;

static Expected *expected;
static size_t expected_count, expected_room;
static uint32_t random_state = 0x53A719C2ul;

/* Stops at the first failed check, with enough text to find it again. */
static void require(int condition, const char *reason, const char *word) {
    if (!condition) { fprintf(stderr, "words_check: %s: %s\n", reason, word); exit(1); }
}

#ifdef WORDS_CHECK_STANDALONE
/* These host-only stand-ins test the documented interfaces, including invalidated page pointers. */
typedef struct { FILE *stream; uint32_t size; } TestFile;
typedef struct { size_t size; } Allocation;
static TestFile test_files[MOST_FILES];
static uint8_t test_page[STORE_PAGE], cached_page[STORE_PAGE];
static int cached_file = -1;
static uint32_t cached_place;
static size_t cached_length;
static unsigned long allocated_bytes;

/* Invalidates every pointer previously returned by the host store. */
static void invalidate_view(void) { memset(test_page, 0xA5, sizeof(test_page)); }

/* Counts all allocations made by the implementation under test. */
void *memory_resize(void *block, size_t size) {
    Allocation *before = block ? (Allocation *)block - 1 : NULL, *after;
    size_t old_size = before ? before->size : 0;
    if (!size) { free(before); allocated_bytes -= (unsigned long)old_size; return NULL; }
    if (size > (size_t)-1 - sizeof(*after)) return NULL;
    after = realloc(before, sizeof(*after) + size);
    if (!after) return NULL;
    after->size = size;
    allocated_bytes = allocated_bytes - (unsigned long)old_size + (unsigned long)size;
    return after + 1;
}

/* Releases a counted allocation. */
void memory_free(void *block) { memory_resize(block, 0); }

/* Reports any allocations which the word reader forgot to release. */
unsigned long memory_in_use(void) { return allocated_bytes; }

/* Initializes the host store without creating any scratch file. */
int store_open(size_t pages) { (void)pages; invalidate_view(); return 1; }

/* Opens one file and obtains its length without loading its contents. */
int store_open_file(const char *path, uint32_t *size) {
    int number;
    long length;
    FILE *stream;
    invalidate_view();
    for (number = 1; number < MOST_FILES; ++number) if (!test_files[number].stream) break;
    if (number == MOST_FILES) return -1;
    stream = fopen(path, "rb");
    if (!stream) return -1;
    if (fseek(stream, 0, SEEK_END) || (length = ftell(stream)) < 0 || (unsigned long)length > 0xFFFFFFFFul) {
        fclose(stream);
        return -1;
    }
    test_files[number].stream = stream;
    test_files[number].size = *size = (uint32_t)length;
    return number;
}

/* Closes one file and evicts its cached page. */
void store_release_file(int file) {
    invalidate_view();
    require(file > 0 && file < MOST_FILES && test_files[file].stream != NULL, "invalid file release", "");
    require(!fclose(test_files[file].stream), "cannot close test input", "");
    test_files[file].stream = NULL;
    if (cached_file == file) cached_file = -1;
}

/* Returns one contiguous page, overwriting the previously exposed buffer on every call. */
const uint8_t *store_view(int file, uint32_t place, size_t *available) {
    uint32_t page_place = place / STORE_PAGE * STORE_PAGE;
    size_t within = (size_t)(place - page_place);
    invalidate_view();
    *available = 0;
    if (file <= 0 || file >= MOST_FILES || !test_files[file].stream || place >= test_files[file].size) return NULL;
    if (cached_file != file || cached_place != page_place) {
        uint32_t left = test_files[file].size - page_place;
        cached_length = left < STORE_PAGE ? (size_t)left : STORE_PAGE;
        cached_file = -1;
        if (fseek(test_files[file].stream, (long)page_place, SEEK_SET) ||
            fread(cached_page, 1, cached_length, test_files[file].stream) != cached_length) return NULL;
        cached_file = file;
        cached_place = page_place;
    }
    memcpy(test_page, cached_page, cached_length);
    *available = cached_length - within;
    return test_page + within;
}

/* Copies across pages using only the currently valid view. */
int store_read(int file, uint32_t place, void *bytes, size_t length) {
    uint8_t *out = bytes;
    while (length) {
        size_t available;
        const uint8_t *page = store_view(file, place, &available);
        if (!page) return 0;
        if (available > length) available = length;
        memcpy(out, page, available);
        out += available;
        length -= available;
        place += (uint32_t)available;
    }
    return 1;
}

/* Closes the host store and any files left after a failed operation. */
void store_close(void) {
    int number;
    for (number = 1; number < MOST_FILES; ++number) if (test_files[number].stream) store_release_file(number);
    invalidate_view();
}
#endif

/* Uses a fixed integer generator, independent of the C library's random sequence. */
static uint32_t next_random(void) {
    random_state = random_state * 1664525ul + 1013904223ul;
    return random_state;
}

/* Orders the source independently by spelling, form and mixed-case bits. */
static int compare_expected(const void *left, const void *right) {
    const Expected *a = left, *b = right;
    int order = strcmp(a->small, b->small);
    if (order) return order;
    if (a->form != b->form) return a->form < b->form ? -1 : 1;
    return a->capitals < b->capitals ? -1 : a->capitals != b->capitals;
}

/* Reads and classifies source words without consulting the packed file. */
static void read_expected(const char *path) {
    FILE *input = fopen(path, "rb");
    char line[LONGEST_WORD + 4];
    size_t number, kept;
    require(input != NULL, "cannot open source list", path);
    while (fgets(line, sizeof(line), input)) {
        Expected entry;
        uint32_t letter_bits = 0;
        size_t length = strlen(line);
        while (length && (line[length - 1] == '\n' || line[length - 1] == '\r')) --length;
        require(length && length <= LONGEST_WORD, "invalid source word length", path);
        memset(&entry, 0, sizeof(entry));
        memcpy(entry.written, line, length);
        entry.length = length;
        for (number = 0; number < length; ++number) {
            unsigned char letter = (unsigned char)line[number];
            require(letter == '\'' || (letter >= 'A' && letter <= 'Z') || (letter >= 'a' && letter <= 'z'), "invalid source byte", path);
            if (letter != '\'') letter_bits |= (uint32_t)1 << number;
            if (letter >= 'A' && letter <= 'Z') { entry.capitals |= (uint32_t)1 << number; letter += 32; }
            entry.small[number] = (char)letter;
        }
        entry.form = !entry.capitals ? FORM_SMALL : entry.capitals == 1 ? FORM_CAPITAL :
            entry.capitals == letter_bits ? FORM_ALL_CAPITALS : FORM_MIXED;
        if (expected_count == expected_room) {
            Expected *items;
            expected_room = expected_room ? expected_room * 2 : 1024;
            items = realloc(expected, expected_room * sizeof(*expected));
            require(items != NULL, "no memory for source words", path);
            expected = items;
        }
        expected[expected_count++] = entry;
    }
    require(!ferror(input), "cannot read source words", path);
    require(!fclose(input), "cannot close source words", path);
    if (expected_count) qsort(expected, expected_count, sizeof(*expected), compare_expected);
    for (number = kept = 0; number < expected_count; ++number)
        if (!kept || compare_expected(&expected[kept - 1], &expected[number])) expected[kept++] = expected[number];
    expected_count = kept;
}

/* Finds a base with exactly the same stored form, for the specified possessive omission. */
static int has_base(const Expected *entry) {
    Expected base = *entry;
    size_t low = 0, high = expected_count;
    if (entry->length <= 2 || strcmp(entry->small + entry->length - 2, "'s")) return 0;
    base.small[base.length - 2] = 0;
    base.capitals &= ((uint32_t)1 << (base.length - 2)) - 1;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (compare_expected(&expected[middle], &base) < 0) low = middle + 1; else high = middle;
    }
    return low < expected_count && !compare_expected(&expected[low], &base);
}

/* Checks source spellings, their capitals, and sentence capitals for small words. */
static void check_source(Words *words) {
    size_t number, letter;
    for (number = 0; number < expected_count; ++number) {
        const Expected *entry = &expected[number];
        char capitals[LONGEST_WORD + 1];
        require(words_find(words, entry->written, entry->length) == WORD_KNOWN, "source word is not known", entry->written);
        strcpy(capitals, entry->small);
        for (letter = 0; letter < entry->length; ++letter)
            if (capitals[letter] >= 'a' && capitals[letter] <= 'z') capitals[letter] -= 32;
        require(words_find(words, capitals, entry->length) == WORD_KNOWN, "capitals are not known", capitals);
        if (entry->form == FORM_SMALL && entry->small[0] >= 'a' && entry->small[0] <= 'z') {
            strcpy(capitals, entry->small);
            capitals[0] -= 32;
            require(words_find(words, capitals, entry->length) == WORD_KNOWN, "sentence capital is not known", capitals);
        }
    }
}

/* Checks the requested handwritten examples separately from the source comparison. */
static void check_examples(Words *words) {
    static const char *const unknown[] = {"teh", "recieve", "alot", "qqq", "x'"};
    static const char *const wrong[] = {"london", "nasa", "mcdonald"};
    static const char *const known[] = {"March", "march", "MARCH", "dog's", "dogs'", "Dog's", "DOG'S", "don't", "I", "a"};
    size_t number;
    for (number = 0; number < sizeof(unknown) / sizeof(*unknown); ++number)
        require(words_find(words, unknown[number], strlen(unknown[number])) == WORD_UNKNOWN, "example should be unknown", unknown[number]);
    for (number = 0; number < sizeof(wrong) / sizeof(*wrong); ++number)
        require(words_find(words, wrong[number], strlen(wrong[number])) == WORD_WRONG_CAPITALS, "example should need capitals", wrong[number]);
    for (number = 0; number < sizeof(known) / sizeof(*known); ++number)
        require(words_find(words, known[number], strlen(known[number])) == WORD_KNOWN, "example should be known", known[number]);
    require(words_find(words, "", 0) == WORD_UNKNOWN, "empty word accepted", "");
    require(words_find(words, "a-b", 3) == WORD_UNKNOWN, "invalid letter accepted", "a-b");
}

/* Counts all actual shared letters, including those beyond the format's prefix field. */
static unsigned common_prefix(const char *before, const char *after) {
    unsigned count = 0;
    while (before[count] && before[count] == after[count]) ++count;
    return count;
}

/* Checks every walked spelling, form, capital mask and shared-letter count. */
static void check_walk(Words *words) {
    WordWalk walk;
    size_t number;
    char previous[LONGEST_WORD + 1] = "";
    words_begin(words, &walk, "", 0);
    for (number = 0; number < expected_count; ++number) {
        Expected *entry = &expected[number];
        if (entry->omitted) continue;
        require(words_next(words, &walk) == 1, "walk ended early", entry->written);
        require(!strcmp(walk.letters, entry->small) && walk.length == entry->length, "walk spelling differs", entry->written);
        require(walk.form == entry->form && walk.capitals == entry->capitals, "walk form differs", entry->written);
        require(walk.shared == common_prefix(previous, entry->small), "walk shared letters differ", entry->written);
        require(!walk.is_common, "unexpected common flag without a common list", entry->written);
        strcpy(previous, entry->small);
    }
    require(words_next(words, &walk) == 0 && words_next(words, &walk) == 0, "walk has extra records", "");
}

/* Checks a seek against the first nonomitted source word at or after its starting text. */
static void check_seek(Words *words, const char *start) {
    WordWalk walk;
    size_t low = 0, high = expected_count;
    int result;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (strcmp(expected[middle].small, start) < 0) low = middle + 1; else high = middle;
    }
    while (low < expected_count && expected[low].omitted) ++low;
    words_begin(words, &walk, start, strlen(start));
    result = words_next(words, &walk);
    require(result == (low < expected_count), "seek result differs", start);
    if (result) {
        require(!strcmp(walk.letters, expected[low].small) && walk.form == expected[low].form &&
            walk.capitals == expected[low].capitals && !walk.shared, "seek word or first shared count differs", start);
    }
}

/* Exercises starts in the middle, before the list, after it, and at shortened prefixes. */
static void check_seeks(Words *words) {
    unsigned number;
    check_seek(words, "");
    check_seek(words, "!");
    check_seek(words, "zzzzzzzzzzzzzzzzzzzzzzzzz");
    check_seek(words, "march");
    for (number = 0; number < 200 && expected_count; ++number) {
        const Expected *entry = &expected[next_random() % expected_count];
        char start[LONGEST_WORD + 1];
        size_t length = number & 1 ? entry->length : next_random() % (entry->length + 1);
        memcpy(start, entry->small, length);
        start[length] = 0;
        check_seek(words, start);
    }
}

/* Writes a damaged image without ever changing the original packed file. */
static void write_image(const char *path, const uint8_t *bytes, size_t length) {
    FILE *output = fopen(path, "wb");
    require(output != NULL, "cannot create damaged copy", path);
    require(fwrite(bytes, 1, length, output) == length, "cannot write damaged copy", path);
    require(!fclose(output), "cannot close damaged copy", path);
}

/* Walks and searches 300 reproducibly changed or truncated files, with finite progress bounds. */
static void check_damage(const char *source, const char *damaged) {
    FILE *input = fopen(source, "rb");
    long file_length;
    size_t length;
    uint8_t *bytes;
    unsigned trial;
    require(strcmp(source, damaged) != 0, "damaged path must differ from packed input", damaged);
    require(input != NULL && !fseek(input, 0, SEEK_END), "cannot open packed image", source);
    file_length = ftell(input);
    require(file_length > 0, "invalid packed image length", source);
    length = (size_t)file_length;
    bytes = malloc(length);
    require(bytes != NULL && !fseek(input, 0, SEEK_SET), "cannot allocate packed image", source);
    require(fread(bytes, 1, length, input) == length && !fclose(input), "cannot read packed image", source);
    for (trial = 0; trial < 300; ++trial) {
        size_t changed = next_random() % length, cut = length;
        uint8_t saved = bytes[changed];
        const char *problem = NULL;
        unsigned long before = memory_in_use();
        Words *words;
        if (trial % 3) bytes[changed] ^= (uint8_t)(1 + next_random() % 255);
        else cut = next_random() % length;
        write_image(damaged, bytes, cut);
        bytes[changed] = saved;
        words = words_open(damaged, &problem);
        if (words) {
            WordWalk walk;
            size_t visited = 0, query;
            int result;
            words_begin(words, &walk, "", 0);
            while ((result = words_next(words, &walk)) > 0)
                require(++visited <= length, "damaged walk made no progress", damaged);
            require(result == 0 || result == WORD_UNREADABLE, "invalid damaged walk result", damaged);
            for (query = 0; query < 12 && expected_count; ++query) {
                const Expected *entry = &expected[next_random() % expected_count];
                result = words_find(words, entry->written, entry->length);
                require(result >= WORD_UNREADABLE && result <= WORD_KNOWN, "invalid damaged lookup result", entry->written);
                words_begin(words, &walk, entry->small, entry->length);
                result = words_next(words, &walk);
                require(result >= WORD_UNREADABLE && result <= 1, "invalid damaged seek result", entry->written);
            }
            words_close(words);
        } else require(problem && *problem, "failed open has no explanation", damaged);
        require(memory_in_use() == before, "damaged file leaked memory", damaged);
    }
    free(bytes);
}

/* Runs the focused checks, leaving just one success line. */
int main(int argc, char **argv) {
    const char *problem = NULL;
    Words *words;
    size_t number;
    unsigned long before;
    require(argc == 4, "usage: words_check LIST.txt FILE.lex DAMAGED.lex", "");
    read_expected(argv[1]);
    require(store_open(4), "cannot open store", "");
    before = memory_in_use();
    words = words_open(argv[2], &problem);
    require(words != NULL, problem ? problem : "cannot open packed list", argv[2]);
    require(words_language(words) != NULL && strlen(words_language(words)) < WORDS_NAME, "invalid language name", "");
    check_source(words);
    check_examples(words);
    for (number = 0; number < expected_count; ++number) expected[number].omitted = has_base(&expected[number]);
    check_walk(words);
    check_seeks(words);
    words_close(words);
    words_close(NULL);
    require(memory_in_use() == before, "word list leaked memory", "");
    check_damage(argv[2], argv[3]);
    store_close();
    free(expected);
    puts("words_check: all checks passed");
    return 0;
}
