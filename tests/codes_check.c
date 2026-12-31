/* Checks printer codes against hand-copied rows, then tries malformed and randomly damaged descriptions. */
#include "../src/printer.c"
#include <assert.h>
#include <stdio.h>

/* The check chooses its printer directly, without remembered settings. */
int settings_read(const char *name, char *value, size_t room) { (void)name; (void)value; (void)room; return 0; }

/* Compares a code with bytes copied by hand from the description. */
static void same_code(const PrinterCode *code, const uint16_t *bytes, size_t count) {
    assert(code->count == count && !memcmp(code->bytes, bytes, count * sizeof *bytes));
}

/* Writes a disposable description in the folder supplied by the check runner. */
static void write_copy(const char *path, const void *bytes, size_t length, const char *extra) {
    FILE *file = fopen(path, "wb");
    assert(file);
    assert(fwrite(bytes, 1, length, file) == length);
    if (extra) assert(fputs(extra, file) >= 0);
    assert(!fclose(file));
}

/* Reads a description that must fail, and verifies that even its partial codes have been freed. */
static void wrong_codes(void) {
    PrinterCodes codes;
    unsigned long before = memory_in_use();
    assert(printer_codes_read(&codes));
    assert(!codes.font_codes && !codes.fonts && memory_in_use() == before);
}

/* Supplies repeatable random numbers, independent of the host C library. */
static uint32_t random_number(uint32_t *state) {
    *state = *state * 1664525UL + 1013904223UL;
    return *state;
}

