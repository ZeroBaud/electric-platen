/* Makes the file that Help > Manual shows from the manual in Markdown: make_help docs/manual.md ep.hlp
   It runs on the PC that builds Electric Platen. All lines are broken here, so that a slow PC only has to show them.
   Links lead to headings, as on GitHub: [words](#heading-in-small-letters). What stands before the first chapter is left out,
   and so is what stands between two remarks, <!-- ... -->: the contents, which the program makes itself, and what is no use there. src/manual_view.h says what the file looks like. It knows only the Markdown that the manual uses. */
#include "../src/manual_view.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST_LINES = 4000, MOST_TOPICS = MANUAL_TOPICS, PIECE = 4000, MOST_COLUMNS = 6, MOST_ROWS = 200, GAP = 2,
       HARD_SPACE = 4 /* A space in a link, which isn't broken over two lines. */ };
static char *lines[MOST_LINES];
static int line_count;
static struct { int line, level; char title[MANUAL_TITLE]; } topics[MOST_TOPICS];
static int topic_count;
static char names[MOST_TOPICS][MANUAL_TITLE]; /* All headings as links write them. They are read first, since links can lead further on. */
static int name_count;
static char *cells[MOST_ROWS][MOST_COLUMNS]; /* The rows of the table being read. */
static int row_count, column_count;

/* Ends with a reason. */
static void fail(const char *reason, const char *text) { fprintf(stderr, "make_help: %s: %s\n", reason, text); exit(1); }

/* A copy of some letters. */
static char *copy(const char *text, size_t length) {
    char *made = malloc(length + 1);
    if (!made) fail("no memory", "");
    memcpy(made, text, length);
    made[length] = 0;
    return made;
}

/* Adds letters to a text of PIECE bytes. */
static void append(char *text, const char *more) {
    if (strlen(text) + strlen(more) >= PIECE) fail("this line is too long", text);
    strcat(text, more);
}

/* Adds one letter so many times. */
static void repeat(char *text, const char *letter, int count) { while (count-- > 0) append(text, letter); }

/* Adds a text that is all bold. */
static void append_bold(char *text, const char *more) {
    static const char mark[] = {MANUAL_BOLD, 0};
    append(text, mark);
    append(text, more);
    append(text, mark);
}

/* The columns that a text takes on the screen: marks for looks take none. */
static int columns(const char *text) {
    int count = 0;
    int is_link = 0;
    for (; *text; ++text) {
        if (*text == MANUAL_LINK) { is_link = !is_link; if (is_link) text += 2; continue; }
        count += (*text & 0xC0) != 0x80 && ((unsigned char)*text >= 32 || *text == HARD_SPACE);
    }
    return count;
}

/* Adds a finished line. */
static void add_line(const char *text) {
    size_t length = strlen(text);
    while (length && text[length - 1] == ' ') --length;
    if (line_count == MOST_LINES) fail("too many lines", text);
    if (length >= MANUAL_LINE) fail("this line is too long", text);
    lines[line_count] = copy(text, length);
    for (text = lines[line_count++]; (text = strchr(text, HARD_SPACE)) != NULL; ) *(char *)text = ' ';
}

/* An empty line, but never two of them, nor one at the beginning. */
static void add_gap(void) { if (line_count && *lines[line_count - 1]) add_line(""); }

/* The name by which a link finds a heading: small letters, "-" for spaces, and no other signs. */
static void name_heading(const char *text, char *name) {
    for (; *text; ++text) {
        const char letter = *text >= 'A' && *text <= 'Z' ? (char)(*text + 32) : *text;
        if (letter == ' ') *name++ = '-';
        else if ((letter >= 'a' && letter <= 'z') || (letter >= '0' && letter <= '9') || letter == '-' || letter == '_') *name++ = letter;
    }
    *name = 0;
}

/* Puts the beginning of a link: the mark and its topic's number. */
static void begin_link(char *made, int number) {
    made[0] = MANUAL_LINK;
    made[1] = (char)(MANUAL_DIGIT + number / 64);
    made[2] = (char)(MANUAL_DIGIT + number % 64);
}

