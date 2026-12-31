/* Help > Manual: a page for each topic, with the contents, the index, a search and links. Only the lines on the screen are read. */
#include "manual_view.h"
#include "dialog.h"
#include "printer.h"
#include "store.h"

#include <string.h>

enum { PATH_ROOM = 260, LEFT_EDGE = 1, MOST_PLACES = 16, WORDS_ROOM = 41, MOST_WORDS = 8, MOST_LINKS = 8, NO_LINK = -1, NO_CHAPTER = 255,
       HEAD_ROWS = 2 /* The rows above the text or list, for its heading. */ };
enum { SHOWS_CONTENTS, SHOWS_FOUND, SHOWS_TOPIC };
/* The look of a letter: MANUAL_BOLD, MANUAL_CODE, or IS_LINK + the number of its link in the line. IS_FOUND is added to it. */
enum { IS_LINK = 16, IS_FOUND = 64 };

/* Where the user is, or was: what is shown, its topic, the first line in sight, the chosen entry of a list,
   and the chapter whose topics the contents show, or NO_CHAPTER. */
typedef struct { uint8_t shows, topic, chapter; int first, chosen; } Place;

/* A line without its marks. */
typedef struct {
    char text[MANUAL_LINE];
    uint8_t looks[MANUAL_LINE], targets[MOST_LINKS];
    int length, link_count;
} Line;

typedef struct {
    int file, line_count, topic_count, index_topic;
    Place now, places[MOST_PLACES];
    int place_count;
    int start, total;              /* The first line of the topic, and how many lines or entries there are. */
    int link_line, link;           /* The chosen link: its line, and its number there or NO_LINK. */
    uint8_t found[MANUAL_TOPICS];  /* The topics that a search found. */
    int found_count;
    uint8_t listed[MANUAL_TOPICS]; /* The topics in the list on the screen. */
    uint8_t parts[MANUAL_TOPICS];  /* 1 for a topic in a chapter, 0 for the chapter itself. */
    char words[WORDS_ROOM];        /* What was searched for, in small letters. */
    const char *message;           /* For the bottom line, once. */
    int top, height, width;        /* The first row of the text or list, how many rows it has, and the screen's columns. */
    int grab;                      /* What the mouse holds of the scroll bar: see mouse_bar(). */
    int is_damaged;
} ManualView;

/* The words of the top row, which looks like the menu bar. Their first letters are the keys that do the same as a click. */
static const char *const title_words[] = {" Contents ", " Index ", " Search ", " Back "};
enum { TITLE_WORDS = 4 };

static Place left_at;   /* Where the user was when the manual was closed. */

/* ---- Reading the file ---- */

/* Makes a number of bytes, the lower byte first. */
static uint32_t number_of(const uint8_t *bytes, int count) {
    uint32_t number = 0;
    while (count) number = number << 8 | bytes[--count];
    return number;
}

/* Reads a number of 2 bytes. */
static int read_number(ManualView *view, uint32_t place) {
    uint8_t bytes[2];
    if (!store_read(view->file, place, bytes, 2)) { view->is_damaged = 1; return 0; }
    return (int)number_of(bytes, 2);
}

/* Where a topic is in the file. */
static uint32_t topic_place(int number) { return MANUAL_HEAD + (uint32_t)number * MANUAL_TOPIC; }

/* The line where a topic begins. For the one after the last, the number of lines. */
static int topic_line(ManualView *view, int number) {
    int line = number < view->topic_count ? read_number(view, topic_place(number)) : view->line_count;
    if (line < 0 || line > view->line_count) { view->is_damaged = 1; line = 0; }
    return line;
}

/* The chapter that a topic belongs to. */
static int chapter_of(const ManualView *view, int number) {
    while (number > 0 && view->parts[number]) --number;
    return number;
}

/* 1 for a chapter with topics. The index has none: it is a page itself. */
static int has_topics(const ManualView *view, int number) {
    return !view->parts[number] && number + 1 < view->topic_count && view->parts[number + 1];
}

