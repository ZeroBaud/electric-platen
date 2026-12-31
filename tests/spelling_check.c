/* Focused checks with real documents, store and dictionary: spelling_check FOLDER LIST.lex DOCUMENTS... */
#include "../src/spelling.h"
#include "../src/word_file.h"
#include "../src/edit.h"
#include "../src/properties.h"
#include "../src/store.h"
#include "../src/memory.h"
#include "../src/files.h"
#ifndef O_BINARY
#define O_BINARY 0
#endif

static const char *test_folder, *list_path;
static unsigned stop_calls, stop_after;
#ifdef SPELLING_CHECK_FAILURES
/* Build with -DSPELLING_CHECK_FAILURES and -Wl,--wrap=memory_resize for real allocator fault injection. */
static int allocations_left = -1;
void *__real_memory_resize(void *block, size_t size);

/* Fails a chosen request; every successful request still uses the real counted allocator. */
void *__wrap_memory_resize(void *block, size_t size) {
    if (size && allocations_left == 0) return NULL;
    if (size && allocations_left > 0) --allocations_left;
    return __real_memory_resize(block, size);
}
#endif

/* Stops at a reproducible polling point, then lets the resumed call continue. */
static int stop_once(void) { return ++stop_calls == stop_after; }

/* Reports a failed condition with the example that explains it. */
static void require(int condition, const char *reason) {
    if (!condition) { fprintf(stderr, "spelling_check: %s\n", reason); exit(1); }
}

/* Makes a small counted path without a large stack array. */
static char *test_path(const char *name) {
    size_t length = strlen(test_folder) + strlen(name) + 2;
    char *path = memory_resize(NULL, length);
    require(path != NULL, "path allocation");
    strcpy(path, test_folder); strcat(path, "/"); strcat(path, name);
    return path;
}

/* Opens a fresh session so counts and remembered choices never leak between examples. */
static Spelling *session(const char *path) {
    const char *problem = NULL;
    Spelling *spelling = spelling_open(list_path, path, &problem);
    require(spelling != NULL && problem == NULL, problem ? problem : "session open");
    return spelling;
}

/* Makes one real scratch-backed document from exact code-page bytes. */
static Document *fixture(const char *text) {
    Document *document = memory_resize(NULL, sizeof(*document));
    Piece piece;
    require(document != NULL && document_begin(document), "document allocation");
    memset(&piece, 0, sizeof(piece));
    piece.source = SCRATCH; piece.length = (uint32_t)strlen(text); piece.place = store_add(text, strlen(text));
    require(piece.place != NO_ROOM && pieces_replace(document, 0, 0, &piece, 1), "fixture text");
    document->main_end = document->length;
    return document;
}

/* Releases a heap fixture and its scratch references. */
static void free_fixture(Document *document) { document_free(document); memory_free(document); }

/* Checks a single expected finding, its fault, byte range and displayed UTF-8. */
static void expect(Spelling *spelling, Document *document, uint32_t *place, const char *letters, int fault) {
    SpellingWord word;
    char displayed[SPELLING_TEXT_ROOM];
    require(spelling_next(spelling, document, place, document->length, &word, NULL) == SPELLING_FOUND, letters);
    require(!strcmp(word.letters, letters) && word.fault == fault, letters);
    require(*place == word.start + word.length && spelling_word(document, &word, displayed, sizeof(displayed)), "found range");
}

/* Verifies that no further issue is shown. */
static void expect_end(Spelling *spelling, Document *document, uint32_t *place) {
    SpellingWord word;
    require(spelling_next(spelling, document, place, document->length, &word, NULL) == SPELLING_END, "unexpected further issue");
    require(*place == document->length, "end cursor");
}

/* Exercises apostrophes, quotes, hyphens, digits, addresses, punctuation and all control breaks. */
static void word_rules(void) {
    Spelling *spelling = session(NULL);
    Document *document = fixture("'dog' \"cat\" don't dog\037house cafe B2B 3rd qqq7 7qqq a Q "
        "abcdefghijklmnopqrstuvwxyz example.com EP.EXE end.Next abc@def http://ghi jkl/mno pqr\\stu "
        "well-known teh-recieve qqq\001qqq\002qqq\003qqq\004qqq\005qqq\011qqq\013qqq\014qqq\016qqq");
    uint32_t place = 0;
    unsigned number;
    expect(spelling, document, &place, "teh", SPELLING_UNKNOWN);
    expect(spelling, document, &place, "recieve", SPELLING_UNKNOWN);
    for (number = 0; number < 10; ++number)
        expect(spelling, document, &place, "qqq", number == 6 || number == 7 ? SPELLING_REPEATED : SPELLING_UNKNOWN);
    expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling);
}