/* Reads "[words](#name)" and writes it with the marks of the file. Returns how many bytes that took, and moves `*text` to the end. */
static int read_link(const char **text, char *made) {
    const char *words = *text + 1, *middle = strstr(words, "](#"), *end = middle ? strchr(middle, ')') : NULL;
    int number, length = 3;
    if (!end) fail("this isn't a link to a heading", *text);
    for (number = 0; number < name_count; ++number)
        if (strlen(names[number]) == (size_t)(end - middle - 3) && !strncmp(names[number], middle + 3, (size_t)(end - middle - 3))) break;
    if (number == name_count) fail("no such heading", *text);
    begin_link(made, number);
    for (; words < middle; ++words) made[length++] = *words == ' ' ? HARD_SPACE : *words;
    made[length++] = MANUAL_LINK;
    *text = end;
    return length;
}

/* Turns **bold**, `code` and links into the marks of the file. */
static char *with_marks(const char *text) {
    char made[PIECE];
    int length = 0, is_code = 0;
    for (; *text; ++text) {
        if (length >= PIECE - 100) fail("this paragraph is too long", text);
        if (*text == '`') { made[length++] = MANUAL_CODE; is_code = !is_code; }
        else if (!is_code && text[0] == '*' && text[1] == '*') { made[length++] = MANUAL_BOLD; ++text; }
        else if (!is_code && *text == '[' && strstr(text, "](") && strstr(text, "](") < strchr(text + 1, ']') + 1) length += read_link(&text, made + length);
        else made[length++] = *text;
    }
    return copy(made, (size_t)length);
}

/* Takes as many words as fit in some columns and puts them in `line`. Returns the rest of the text. A look that goes on in the
   next line ends here and begins there again: each line can then be shown by itself. */
static const char *take_words(const char *text, int width, char *line, int *look) {
    const char *end, *place;
    int length = 0;
    while (*text == ' ') ++text;
    end = place = text;
    for (;;) { /* `place` goes from word to word. */
        const char *next = place;
        int more;
        while (*next && *next != ' ') ++next;
        { char *part = copy(text, (size_t)(next - text)); more = columns(part); free(part); }
        if (more > width && end != text) break;
        if (more > width) fail("this word is too long", text);
        end = next;
        while (*next == ' ') ++next;
        if (!*next) { place = next; break; }
        place = next;
    }
    if (*look) line[length++] = (char)*look;
    for (; text < end; ++text) {
        line[length++] = *text;
        if (*text == MANUAL_LINK) { do line[length++] = *++text; while (*text != MANUAL_LINK); continue; }
        if (*text == MANUAL_BOLD || *text == MANUAL_CODE) *look = *look == *text ? 0 : *text;
    }
    if (*look) line[length++] = (char)*look;
    line[length] = 0;
    while (*end == ' ') ++end;
    return end;
}

/* Breaks a paragraph into lines. The first begins with `mark`, such as "- ", and the others stand below its text. */
static void add_paragraph(const char *mark, const char *text) {
    char *marked = with_marks(text), line[PIECE], whole[PIECE];
    const char *rest = marked;
    const int indent = columns(mark);
    int look = 0, is_first = 1;
    while (*rest) {
        rest = take_words(rest, MANUAL_WIDTH - indent, line, &look);
        *whole = 0;
        if (is_first) append(whole, mark);
        else repeat(whole, " ", indent);
        append(whole, line);
        add_line(whole);
        is_first = 0;
    }
    free(marked);
}

/* Writes "See also: [one](#one), [two](#two)" as a list, with each link in a line of its own. */
static void add_see_also(const char *text) {
    char whole[PIECE] = "";
    add_gap();
    append_bold(whole, "See also");
    add_line(whole);
    while ((text = strchr(text, '[')) != NULL) {
        const char *end = strchr(text, ')');
        char *link;
        if (!end) fail("this isn't a link", text);
        link = copy(text, (size_t)(end + 1 - text));
        add_paragraph("  \xE2\x96\xBA ", link);
        free(link);
        text = end;
    }
}