/* Checks a real description, code-free printers, malformed rows, and 200 damaged copies. */
int main(int count, char **arguments) {
    static const uint16_t bold[] = {27, 31}, unbold[] = {27, 32}, condensed[] = {27, 15, 27, 20};
    static const uint16_t place[] = {27, 16, CODE_HIGH, CODE_LOW}, nlq[] = {27, 15, 27, 18};
    static const uint16_t begin[] = {27, 21, 13, 27, 72, 0, 27, 19, 27, 54, 27, 52, 66}, finish[] = {27, 19, 27, 54};
    static const uint16_t line[] = {27, 64, CODE_LOW};
    static const char base[] = "ep-printer-fonts 1\nname \"Check\"\nfont 0 \"Pica\" 10 24\nbegin 27 21 # start\nselect 0 27 19 # choose\n";
    static const char *const wrong[] = {
        "letters 438 128 255\n", "letters 437 127 255\n", "letters 850 200 199\n", "begin 1\n", "select 0 2\n",
        "select 1 27\n", "twice 1\n", "twice 0\ntwice 0\n", "look bold 1 end 2\nlook bold 3 end 4\n",
        "look bold 1 2 3 4 5 6 7 8 9 end 1 2 3 4 5 6 7 8\n", "look unknown 1 end 2\n", "look bold 1 2\n", "look bold end 2\n", "look bold 1 end\n",
        "finish 256\n", "finish high\n", "finish low\n", "finish 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17\n",
        "line-height 144 high\n", "line-height 0 low\n", "place 1 60 low\n", "place 0 65536 low\n",
        "paper-start -1 0\n", "paper-start 2147483648 0\n", "paper-start 0 0 extra\n",
        "finish 99999999999999999999999999999999999999999999999999999999999999999999999999\n",
        "finish 1\nfinish 2\n", "letters 437 128 255\nletters 850 128 255\n",
        "place 0 60 high low\nplace 0 60 high low\n", "line-height 144 low\nline-height 144 low\n",
        "place-step 0 60\n", "place 0 60 low\nplace-step 0 60\n", "place 0 60 low\nplace-step 1 60\n", "place 0 60 low\nplace-step 0 0\n",
        "paper-start 0 0\npaper-start 0 0\n", "look italic 1 end 2 high\n",
        "line-width 0\n", "line-width -1\n", "line-width 2147483648\n", "line-width 1 extra\n", "line-width 1\nline-width 2\n"
    };
    static char original[10000], damaged[10000], path[FOLDER_ROOM];
    PrinterCodes codes;
    FILE *file;
    size_t length, trial;
    unsigned long before;
    uint32_t state = 133437UL;
    assert(count == 2 && strlen(arguments[1]) + 12 < sizeof path);
    assert(!printer_begin("ep"));
    assert(!printer_choose("dmp133.epf"));
    assert(printer_has_codes() && printer_has_codes());
    assert(!printer_codes_read(&codes));
    same_code(&codes.begin, begin, sizeof begin / sizeof *begin);
    same_code(&codes.finish, finish, sizeof finish / sizeof *finish);
    same_code(&codes.look_begins[LOOK_BOLD_CODE], bold, sizeof bold / sizeof *bold);
    same_code(&codes.look_ends[LOOK_BOLD_CODE], unbold, sizeof unbold / sizeof *unbold);
    same_code(&printer_font_code(&codes, 2)->select, condensed, sizeof condensed / sizeof *condensed);
    assert(printer_font_code(&codes, 2)->prints_twice && !printer_font_code(&codes, 0)->prints_twice);
    same_code(&printer_font_code(&codes, 16)->select, nlq, sizeof nlq / sizeof *nlq);
    assert(printer_font_code(&codes, 16)->number == 3 && printer_font_code(&codes, -1)->number == 0);
    same_code(&codes.place, place, sizeof place / sizeof *place);
    same_code(&codes.line_height, line, sizeof line / sizeof *line);
    assert(codes.place_font == 0 && codes.place_unit == 60 && codes.line_unit == 144);
    assert(codes.fonts == 8 && codes.code_page == 437 && codes.first_letter == 160 && codes.last_letter == 254);
    assert(codes.left == 720 && codes.top == 0 && codes.line_width == 11520);
    printer_codes_free(&codes);
    assert(!printer_breaks(1));
    assert(printer_fixed_width(16, 24) == 144);
    assert(!printer_breaks(0));
    assert(!printer_choose("pdf.epf") && !printer_has_codes());
    wrong_codes();
    assert(!printer_choose("tty.epf") && !printer_has_codes());
    wrong_codes();
    printer_use_plain();
    assert(!printer_has_codes());
    wrong_codes();
    file = fopen("printers/dmp133.epf", "rb");
    assert(file);
    length = fread(original, 1, sizeof original, file);
    assert(length > 0 && length < sizeof original && !ferror(file));
    assert(!fclose(file));
    printer_end();
    printer_folder = memory_resize(NULL, strlen(arguments[1]) + 2);
    assert(printer_folder);
    strcpy(printer_folder, arguments[1]);
    strcat(printer_folder, "/");
    strcpy(path, printer_folder);
    strcat(path, "codes.epf");
    write_copy(path, original, length, NULL);
    assert(!printer_choose("codes.epf"));
    before = memory_in_use();
    for (trial = 0; trial < 200; ++trial) {
        size_t size = length, position = random_number(&state) % length;
        const char *problem;
        memcpy(damaged, original, length);
        if (trial & 1) size = position;
        else damaged[position] ^= (char)(1 + random_number(&state) % 255);
        write_copy(path, damaged, size, NULL);
        problem = printer_codes_read(&codes);
        if (!problem) printer_codes_free(&codes);
        else assert(!codes.font_codes && !codes.fonts);
        assert(memory_in_use() == before);
    }
    write_copy(path, base, sizeof base - 1, NULL);
    assert(!printer_codes_read(&codes));
    assert(!codes.finish.count && !codes.place.count && !codes.line_height.count && !codes.code_page);
    assert(!codes.first_letter && !codes.last_letter && !codes.left && !codes.top && !codes.line_width);
    printer_codes_free(&codes);
    for (trial = 0; trial < sizeof wrong / sizeof *wrong; ++trial) {
        write_copy(path, base, sizeof base - 1, wrong[trial]);
        assert(!printer_choose("codes.epf")); /* Normal reads skip even invalid code rows. */
        wrong_codes();
    }
    write_copy(path, base, sizeof base - 1, "font 1 \"Elite\" 12 20\n");
    wrong_codes();
    write_copy(path, base, (size_t)(strstr(base, "begin") - base), "select 0 1\n");
    wrong_codes();
    write_copy(path, "select 0 1\n", 11, base);
    wrong_codes();
    write_copy(path, base, sizeof base - 1,
        "letters 850 128 255 # comment\nfinish 0 # comment\nlook bold 1 2 3 4 5 6 7 8 end 1 2 3 4 5 6 7 8 # comment\n"
        "twice 0 # comment\nplace 0 65535 high low # comment\nline-height 65535 low # comment\npaper-start 2147483647 0 # comment\n"
        "line-width 2147483647 # comment\n");
    assert(!printer_codes_read(&codes) && codes.code_page == 850 && codes.left == 2147483647L);
    assert(codes.line_width == 2147483647L);
    printer_codes_free(&codes);
    write_copy(path, base, sizeof base - 1, "line-width 1\n");
    assert(!printer_codes_read(&codes) && codes.line_width == 1);
    printer_codes_free(&codes);
    printer_end();
    assert(!memory_in_use());
    assert(!remove(path));
    puts("same");
    return 0;
}