/* Reads a line and takes its marks apart. */
static void read_line(ManualView *view, int number, Line *line) {
    uint8_t places[8];
    uint32_t start, end;
    int length, from, look = 0;
    line->length = line->link_count = 0;
    if (number < 0 || number >= view->line_count) return;
    if (!store_read(view->file, topic_place(view->topic_count) + (uint32_t)number * 4, places, 8)) { view->is_damaged = 1; return; }
    start = number_of(places, 4);
    end = number_of(places + 4, 4);
    if (end < start || end - start >= MANUAL_LINE || !store_read(view->file, start, line->text, (size_t)(end - start))) {
        view->is_damaged = 1;
        return;
    }
    length = (int)(end - start);
    for (from = 0; from < length; ++from) { /* The text moves together over the marks. */
        const char letter = line->text[from];
        if (letter == MANUAL_BOLD || letter == MANUAL_CODE) look = look == letter ? 0 : letter;
        else if (letter == MANUAL_LINK && look >= IS_LINK) look = 0;
        else if (letter == MANUAL_LINK) {
            int target;
            if (from + 2 >= length || line->link_count == MOST_LINKS) { view->is_damaged = 1; return; }
            target = (line->text[from + 1] - MANUAL_DIGIT) * 64 + line->text[from + 2] - MANUAL_DIGIT;
            if (target < 0 || target >= view->topic_count) { view->is_damaged = 1; return; }
            from += 2;
            line->targets[line->link_count] = (uint8_t)target;
            look = IS_LINK + line->link_count++;
        } else {
            line->text[line->length] = letter;
            line->looks[line->length++] = (uint8_t)look;
        }
    }
}

/* Opens the file and looks whether it can be the manual. */
static int open_manual(ManualView *view) {
    char path[PATH_ROOM];
    uint32_t size;
    memset(view, 0, sizeof *view);
    view->link = NO_LINK;
    printer_beside("ep.hlp", path, sizeof path);
    view->file = store_open_file(path, &size);
    if (view->file < 0) return 0;
    if (size > MANUAL_HEAD && read_number(view, 0) == MANUAL_MARK) {
        view->line_count = read_number(view, 2);
        view->topic_count = read_number(view, 4);
        view->index_topic = read_number(view, 6);
        if (view->line_count > 0 && view->topic_count > 0 && view->topic_count <= MANUAL_TOPICS && !view->is_damaged &&
            view->index_topic >= 0 && view->index_topic < view->topic_count &&
            topic_place(view->topic_count) + ((uint32_t)view->line_count + 1) * 4 < size) {
            int number;
            for (number = 0; number < view->topic_count; ++number) view->parts[number] = read_number(view, topic_place(number) + 2) != 0;
            if (!view->is_damaged) return 1;
        }
    }
    store_release_file(view->file);
    return 0;
}

/* ---- Going to places ---- */

/* Finds out what the place has, and keeps the rows on the screen within it. */
static void settle(ManualView *view) {
    int height;
    screen_size(&height, &view->width);
    view->top = 1 + HEAD_ROWS;
    view->height = height > view->top + 2 ? height - view->top - 1 : 1;
    view->start = view->total = 0;
    if (view->now.shows == SHOWS_CONTENTS) { /* All chapters, and the topics of the open one. */
        int number;
        for (number = 0; number < view->topic_count; ++number)
            if (!view->parts[number] || chapter_of(view, number) == view->now.chapter) view->listed[view->total++] = (uint8_t)number;
    } else if (view->now.shows == SHOWS_FOUND) {
        view->total = view->found_count;
        memcpy(view->listed, view->found, (size_t)view->found_count);
    } else {
        /* Its first lines are its title, for a chapter underlined, and an empty line. The heading shows it instead. */
        view->start = topic_line(view, view->now.topic) + (view->parts[view->now.topic] ? 2 : 3);
        view->total = topic_line(view, view->now.topic + 1) - view->start;
        if (view->total < 0) { view->is_damaged = 1; view->total = 0; }
    }
    if (view->now.first > view->total - view->height) view->now.first = view->total - view->height;
    if (view->now.first < 0) view->now.first = 0;
}

/* Remembers this place for Back. The oldest is forgotten if there are too many. */
static void remember(ManualView *view) {
    if (view->place_count == MOST_PLACES) memmove(view->places, view->places + 1, --view->place_count * sizeof *view->places);
    view->places[view->place_count++] = view->now;
}

/* Shows a topic from its beginning. */
static void show_topic(ManualView *view, int number) {
    view->now.shows = SHOWS_TOPIC;
    view->now.topic = (uint8_t)number;
    view->now.first = 0;
    view->link = NO_LINK;
    settle(view);
}