/* A heading is also a topic of the contents. The title of the whole manual isn't. */
static void add_heading(const char *text) {
    int level = 0;
    char whole[PIECE] = "";
    while (*text == '#') { ++level; ++text; }
    while (*text == ' ') ++text;
    add_gap();
    if (level > 1) {
        if (topic_count == MOST_TOPICS || strlen(text) >= MANUAL_TITLE) fail("too many or too long headings", text);
        topics[topic_count].line = line_count;
        topics[topic_count].level = level - 2;
        strcpy(topics[topic_count++].title, text);
    }
    append_bold(whole, text);
    add_line(whole);
    if (level < 3) {
        *whole = 0;
        repeat(whole, "\xE2\x95\x90", columns(text)); /* A double line. */
        add_line(whole);
    }
    add_gap();
}

/* Reads a row of a table. The one below the heads has only dashes, and is left out. */
static void read_row(const char *text) {
    int column = 0;
    if (!strncmp(text, "|---", 4)) return;
    if (row_count == MOST_ROWS) fail("too many rows", text);
    for (++text; *text; ) {
        const char *end = strchr(text, '|');
        char *cell;
        if (!end || column == MOST_COLUMNS) fail("this isn't a row of a table", text);
        while (*text == ' ') ++text;
        { size_t length = (size_t)(end - text); while (length && text[length - 1] == ' ') --length; cell = copy(text, length); }
        cells[row_count][column++] = with_marks(cell);
        free(cell);
        text = end + 1;
    }
    if (row_count && column != column_count) fail("a row has another number of cells", cells[row_count][0]);
    column_count = column;
    ++row_count;
}

/* Writes the table that was read, with its columns side by side. If it is too wide, the widest column gets narrower. */
static void add_table(void) {
    int widths[MOST_COLUMNS] = {0}, row, column, total = -GAP;
    if (!row_count) return;
    for (column = 0; column < column_count; ++column) {
        for (row = 0; row < row_count; ++row) if (columns(cells[row][column]) > widths[column]) widths[column] = columns(cells[row][column]);
        total += widths[column] + GAP;
    }
    for (; total > MANUAL_WIDTH; --total) {
        int widest = 0;
        for (column = 1; column < column_count; ++column) if (widths[column] > widths[widest]) widest = column;
        --widths[widest];
    }
    add_gap();
    for (row = 0; row < row_count; ++row) {
        const char *rest[MOST_COLUMNS];
        int looks[MOST_COLUMNS] = {0}, is_more = 1;
        for (column = 0; column < column_count; ++column) rest[column] = cells[row][column];
        while (is_more) {
            char whole[PIECE] = "", part[PIECE];
            is_more = 0;
            for (column = 0; column < column_count; ++column) {
                *part = 0;
                if (*rest[column]) rest[column] = take_words(rest[column], widths[column], part, &looks[column]);
                if (row) append(whole, part);
                else append_bold(whole, part);
                if (column + 1 < column_count) repeat(whole, " ", widths[column] - columns(part) + GAP);
                if (*rest[column]) is_more = 1;
            }
            add_line(whole);
        }
        if (!row) {
            char whole[PIECE] = "";
            repeat(whole, "\xE2\x94\x80", total); /* A thin line. */
            add_line(whole);
        }
    }
    add_gap();
    for (row = 0; row < row_count; ++row) for (column = 0; column < column_count; ++column) free(cells[row][column]);
    row_count = 0;
}

/* The width of a list's mark at the beginning of a line, such as "- " or "12. ", or 0. */
static int list_mark(const char *text) {
    int length = 0;
    if (!strncmp(text, "- ", 2)) return 2;
    while (text[length] >= '0' && text[length] <= '9') ++length;
    return length && !strncmp(text + length, ". ", 2) ? length + 2 : 0;
}

/* Reads the headings of all topics. */
static void read_headings(FILE *file) {
    char text[1000];
    int is_example = 0, is_skipped = 0;
    while (fgets(text, sizeof text, file)) {
        const char *title = text;
        text[strcspn(text, "\r\n")] = 0;
        if (!strncmp(text, "<!--", 4)) is_skipped = !is_skipped;
        if (!strncmp(text, "```", 3)) is_example = !is_example;
        if (is_example || is_skipped || strncmp(text, "##", 2)) continue;
        while (*title == '#') ++title;
        while (*title == ' ') ++title;
        if (name_count == MOST_TOPICS || strlen(title) >= MANUAL_TITLE) fail("too many or too long headings", title);
        name_heading(title, names[name_count++]);
    }
    rewind(file);
}