/* Checks exact length limits, optional hyphens, store-page crossings and bounded blank scans. */
static void boundaries(void) {
    char *text = memory_resize(NULL, 9000);
    Document *document;
    Spelling *spelling = session(NULL);
    SpellingWord word;
    uint32_t place = 0;
    require(text != NULL, "boundary text allocation");
    memset(text, ' ', 510);
    strcpy(text + 510, "qqq\037qqq 'teh' qqqqqqqqqqqqqqqqqqqqqqqq qqqqqqqqqqqqqqqqqqqqqqqqq");
    document = fixture(text);
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.start == 510 && word.length == 7 && !strcmp(word.letters, "qqqqqq"), "word across store page");
    require(spelling_word(document, &word, text, 20) && !strcmp(text, "qqqqqq"), "soft hyphen omitted for box");
    expect(spelling, document, &place, "teh", SPELLING_UNKNOWN);
    expect(spelling, document, &place, "qqqqqqqqqqqqqqqqqqqqqqqq", SPELLING_UNKNOWN);
    expect_end(spelling, document, &place); free_fixture(document);
    memset(text, ' ', 8500); strcpy(text, "the"); text[3] = ' '; strcpy(text + 8500, "the");
    document = fixture(text); place = 3; stop_calls = 0; stop_after = 2;
    require(spelling_next(spelling, document, &place, document->length, &word, stop_once) == SPELLING_STOPPED && place > 3,
        "stop in blanks");
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    expect_end(spelling, document, &place); free_fixture(document); spelling_close(spelling); memory_free(text);
}

/* Covers case-independent repetitions, paragraph boundaries and the exact second-word range. */
static void repetitions(void) {
    Spelling *spelling = session(NULL);
    Document *document = fixture("the THE the\013the the\r\nthe the, the.the\014the\016the london NASA dog\037house");
    uint32_t place = 0;
    expect(spelling, document, &place, "THE", SPELLING_REPEATED);
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    expect(spelling, document, &place, "london", SPELLING_CAPITALS);
    expect_end(spelling, document, &place);
    place = 5;
    expect(spelling, document, &place, "the", SPELLING_REPEATED);
    place = 0;
    { SpellingWord word; require(spelling_next(spelling, document, &place, 2, &word, NULL) == SPELLING_END, "partial range end"); }
    free_fixture(document); spelling_close(spelling);
}

/* Checks both document alphabets, uncheckable Latin/Greek words and original UTF-8 rendering. */
static void accents(void) {
    Spelling *spelling = session(NULL);
    Document *document = fixture("caf\202 \202qqq q\340qqq \221qqq");
    SpellingWord word;
    uint32_t place = 0;
    char displayed[SPELLING_TEXT_ROOM];
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        !strcmp(word.letters, "eqqq"), "accent folding 437");
    require(spelling_word(document, &word, displayed, sizeof(displayed)) && !strcmp(displayed, "\303\251qqq"), "original UTF-8");
    require(!spelling_word(document, &word, displayed, 2), "small display buffer");
    expect_end(spelling, document, &place);
    document->code_page = 850; place = 0;
    expect(spelling, document, &place, "eqqq", SPELLING_UNKNOWN);
    expect(spelling, document, &place, "qOqqq", SPELLING_UNKNOWN);
    expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling);
    require(spelling_ignore(spelling = session(NULL), "can\342\200\231t"), "curly input apostrophe");
    document = fixture("can't"); place = 0; expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling);
}