/* Moves the bar of a list, and the rows if it would leave the screen. */
static void choose(ManualView *view, int number) {
    if (number >= view->total) number = view->total - 1;
    if (number < 0) number = 0;
    view->now.chosen = number;
    if (view->now.first > number) view->now.first = number;
    if (view->now.first < number - view->height + 1) view->now.first = number - view->height + 1;
}

/* Puts the bar of the contents on a topic. */
static void choose_topic(ManualView *view, int topic) {
    int entry = 0;
    while (entry + 1 < view->total && view->listed[entry] != topic) ++entry;
    choose(view, entry);
}

/* Shows the topics of a chapter in the contents, or hides them. Only one chapter is open, so that the list stays short. */
static void open_chapter(ManualView *view, int chapter, int is_open) {
    view->now.chapter = (uint8_t)(is_open ? chapter : NO_CHAPTER);
    settle(view);
    if (is_open) { /* As many of its topics as possible come into sight. */
        choose_topic(view, chapter);
        while (view->now.chosen + 1 < view->total && view->parts[view->listed[view->now.chosen + 1]]) choose(view, view->now.chosen + 1);
    }
    choose_topic(view, chapter);
}

/* Shows the contents, with the bar on the topic that was being read, or what was found. */
static void show_list(ManualView *view, int shows) {
    view->now.shows = (uint8_t)shows;
    view->now.first = view->now.chosen = 0;
    if (shows == SHOWS_CONTENTS) view->now.chapter = (uint8_t)chapter_of(view, view->now.topic);
    settle(view);
    if (shows == SHOWS_CONTENTS) choose_topic(view, view->now.topic);
}

/* Goes back to the place before, or to the contents. */
static void go_back(ManualView *view) {
    if (view->place_count) view->now = view->places[--view->place_count];
    else if (view->now.shows != SHOWS_CONTENTS) show_list(view, SHOWS_CONTENTS);
    view->link = NO_LINK;
}

/* ---- Searching ---- */

/* Marks the words of the search in a line. Returns which of them are there, a bit for each. */
static unsigned mark_words(const ManualView *view, Line *line) {
    const char *word = view->words;
    unsigned bits = 0, bit = 1;
    while (*word) {
        int length = 0, place;
        while (word[length] && word[length] != ' ') ++length;
        for (place = 0; length && place + length <= line->length; ++place) {
            int same = 0;
            while (same < length && (char)small_letter((uint8_t)line->text[place + same]) == word[same]) ++same;
            if (same < length) continue;
            bits |= bit;
            while (same) line->looks[place + --same] |= IS_FOUND;
        }
        word += length;
        while (*word == ' ') ++word;
        bit <<= 1;
    }
    return bits;
}

/* The bits of all words in the search. */
static unsigned all_words(const ManualView *view) {
    const char *word = view->words;
    unsigned bits = 1;
    for (; *word; ++word) if (*word == ' ') bits = bits << 1 | 1;
    return bits;
}

/* Finds the topics that have all the words. Those with all of them in the title come first. */
static void find_topics(ManualView *view) {
    const unsigned wanted = all_words(view);
    int entry, number, title_count = 0;
    Line line;
    hint_draw("Searching...");
    screen_show();
    view->found_count = 0;
    for (number = 0; number < view->topic_count && !view->is_damaged; ++number) {
        const int start = topic_line(view, number), end = topic_line(view, number + 1);
        unsigned bits = 0;
        int row, is_title = 0;
        if (!view->parts[number]) continue; /* The index only names other topics. */
        for (row = start; row < end && bits != wanted && !view->is_damaged; ++row) {
            read_line(view, row, &line);
            bits |= mark_words(view, &line);
            if (row == start) is_title = bits == wanted;
        }
        if (bits == wanted) view->found[view->found_count++] = (uint8_t)number;
        if (bits == wanted && is_title) { /* Moves up behind the other titles. */
            for (entry = view->found_count - 1; entry > title_count; --entry) view->found[entry] = view->found[entry - 1];
            view->found[title_count++] = (uint8_t)number;
        }
    }
}