/* Reads the manual and makes its lines. */
static void read_manual(FILE *file) {
    char text[1000], paragraph[PIECE] = "", mark[16] = "";
    int is_example = 0, is_skipped = 0;
    for (;;) {
        const int is_end = !fgets(text, sizeof text, file);
        const char *start = text;
        int width, starts_block;
        if (is_end) *text = 0;
        text[strcspn(text, "\r\n")] = 0;
        if (!strncmp(text, "<!--", 4)) { is_skipped = !is_skipped; continue; }
        if (!is_end && (is_skipped || (!topic_count && strncmp(text, "## ", 3)))) continue;
        if (is_example && !is_end) {
            if (!strncmp(text, "```", 3)) { is_example = 0; add_gap(); continue; }
            { /* A thin bar that DOS hasn't got becomes a usual line. The last column is the scroll bar's. */
                char whole[PIECE] = "", letter[5];
                while (*start && columns(whole) < MANUAL_EXAMPLE) {
                    int length = 1;
                    while (length < 4 && (start[length] & 0xC0) == 0x80) ++length;
                    memcpy(letter, start, (size_t)length);
                    letter[length] = 0;
                    append(whole, strcmp(letter, "\xE2\x96\x8F") ? letter : "\xE2\x94\x82");
                    start += length;
                }
                add_line(whole);
            }
            continue;
        }
        while (*start == ' ') ++start;
        width = list_mark(start);
        starts_block = !*start || *start == '#' || *start == '|' || width || !strncmp(start, "```", 3);
        if (starts_block && *paragraph) {
            if (strncmp(paragraph, "See also: ", 10)) add_paragraph(mark, paragraph);
            else add_see_also(paragraph);
            *paragraph = *mark = 0;
        }
        if (*start != '|') add_table();
        if (is_end) return;
        if (!strncmp(start, "```", 3)) { is_example = 1; add_gap(); }
        else if (!*start) add_gap();
        else if (*start == '#') add_heading(start);
        else if (*start == '|') read_row(start);
        else {
            if (strlen(paragraph) + strlen(start) + 2 >= PIECE) fail("this paragraph is too long", start);
            if (width) { memcpy(mark, start, (size_t)width); mark[width] = 0; start += width; }
            if (*paragraph) strcat(paragraph, " ");
            strcat(paragraph, start);
        }
    }
}

/* Writes a number with its lower bytes first. */
static void put_number(FILE *file, unsigned long number, int bytes) { for (; bytes; --bytes, number >>= 8) putc((int)(number & 255), file); }

int main(int count, char **arguments) {
    FILE *file;
    unsigned long place;
    int number;
    if (count != 3) { fputs("make_help MANUAL.md OUTPUT.hlp\n", stderr); return 2; }
    file = fopen(arguments[1], "rb");
    if (!file) fail("can't be read", arguments[1]);
    read_headings(file);
    read_manual(file);
    fclose(file);
    while (line_count && !*lines[line_count - 1]) --line_count;
    file = fopen(arguments[2], "wb");
    if (!file) fail("can't be written", arguments[2]);
    put_number(file, MANUAL_MARK, 2);
    put_number(file, (unsigned long)line_count, 2);
    put_number(file, (unsigned long)topic_count, 2);
    for (number = 0; number < topic_count && strcmp(topics[number].title, "Index"); ++number) {}
    if (number == topic_count) fail("it has no chapter", "Index");
    put_number(file, (unsigned long)number, 2);
    for (number = 0; number < topic_count; ++number) {
        char title[MANUAL_TITLE] = "";
        strcpy(title, topics[number].title);
        put_number(file, (unsigned long)topics[number].line, 2);
        put_number(file, (unsigned long)topics[number].level, 2);
        fwrite(title, 1, sizeof title, file);
    }
    place = MANUAL_HEAD + (unsigned long)topic_count * MANUAL_TOPIC + ((unsigned long)line_count + 1) * 4;
    for (number = 0; number <= line_count; ++number) {
        put_number(file, place, 4);
        if (number < line_count) place += strlen(lines[number]);
    }
    for (number = 0; number < line_count; ++number) fputs(lines[number], file);
    if (ferror(file) || fclose(file)) fail("can't be written", arguments[2]);
    return 0;
}