/* Tests session precedence, case matching, updates and empty automatic replacements. */
static void choices(void) {
    Spelling *spelling = session(NULL);
    Document *document = fixture("teh Teh TEH tEh qqq QQQ qqq dog dog");
    uint32_t place = 0;
    SpellingWord word;
    require(spelling_change_always(spelling, "teh", "wrong") && spelling_change_always(spelling, "teh", "the"), "change choice");
    require(spelling_ignore(spelling, "qqq") && spelling_ignore(spelling, "dog"), "ignore choice");
    require(!spelling_ignore(spelling, "bad word") && !spelling_change_always(spelling, "bad-", "word"), "invalid choice");
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.fault == SPELLING_REPLACE && !strcmp(word.replacement, "the"), "exact change");
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.fault == SPELLING_REPLACE && !strcmp(word.replacement, "The"), "initial change");
    expect(spelling, document, &place, "TEH", SPELLING_REPEATED);
    expect(spelling, document, &place, "tEh", SPELLING_REPEATED);
    expect_end(spelling, document, &place);
    require(spelling_change_always(spelling, "TEH", ""), "empty change");
    place = 8;
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.fault == SPELLING_REPLACE && !word.replacement[0], "empty replacement returned");
    require(spelling_change_always(spelling, "teh", "\303\251lan"), "UTF-8 change");
    place = 4;
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.fault == SPELLING_REPLACE && !strcmp(word.replacement, "\303\211lan"), "accented first capital kept");
    free_fixture(document); spelling_close(spelling);
}

/* Writes exact test bytes using the same path-aware file calls as production. */
static void write_file(const char *path, const char *text) {
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0600);
    size_t length = strlen(text);
    require(file >= 0 && write(file, text, (unsigned)length) == (int)length && !close(file), "write fixture file");
}

/* Tests every line end, trims, UTF-8, missing files, case/possessives, and an append without a final newline. */
static void own_words(void) {
    char *path = test_path("own.txt");
    const char *problem = NULL;
    Spelling *spelling;
    Document *document;
    uint32_t place = 0;
    SpellingSuggestions *suggestions = memory_resize(NULL, sizeof(*suggestions));
    require(suggestions != NULL, "suggestion allocation");
    remove(path); spelling = session(path);
    require(spelling_add(spelling, "zorbax", &problem) && !problem, "create own file");
    spelling_close(spelling);
    write_file(path, " \tquuxword \t\r\n\r\nQuUxCaSe\n\n caf\303\251\nblorple");
    spelling = session(path);
    document = fixture("quuxword, Quuxword, QUUXWORD, quuxword's, Quuxword's, QUUXWORD'S, QuUxCaSe, QUUXCASE, quuxcase, quuxcase's, qUuxcase's, cafe");
    expect(spelling, document, &place, "quuxcase", SPELLING_CAPITALS);
    expect(spelling, document, &place, "quuxcase's", SPELLING_CAPITALS);
    expect(spelling, document, &place, "qUuxcase's", SPELLING_CAPITALS);
    expect_end(spelling, document, &place);
    free_fixture(document);
    require(spelling_add(spelling, "zorbax", &problem), "append after unterminated line");
    require(spelling_suggest(spelling, "blorpl", suggestions, NULL) == 1 && suggestions->count > 0 &&
        !strcmp(suggestions->words[0], "blorple"), "own suggestion first");
    require(spelling_suggest(spelling, "quuxwrod", suggestions, NULL) == 1 && suggestions->count > 0 &&
        !strcmp(suggestions->words[0], "quuxword"), "own transposition");
    require(spelling_suggest(spelling, "blorplee", suggestions, NULL) == 1 && suggestions->count > 0 &&
        !strcmp(suggestions->words[0], "blorple"), "own deletion");
    require(spelling_suggest(spelling, "blorpla", suggestions, NULL) == 1 && suggestions->count > 0 &&
        !strcmp(suggestions->words[0], "blorple"), "own substitution");
    require(spelling_add(spelling, "\303\251\303\251\303\251\303\251\303\251\303\251\303\251\303\251"
        "\303\251\303\251\303\251\303\251\303\251\303\251\303\251", &problem), "long UTF-8 own word");
    require(spelling_suggest(spelling, "eeeeeeeeeeeeeeq", suggestions, NULL) == 1 && suggestions->count > 0 &&
        strlen(suggestions->words[0]) == 30, "long UTF-8 own suggestion fits");
    require(spelling_add(spelling, "hello", &problem), "known own word for suggestion deduplication");
    require(spelling_suggest(spelling, "hellp", suggestions, NULL) == 1 && suggestions->count > 0 &&
        !strcmp(suggestions->words[0], "hello"), "own overlaps list suggestion");
    { int first, second;
      for (first = 0; first < suggestions->count; ++first)
          for (second = first + 1; second < suggestions->count; ++second)
              require(strcmp(suggestions->words[first], suggestions->words[second]) != 0, "no duplicate suggestion"); }
    require(spelling_add(spelling, "q\303\241xword", &problem), "add UTF-8 own word");
    spelling_close(spelling); spelling = session(path);
    document = fixture("blorple zorbax q\240xword"); place = 0; expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling);
    { int file = open(path, O_RDONLY | O_BINARY); char bytes[100]; int count = read(file, bytes, sizeof(bytes) - 1);
      require(file >= 0 && count > 0 && !close(file), "read appended own file"); bytes[count] = 0;
      require(strstr(bytes, "blorple\r\nzorbax\r\n") != NULL, "append preserved last line"); }
    write_file(path, "blorple\r"); spelling = session(path);
    require(spelling_add(spelling, "zorbax", &problem), "append after lone CR"); spelling_close(spelling);
    spelling = session(path); document = fixture("blorple zorbax"); place = 0;
    expect_end(spelling, document, &place); free_fixture(document); spelling_close(spelling);
    remove(path); memory_free(path); memory_free(suggestions);
}