/* Goes to the next line of this topic with a word of the search, and then to the next topic that was found. */
static void find_next(ManualView *view, int from) {
    int entry, row;
    Line line;
    if (!view->found_count) { view->message = "Nothing to find yet. Press Ctrl+F to search."; return; }
    if (view->now.shows == SHOWS_TOPIC) {
        for (row = from; row < view->total && !view->is_damaged; ++row) {
            read_line(view, view->start + row, &line);
            if (mark_words(view, &line)) { view->now.first = row; view->link = NO_LINK; return; }
        }
        for (entry = 0; entry < view->found_count && view->found[entry] != view->now.topic; ++entry) {}
        entry = entry + 1 < view->found_count ? entry + 1 : 0;
    } else entry = view->now.shows == SHOWS_FOUND ? view->now.chosen : 0;
    remember(view);
    show_topic(view, view->found[entry]);
}

/* Asks for the words. Returns 0 if the user gives up. */
static int ask_words(ManualView *view) {
    static const char *const buttons[] = {"Search", "Cancel", NULL};
    enum { BOX_WIDTH = 60, BOX_HEIGHT = 9, FIELD_AT = 16, FIELD, SEARCH, CANCEL };
    const int top = view->top + view->height / 2 - 5, left = (view->width - BOX_WIDTH) / 2;
    char typed[WORDS_ROOM];
    int length, focus = FIELD, is_marked = 1, kept = 0, place;
    strcpy(typed, view->words);
    length = (int)strlen(typed);
    for (;;) {
        int control = -1;
        uint32_t key;
        panel_draw(top, left, BOX_HEIGHT, BOX_WIDTH, "Search the manual");
        screen_write(top + 3, left + 2, "Words to find:", 14, color_for(COLOR_BOX));
        well_draw(top + 3, left + FIELD_AT + 1, 1, WORDS_ROOM, 0, 0);
        screen_fill(top + 3, left + FIELD_AT + 1, WORDS_ROOM, ' ', color_for(COLOR_FIELD));
        screen_write(top + 3, left + FIELD_AT + 1, typed, (size_t)length, color_for(is_marked && focus == FIELD ? COLOR_BOX_CHOSEN : COLOR_FIELD));
        control_place(0, top + 3, left + FIELD_AT + 1, WORDS_ROOM);
        buttons_draw(top + BOX_HEIGHT - 3, left, BOX_WIDTH, buttons, 2, focus - SEARCH);
        if (focus == FIELD) screen_cursor(top + 3, left + FIELD_AT + 1 + length);
        else screen_cursor(-1, 0);
        screen_show();
        key = control_key(&control);
        if (key == KEY_RESIZED) return 0;
        if (key == KEY_MOUSE) {
            if (control == 0) { focus = FIELD; is_marked = 0; }
            if (control == CONTROL_BUTTON) key = 13;
            if (control == CONTROL_BUTTON + 1) return 0;
        }
        if (key == 13 && focus == CANCEL) return 0;
        if (key == ' ' && focus != FIELD) { if (focus == CANCEL) return 0; key = 13; }
        if (key == 13) break;
        switch (dialog_action(key, focus == FIELD, focus != FIELD)) {
        case ACTION_CANCEL: return 0;
        case ACTION_NEXT: focus = focus == CANCEL ? FIELD : focus + 1; break;
        case ACTION_PREVIOUS: focus = focus == FIELD ? CANCEL : focus - 1; break;
        default:
            if (focus != FIELD) break;
            if (key == 8 || key == 127 || key == KEY_DELETE) length = is_marked ? 0 : length ? length - 1 : 0;
            else if (key >= 32 && key < 127) {
                if (is_marked) length = 0;
                if (length < WORDS_ROOM - 1) typed[length++] = (char)small_letter(key);
            } else break;
            is_marked = 0;
        }
    }
    /* One space between the words, and none around them. */
    for (place = 0, focus = 0; place < length && focus < MOST_WORDS; ++place) {
        if (typed[place] != ' ') view->words[kept++] = typed[place];
        else if (kept && view->words[kept - 1] != ' ') { ++focus; view->words[kept++] = ' '; }
    }
    if (kept && view->words[kept - 1] == ' ') --kept;
    view->words[kept] = 0;
    return kept > 0;
}

/* Searches, and shows the topics that were found. */
static void search(ManualView *view) {
    if (!ask_words(view)) return;
    find_topics(view);
    if (!view->found_count) { view->message = "No topic has all these words. Try fewer or shorter ones."; return; }
    if (view->now.shows != SHOWS_FOUND) remember(view);
    show_list(view, SHOWS_FOUND);
}

/* ---- Drawing ---- */

/* The column where the text begins: it is centered on a wide screen. The last column is the scroll bar's. */
static int left_edge(const ManualView *view) {
    const int spare = (view->width - 1 - MANUAL_EXAMPLE) / 2;
    return spare > LEFT_EDGE ? spare : LEFT_EDGE;
}

/* Draws an entry of the contents or of what was found. */
static void draw_entry(ManualView *view, int row, int entry) {
    const int number = view->listed[entry], is_chapter = !view->parts[number];
    const Colors colors = entry == view->now.chosen ? color_reversed(color_for(COLOR_PAGE)) : color_for(is_chapter ? COLOR_BOLD : COLOR_PAGE);
    int left = left_edge(view);
    char title[MANUAL_TITLE];
    if (!store_read(view->file, topic_place(number) + 4, title, sizeof title)) { view->is_damaged = 1; return; }
    title[MANUAL_TITLE - 1] = 0;
    if (entry == view->now.chosen) screen_fill(row, left, MANUAL_WIDTH, ' ', colors);
    if (has_topics(view, number)) screen_letter(row, left + 1, view->now.chapter == number ? 0x25BC : 0x25BA, colors);
    left += view->now.shows == SHOWS_FOUND ? 1 : is_chapter ? 3 : 7;
    if (is_chapter && title[1] == '.') ++left; /* The numbers of the chapters end in the same column. */
    screen_write(row, left, title, strlen(title), colors);
}

/* Writes a topic's title. Returns the column behind it. */
static int draw_title(ManualView *view, int row, int column, int number, Colors colors) {
    char title[MANUAL_TITLE];
    if (!store_read(view->file, topic_place(number) + 4, title, sizeof title)) { view->is_damaged = 1; return column; }
    title[MANUAL_TITLE - 1] = 0;
    screen_write(row, column, title, strlen(title), colors);
    return column + text_columns(title);
}

/* Draws the heading, which stays while the text moves: the chapter and the topic, or the name of a list, and a line below. */
static void draw_heading(ManualView *view) {
    static const char contents[] = "Contents", found[] = "Topics with: ";
    const Colors colors = color_for(COLOR_BOLD);
    const int left = left_edge(view), number = view->now.topic;
    int column = left;
    screen_fill(1, 0, view->width, ' ', color_for(COLOR_PAGE));
    screen_fill(2, 0, view->width, ' ', color_for(COLOR_PAGE));
    screen_fill(2, left, MANUAL_EXAMPLE < view->width - 1 - left ? MANUAL_EXAMPLE : view->width - 1 - left, 0x2500, color_for(COLOR_PAGE));
    if (view->now.shows == SHOWS_CONTENTS) screen_write(1, left, contents, sizeof contents - 1, colors);
    else if (view->now.shows == SHOWS_FOUND) {
        screen_write(1, left, found, sizeof found - 1, color_for(COLOR_PAGE));
        screen_write(1, left + (int)sizeof found - 1, view->words, strlen(view->words), colors);
    } else {
        if (view->parts[number]) {
            column = draw_title(view, 1, column, chapter_of(view, number), color_for(COLOR_PAGE));
            screen_write(1, column, " > ", 3, color_for(COLOR_PAGE));
            column += 3;
        }
        draw_title(view, 1, column, number, colors);
    }
}

/* Draws a line of the text, a stretch of equal look at a time. */
static void draw_line(ManualView *view, int row, int number) {
    int from = 0, until, left = left_edge(view);
    Line line;
    read_line(view, number, &line);
    if (view->is_damaged) return;
    if (view->found_count) mark_words(view, &line);
    for (; from < line.length; from = until) {
        const uint8_t look = line.looks[from];
        const int plain = look & ~IS_FOUND;
        Colors colors = color_for(plain >= IS_LINK ? COLOR_UNDERLINE : plain == MANUAL_BOLD ? COLOR_BOLD : plain == MANUAL_CODE ? COLOR_ITALIC : COLOR_PAGE);
        int column;
        if (look & IS_FOUND) colors = color_for(COLOR_BOX_CHOSEN);
        if (number == view->link_line && view->link != NO_LINK && plain == IS_LINK + view->link) colors = color_reversed(color_for(COLOR_PAGE));
        for (until = from, column = 0; until < line.length && line.looks[until] == look; ++until) column += (line.text[until] & 0xC0) != 0x80;
        screen_write(row, left, line.text + from, (size_t)(until - from), colors);
        left += column;
    }
}