/* Replaces a previously readable own-file path with a directory to force a portable append-open failure. */
static void own_failures(void) {
    char *path = test_path("blocked.txt");
    const char *problem = NULL;
    Spelling *spelling;
    Document *document;
    uint32_t place = 0;
    unsigned number;
    int file;
    write_file(path, "blorple\n"); spelling = session(path);
    require(!remove(path) && !mkdir(path, 0700), "block own-file writes");
    require(!spelling_add(spelling, "zorbax", &problem) && problem && *problem, "failed append explained");
    document = fixture("zorbax"); expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling); require(!rmdir(path), "remove blocking directory");
    file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0600); require(file >= 0, "large own file");
    for (number = 0; number < 2049; ++number) require(write(file, "blorple\n", 8) == 8, "fill large own file");
    require(!close(file), "close large own file");
    spelling = spelling_open(list_path, path, &problem);
    require(!spelling && problem && *problem, "oversized own file refused");
    { struct stat status; require(!stat(path, &status) && status.st_size == 16392, "oversized own file unchanged"); }
    /* Lines that aren't one word are passed over, and what follows still counts. */
    write_file(path, "\xEF\xBB\xBFzorb\nNew York\nbad\300\257\nblarg\n");
    spelling = session(path); document = fixture("zorb blarg qqq"); place = 0;
    expect(spelling, document, &place, "qqq", SPELLING_UNKNOWN); expect_end(spelling, document, &place);
    free_fixture(document); spelling_close(spelling);
    remove(path); memory_free(path);
}

/* Checks a long scan stopped halfway against every result from an uninterrupted scan. */
static void interrupted(void) {
    char *text = memory_resize(NULL, 22001);
    SpellingWord *baseline = memory_resize(NULL, 100 * sizeof(*baseline));
    SpellingWord word;
    Spelling *spelling;
    Document *document;
    uint32_t place = 0;
    unsigned number, count = 0, seen = 0;
    int result, stopped = 0;
    require(text && baseline, "interrupt fixture memory");
    for (number = 0; number < 4000; ++number) memcpy(text + number * 5, number % 100 == 70 ? "qqq. " : "dog. ", 5);
    text[20000] = 0; document = fixture(text); spelling = session(NULL);
    while ((result = spelling_next(spelling, document, &place, document->length, &word, NULL)) == SPELLING_FOUND) {
        require(count < 100, "baseline size"); baseline[count++] = word;
    }
    require(result == SPELLING_END, "baseline scan"); spelling_close(spelling); spelling = session(NULL);
    place = 0; stop_calls = 0; stop_after = 35;
    while ((result = spelling_next(spelling, document, &place, document->length, &word, stop_once)) != SPELLING_END) {
        if (result == SPELLING_STOPPED) { ++stopped; continue; }
        require(result == SPELLING_FOUND && seen < count, "resumed result");
        require(word.start == baseline[seen].start && word.length == baseline[seen].length &&
            word.fault == baseline[seen].fault && !strcmp(word.letters, baseline[seen].letters), "resume matches baseline"); ++seen;
    }
    require(stopped == 1 && seen == count, "stopped once and kept every result");
    spelling_close(spelling); free_fixture(document);
    memset(text, 'q', 20000); strcpy(text + 20000, " qqq"); document = fixture(text); spelling = session(NULL);
    place = 0; stop_calls = 0; stop_after = 2;
    require(spelling_next(spelling, document, &place, document->length, &word, stop_once) == SPELLING_STOPPED && place > 0,
        "stop inside overlong word");
    expect(spelling, document, &place, "qqq", SPELLING_UNKNOWN); expect_end(spelling, document, &place);
    spelling_close(spelling); free_fixture(document); memory_free(text); memory_free(baseline);
}

/* Splits a word across pieces, hides it, then changes text before the next cursor with the real editor. */
static void edits_and_cache(void) {
    Document *document = fixture("dog cat teh recieve dog");
    Editor *editor = memory_resize(NULL, sizeof(*editor));
    Spelling *spelling = session(NULL);
    uint32_t place = 0, cursor = 0, words, lookups;
    Piece piece;
    int values[MOST_PROPERTIES], number;
    require(editor != NULL, "editor allocation");
    memset(&piece, 0, sizeof(piece)); piece.source = SCRATCH; piece.place = store_add("eh", 2); piece.length = 2;
    require(pieces_replace(document, 9, 11, &piece, 1), "split candidate across pieces");
    editor_begin(editor, document); memory_free(document); document = &editor->document;
    for (number = 0; number < MOST_PROPERTIES; ++number) values[number] = MIXED;
    values[HIDDEN] = 1; require(edit_format_letters(editor, 9, 8, 11, values) == EDIT_DONE, "hidden candidate");
    expect(spelling, document, &place, "teh", SPELLING_UNKNOWN);
    require(edit_erase(editor, &cursor, 0, 4) == EDIT_DONE, "erase before cursor"); place -= 4;
    expect(spelling, document, &place, "recieve", SPELLING_UNKNOWN);
    expect_end(spelling, document, &place);
    spelling_counts(spelling, &words, &lookups);
    require(words == 5 && lookups == 4, "known cache avoids repeated dog lookup");
    editor_free(editor); memory_free(editor);
    document = fixture("dog, dOg"); place = 0;
    expect(spelling, document, &place, "dOg", SPELLING_CAPITALS);
    expect_end(spelling, document, &place); free_fixture(document); spelling_close(spelling);
}

/* A missing or corrupt list must return a sentence, and damaged records must fail during the walk. */
static void list_failures(void) {
    char *path = test_path("bad.lex");
    const char *problem = NULL;
    Spelling *spelling;
    unsigned long before = memory_in_use();
    remove(path); require(!spelling_open(path, NULL, &problem) && problem && *problem, "missing list sentence");
    write_file(path, "broken"); require(!spelling_open(path, NULL, &problem) && problem, "broken list sentence");
    require(memory_in_use() == before, "failed list opens leak no memory");
    { int input = open(list_path, O_RDONLY | O_BINARY), output = open(path, O_WRONLY | O_TRUNC | O_BINARY); char bytes[128]; int count;
      require(input >= 0 && output >= 0, "copy list");
      while ((count = read(input, bytes, sizeof(bytes))) > 0) require(write(output, bytes, (unsigned)count) == count, "copy bytes");
      require(count == 0 && !close(input) && !close(output), "close copied list"); }
    { int file = open(path, O_RDWR | O_BINARY); unsigned char header[10], bad = 255; uint32_t blocks, offset;
      require(file >= 0 && read(file, header, 10) == 10, "read copied header");
      blocks = header[8] | ((uint32_t)header[9] << 8);
      offset = 512 + ((blocks * 8 + 511) / 512) * 512;
      require(lseek(file, (long)offset, SEEK_SET) == (long)offset && write(file, &bad, 1) == 1 && !close(file), "damage first record"); }
    spelling = spelling_open(path, NULL, &problem); require(spelling != NULL, "damaged record passes header validation");
    { Document *document = fixture("aardvark"); uint32_t place = 0; SpellingWord word;
      require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_LIST_UNREADABLE && !place,
          "unreadable records reported"); free_fixture(document); }
    spelling_close(spelling);
    { Document *document = fixture("qqq"); uint32_t place = 0; Piece piece; SpellingWord word;
      spelling = session(NULL); memset(&piece, 0, sizeof(piece)); piece.source = SCRATCH;
      piece.place = NO_ROOM - 100; piece.length = 3;
      require(pieces_replace(document, 0, 3, &piece, 1), "unreadable document piece");
      require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_READ_ERROR && !place,
          "document read error reported immediately");
      spelling_close(spelling); free_fixture(document); }
    remove(path); memory_free(path);
}