/* Draws the title, the scroll bar and the keys. */
static void draw_edges(ManualView *view) {
    static const char title[] = "Manual";
    const int bar = view->width - 1;
    int row, length, number, column = 0;
    const int offset = well_thumb(view->height, view->total, view->now.first, &length);
    screen_fill(0, 0, view->width, ' ', color_for(COLOR_MENU));
    for (number = 0; number < TITLE_WORDS; ++number) {
        screen_write(0, column, title_words[number], strlen(title_words[number]), color_for(COLOR_MENU));
        screen_letter(0, column + 1, (uint8_t)title_words[number][1], color_for(COLOR_MENU_LETTER));
        column += (int)strlen(title_words[number]);
    }
    screen_write(0, (view->width - (int)sizeof title + 1) / 2, title, sizeof title - 1, color_for(COLOR_MENU));
    screen_write(0, view->width - 4, " x ", 3, color_for(COLOR_CLOSE_MARK));
    if (length) {
        screen_letter(view->top, bar, 0x2191, color_for(COLOR_FRAME));
        for (row = 0; row < view->height - 2; ++row)
            screen_letter(view->top + 1 + row, bar, ' ', row >= offset && row < offset + length ? color_reversed(color_for(COLOR_FRAME)) : color_for(COLOR_BUTTON));
        screen_letter(view->top + view->height - 1, bar, 0x2193, color_for(COLOR_FRAME));
    }
    hint_draw(view->message ? view->message :
              view->now.shows == SHOWS_CONTENTS ? "Up/Down  Choose    Enter  Open    I  Index    Ctrl+F  Search    Esc  Close" :
              view->now.shows == SHOWS_FOUND ? "Enter  Read    C  Contents    I  Index    Ctrl+F  Search    Esc  Back" :
              view->now.topic == view->index_topic ? "A-Z  Jump   Up/Down  Choose   Enter  Read   Ctrl+F  Search   Esc  Back" :
              view->link != NO_LINK ? "Up/Down  Choose   Enter  Read   C  Contents   Ctrl+F  Search   Esc  Back" :
              "Left/Right Topics  Tab Links  C Contents  I Index  Ctrl+F Search  Esc Back");
    view->message = NULL;
    screen_cursor(-1, 0);
}

/* Draws everything. */
static void draw_view(ManualView *view) {
    int row;
    draw_heading(view);
    for (row = 0; row < view->height; ++row) {
        const int number = view->now.first + row;
        screen_fill(view->top + row, 0, view->width, ' ', color_for(COLOR_PAGE));
        if (number >= view->total) continue;
        if (view->now.shows == SHOWS_TOPIC) draw_line(view, view->top + row, view->start + number);
        else draw_entry(view, view->top + row, number);
    }
    draw_edges(view);
    screen_show();
}

/* ---- Keys and the mouse ---- */

/* Chooses the next or previous link of the topic, beginning with those in sight, and brings it into sight. */
static void choose_link(ManualView *view, int step) {
    int line = view->link_line, link = view->link, tries;
    Line read;
    if (link == NO_LINK || line < view->start + view->now.first || line >= view->start + view->now.first + view->height) {
        line = view->start + view->now.first + (step > 0 ? 0 : view->height - 1);
        if (line >= view->start + view->total) line = view->start + view->total - 1;
        read_line(view, line, &read);
        link = step > 0 ? -1 : read.link_count;
    }
    for (tries = 0; tries <= view->total && !view->is_damaged; ++tries) {
        read_line(view, line, &read);
        link += step;
        if (link >= 0 && link < read.link_count) {
            view->link_line = line;
            view->link = link;
            line -= view->start;
            if (line < view->now.first) view->now.first = line;
            if (line >= view->now.first + view->height) view->now.first = line - view->height + 1;
            return;
        }
        line += step;
        if (line >= view->start + view->total) line = view->start;
        if (line < view->start) line = view->start + view->total - 1;
        if (step < 0) read_line(view, line, &read);
        link = step > 0 ? -1 : read.link_count;
    }
    view->message = "This topic has no links.";
}