#ifdef SPELLING_CHECK_FAILURES
/* Exercises every open allocation and transactional growth failures without replacing the real store or memory code. */
static void allocation_failures(void) {
    char *path = test_path("failure-own.txt");
    const char *problem = NULL;
    unsigned long before;
    int budget, successful = 0;
    Spelling *spelling;
    Document *document;
    uint32_t place = 0;
    SpellingWord word;
    write_file(path, "blorple\n");
    for (budget = 0; budget < 20; ++budget) {
        before = memory_in_use(); allocations_left = budget;
        spelling = spelling_open(list_path, path, &problem);
        allocations_left = -1;
        if (!spelling) require(problem && *problem, "allocation failure sentence");
        else { successful = 1; spelling_close(spelling); }
        require(memory_in_use() == before, "failed open allocation leak");
        if (successful) break;
    }
    require(successful && budget >= 7, "all open allocations injected");
    spelling = session(path);
    require(spelling_ignore(spelling, "qqq") && spelling_change_always(spelling, "teh", "the"), "initial choices");
    allocations_left = 0;
    require(!spelling_ignore(spelling, "zorbax"), "ignore growth failure");
    require(!spelling_change_always(spelling, "teh", "house"), "change update failure");
    require(!spelling_add(spelling, "zorbax", &problem) && problem, "own growth failure");
    allocations_left = -1;
    document = fixture("qqq zorbax teh");
    expect(spelling, document, &place, "zorbax", SPELLING_UNKNOWN);
    require(spelling_next(spelling, document, &place, document->length, &word, NULL) == SPELLING_FOUND &&
        word.fault == SPELLING_REPLACE && !strcmp(word.replacement, "the"), "failed growth preserved old choices");
    free_fixture(document); spelling_close(spelling); remove(path); memory_free(path);
}
#endif

/* Prints measurements and every unknown occurrence from a real sample, using a fresh cold session. */
static void report_document(const char *path) {
    Document *document = memory_resize(NULL, sizeof(*document));
    Spelling *spelling = session(NULL);
    SpellingWord word;
    const char *problem = NULL;
    uint32_t place = 0, words, lookups, unknown = 0;
    int result;
    require(document && word_open(document, path, &problem), problem ? problem : "open sample");
    fprintf(stderr, "%s unknown:", path);
    while ((result = spelling_next(spelling, document, &place, document->length, &word, NULL)) == SPELLING_FOUND)
        if (word.fault == SPELLING_UNKNOWN) { fprintf(stderr, " %s", word.letters); ++unknown; }
    require(result == SPELLING_END, "sample walk failed");
    spelling_counts(spelling, &words, &lookups);
    fprintf(stderr, "\n%s: %lu eligible words, %lu list look-ups, %lu unknown occurrences\n", path,
        (unsigned long)words, (unsigned long)lookups, (unsigned long)unknown);
    spelling_close(spelling); free_fixture(document);
}

/* Runs only this step's focused checks and verifies that all counted memory is returned. */
int main(int count, char **arguments) {
    int number;
    require(count >= 3, "usage: spelling_check FOLDER LIST.lex DOCUMENTS...");
    test_folder = arguments[1]; list_path = arguments[2];
    require(store_open(8) && formats_open(), "store and formats");
    word_rules(); boundaries(); repetitions(); accents(); choices(); own_words(); own_failures(); interrupted(); edits_and_cache(); list_failures();
    #ifdef SPELLING_CHECK_FAILURES
    allocation_failures();
#endif
    for (number = 3; number < count; ++number) report_document(arguments[number]);
    spelling_close(NULL); clipping_free(); formats_close(); store_close();
    require(!memory_in_use(), "all counted memory freed");
    fprintf(stderr, "spelling_check: all checks passed\n"); return 0;
}