/* 1 if the chosen link is on the screen. */
static int link_in_sight(const ManualView *view) {
    const int row = view->link_line - view->start - view->now.first;
    return view->link != NO_LINK && row >= 0 && row < view->height;
}

/* Up and Down in a topic: they move the text by a line. If a link is chosen, or the text can't move further down, they go
   from link to link, as long as the next one is near. In the index they always do. */
static void move_line(ManualView *view, int step) {
    enum { NEAR = 3 };
    const Place before = view->now;
    const int line = view->link_line, link = view->link, was_chosen = link_in_sight(view);
    if (was_chosen || view->now.topic == view->index_topic || (step > 0 && view->now.first >= view->total - view->height)) {
        int distance;
        choose_link(view, step);
        view->message = NULL;
        distance = view->now.first - before.first;
        if (view->link != NO_LINK && distance <= NEAR && distance >= -NEAR &&
            (!was_chosen || (step > 0 ? view->link_line > line || (view->link_line == line && view->link > link)
                                      : view->link_line < line || (view->link_line == line && view->link < link)))) return;
        view->now = before;
        view->link_line = line;
        view->link = step > 0 ? link : NO_LINK; /* Above the first link the text moves again. */
    }
    view->now.first += step;
}

/* Follows a link of a line. */
static void follow(ManualView *view, int number, int link) {
    Line line;
    read_line(view, number, &line);
    if (view->is_damaged || link < 0 || link >= line.link_count) return;
    remember(view);
    show_topic(view, line.targets[link]);
}

/* Shows the chosen topic of a list. A chapter opens or closes instead. */
static void open_entry(ManualView *view) {
    const int number = view->listed[view->now.chosen];
    if (has_topics(view, number)) { open_chapter(view, number, view->now.chapter != number); return; }
    remember(view);
    show_topic(view, number);
}

/* Goes to a letter in the index, which stands alone in its line, and chooses its first link. */
static void jump_to_letter(ManualView *view, uint32_t letter) {
    int row;
    Line line;
    for (row = 0; row < view->total && !view->is_damaged; ++row) {
        read_line(view, view->start + row, &line);
        if (line.length != 1 || small_letter((uint8_t)line.text[0]) < letter) continue;
        view->now.first = row;
        view->link = NO_LINK;
        settle(view);
        view->link_line = view->start + row; /* At the end of the index the letter isn't in the first row. */
        view->link = 0;
        choose_link(view, 1);
        return;
    }
}

/* Goes to the topic before or after this one. A chapter's heading has nothing to read. */
static void turn(ManualView *view, int step) {
    int number = view->now.topic + step;
    while (number >= 0 && number < view->topic_count && has_topics(view, number)) number += step;
    if (number < 0 || number >= view->topic_count) { view->message = step < 0 ? "This is the first topic." : "This is the last topic."; return; }
    show_topic(view, number);
}

static int use_key(ManualView *view, uint32_t key);

/* Does what a click in the title row asks. Returns 0 to leave. */
static int click_title(ManualView *view) {
    int number, column = 0;
    if (mouse_inside(0, view->width - 4, 1, 3)) return 0;
    for (number = 0; number < TITLE_WORDS; ++number) {
        const int length = (int)strlen(title_words[number]);
        if (mouse_inside(0, column, 1, length)) return use_key(view, KEY_ALT + small_letter((uint8_t)title_words[number][1]));
        column += length;
    }
    return 1;
}

/* Does what the mouse asks. Returns 0 to leave. */
static int use_mouse(ManualView *view) {
    const int row = mouse.row - view->top, entry = view->now.first + row;
    int length, wanted, place, column = left_edge(view);
    const int offset = well_thumb(view->height, view->total, view->now.first, &length);
    Line line;
    if (mouse_pressed() && !mouse.row) return click_title(view);
    view->now.first += mouse_wheel();
    if (length) switch (mouse_bar(&view->grab, view->top, view->width - 1, view->height, 1, offset, length, &wanted)) {
    case BAR_BACK: --view->now.first; return 1;
    case BAR_ON: ++view->now.first; return 1;
    case BAR_PAGE_BACK: view->now.first -= view->height; return 1;
    case BAR_PAGE_ON: view->now.first += view->height; return 1;
    case BAR_DRAG: view->now.first = (int)((long)wanted * (view->total - view->height) / (view->height - 2 - length)); return 1;
    }
    if (!mouse_pressed() || row < 0 || row >= view->height || mouse.column >= view->width - 1 || entry >= view->total) return 1;
    if (view->now.shows != SHOWS_TOPIC) { view->now.chosen = entry; open_entry(view); return 1; }
    read_line(view, view->start + entry, &line);
    for (place = 0; place < line.length; ++place) {
        if ((line.text[place] & 0xC0) == 0x80) continue;
        if (column++ != mouse.column) continue;
        if (line.looks[place] >= IS_LINK) follow(view, view->start + entry, line.looks[place] - IS_LINK);
        break;
    }
    return 1;
}

/* Does what a key asks. Returns 0 to leave. Esc goes back too, and leaves only from the contents. The commands' letters also work with Alt, and in the index only so. */
static int use_key(ManualView *view, uint32_t key) {
    const int page = view->height > 1 ? view->height - 1 : 1, is_topic = view->now.shows == SHOWS_TOPIC;
    const int is_index = is_topic && view->now.topic == view->index_topic;
    int move = 0;
    if (key == 27 && view->now.shows == SHOWS_CONTENTS) return 0;
    if (key == KEY_MOUSE) return use_mouse(view);
    if (key == KEY_F3) { find_next(view, view->now.first + 1); return 1; }
    if (key == 6) { search(view); return 1; } /* Ctrl+F */
    if (key == 27 || key == 8 || key == 127 || key == KEY_CONTROL_BACKSPACE) { go_back(view); return 1; }
    if (small_letter(key) >= 'a' && small_letter(key) <= 'z') {
        if (is_index) { jump_to_letter(view, small_letter(key)); return 1; }
        key = KEY_ALT + small_letter(key);
    }
    if (key == KEY_ALT + 'b') go_back(view);
    if (key == KEY_ALT + 's') search(view);
    if (key == KEY_ALT + 'c' && view->now.shows != SHOWS_CONTENTS) { remember(view); show_list(view, SHOWS_CONTENTS); }
    if (key == KEY_ALT + 'i' && !is_index) { remember(view); show_topic(view, view->index_topic); }
    if (key == KEY_UP) move = -1;
    if (key == KEY_DOWN) move = 1;
    if (key == KEY_PAGE_UP) move = -page;
    if (key == KEY_PAGE_DOWN || (key == ' ' && is_topic)) move = page;
    if (key == KEY_HOME || key == KEY_CONTROL_HOME) move = -view->total;
    if (key == KEY_END || key == KEY_CONTROL_END) move = view->total;
    if (!is_topic) {
        if (move) choose(view, view->now.chosen + move);
        if (key == 13 || key == ' ') open_entry(view);
        if (view->now.shows == SHOWS_CONTENTS && (key == KEY_LEFT || key == KEY_RIGHT)) {
            const int number = view->listed[view->now.chosen];
            if (key == KEY_LEFT && view->now.chapter != NO_CHAPTER && chapter_of(view, number) == view->now.chapter) open_chapter(view, view->now.chapter, 0);
            if (key == KEY_RIGHT && has_topics(view, number)) open_chapter(view, number, 1);
        }
        return 1;
    }
    if (key == KEY_UP || key == KEY_DOWN) move_line(view, move);
    else view->now.first += move;
    if (key == KEY_LEFT) turn(view, -1);
    if (key == KEY_RIGHT) turn(view, 1);
    if (key == 9) choose_link(view, 1);
    if (key == KEY_SHIFT + 9) choose_link(view, -1);
    if (key == 13 && view->link != NO_LINK) follow(view, view->link_line, view->link);
    return 1;
}

int manual_show(void) {
    ManualView view;
    if (!open_manual(&view)) return 0;
    view.now = left_at;
    if (view.now.topic >= view.topic_count) memset(&view.now, 0, sizeof view.now);
    do {
        settle(&view);
        draw_view(&view);
        if (view.now.shows != SHOWS_FOUND) left_at = view.now;
    } while (!view.is_damaged && use_key(&view, screen_key()));
    if (view.is_damaged) memset(&left_at, 0, sizeof left_at);
    store_release_file(view.file);
    return !view.is_damaged;
}
