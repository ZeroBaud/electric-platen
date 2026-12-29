/* Print Preview on a screen of letters: the pages as sheets of paper on a desk. */
#include "preview.h"
#include "memory.h"
#include "page_list.h"
#include "properties.h"
#include <string.h>

enum { GAP = 2 };          /* Rows between the pages. */

/* What is drawn: a part of the papers. */
typedef struct {
    int height, width;     /* The screen's rows for papers, below the title, and its columns. */
    int cell;              /* The twips of the paper that a column stands for. */
    int32_t first_row;
    int first_column, widest; /* `widest` is the widest paper's columns. */
} View;

/* Some letters of a row. */
typedef struct {
    PrintRun run;
    size_t first; /* Where its letters begin in the row's. */
} PaperRun;

/* The letters in one row of a paper. */
typedef struct {
    int32_t top;     /* Where the row is on the page, in twips. */
    PaperRun *runs;
    int count;       /* Of the runs, and */
    size_t room;     /* for how many there is memory. */
    uint16_t *letters; /* A copy, since what is handed over is only good during the call. */
    size_t letter_count, letter_room;
    int has_failed;  /* 1 without memory. */
} PaperRow;

/* Where a paper is on the screen. */
typedef struct {
    const View *view;
    int left, shown_left, shown_right;
    int32_t top;           /* The screen's row for the paper's first one; it can be above the screen. */
} Paper;

/* Collects the letters of one row, from the left to the right. */
static void take_run(void *context, const PrintRun *run) {
    PaperRow *row = context;
    int place;
    if (run->top != row->top || row->has_failed) return;
    if (!memory_grow((void **)&row->runs, &row->room, (size_t)row->count + 1, sizeof *row->runs) ||
        !memory_grow((void **)&row->letters, &row->letter_room, row->letter_count + (size_t)run->count, sizeof *row->letters)) { row->has_failed = 1; return; }
    for (place = row->count++; place && row->runs[place - 1].run.left > run->left; --place) row->runs[place] = row->runs[place - 1];
    row->runs[place].run = *run;
    row->runs[place].first = row->letter_count;
    memcpy(row->letters + row->letter_count, run->letters, (size_t)run->count * sizeof *run->letters);
    row->letter_count += (size_t)run->count;
}

/* Once a row is complete, its letters stay where they are, and each run can point to its own. */
static void find_letters(PaperRow *row) {
    int number;
    for (number = 0; number < row->count; ++number) row->runs[number].run.letters = row->letters + row->runs[number].first;
}

/* A terminal can't raise, strike or enlarge letters: those print, but look plain or underlined here. */
static Colors paper_colors(const PrintLook *look) {
    int looks = 0;
    if (look->bold) looks |= LOOK_BOLD;
    if (look->italic) looks |= LOOK_ITALIC;
    if (look->underlines || look->strike) looks |= LOOK_UNDERLINE;
    return (Colors)(color_for(COLOR_FIELD) | looks << LOOK_SHIFT);
}

/* Lines and blocks, which need no room of their own. */
static int is_line(uint16_t letter) { return letter >= 0x2500 && letter < 0x25A0; }

/* Draws some letters as far as they are visible. */
static void draw_letters(const Paper *paper, int screen_row, int column, const uint16_t *letters, int count, int is_repeated, Colors colors) {
    int number;
    for (number = 0, column += paper->left; number < count; ++number, ++column) {
        uint16_t letter = letters[is_repeated ? 0 : number];
        if (column < paper->shown_left || column >= paper->shown_right) continue;
        if (letter >= 0x2500 && letter < 0x2550 && ((letter & 3) == 3 || letter == 0x2501)) letter = 0x2588; /* A thick line. */
        screen_letter(screen_row, column, letter, colors);
    }
}

/* Draws a row's words. They can be wider here than on paper: then they push on those behind them, so that all can be read. */
static void draw_words(const Paper *paper, const PaperRow *row, int screen_row) {
    enum { TOUCHING = 5 }; /* Twips that are lost to rounding between the parts of a word. */
    const PrintRun *before = NULL;
    int number, free_column = 0;
    for (number = 0; number < row->count; ++number) {
        const PrintRun *run = &row->runs[number].run;
        int column = (int)(run->left / paper->view->cell);
        if (run->advance && is_line(run->letters[0])) continue;
        if (!run->advance && before) { /* Letters with their own widths. */
            const int next = free_column + (run->count == 1 && run->letters[0] == ' ' ? 0 : 1);
            if (run->left <= before->left + before->width + TOUCHING) column = free_column;
            else if (column < next) column = next;
        }
        draw_letters(paper, screen_row, column, run->letters, run->count, 0, paper_colors(&run->look));
        before = run;
        free_column = column + run->count;
    }
}

/* Draws a row's rules, or the single letters of its frames: those must come last, because they stand on the ends of the rules. */
static void draw_strokes(const Paper *paper, const PaperRow *row, int screen_row, int are_single) {
    const int cell = paper->view->cell;
    int number;
    for (number = 0; number < row->count; ++number) {
        const PrintRun *run = &row->runs[number].run;
        const Colors colors = paper_colors(&run->look);
        const int from = (int)(run->left / cell);
        if (!run->advance || !is_line(run->letters[0]) || (run->count == 1) != are_single) continue;
        if (cell == PRINT_CELL) draw_letters(paper, screen_row, from, run->letters, run->count, 0, colors);
        else if (run->count == 1) draw_letters(paper, screen_row, (int)((run->left + run->width / 2) / cell), run->letters, 1, 0, colors);
        else draw_letters(paper, screen_row, from, run->letters, (int)((run->left + run->width) / cell) - from + 1, 1, colors);
    }
}

/* Shades the cells that a gray area covers as a whole: a frame's own cell would show gray on both sides of the line. */
static void draw_shade(void *context, const PrintShade *shade) {
    const Paper *paper = context;
    const int cell = paper->view->cell;
    int from = paper->left + (int)((shade->left + cell - 1) / cell), until = paper->left + (int)((shade->left + shade->width) / cell);
    int32_t row = (shade->top + PRINT_ROW - 1) / PRINT_ROW;
    if (from < paper->shown_left) from = paper->shown_left;
    if (until > paper->shown_right) until = paper->shown_right;
    for (; row < (shade->top + shade->height) / PRINT_ROW; ++row)
        if (paper->top + row >= 1 && paper->top + row <= paper->view->height && until > from)
            screen_shade((int)(paper->top + row), from, until - from, (int)shade->percent);
}

/* Draws the visible part of a page. Returns 0 if there is too little memory. */
static int draw_paper(Preview *preview, const View *view, unsigned page) {
    int32_t paper_width, paper_height, row, from, until;
    Paper paper;
    PaperRow line;
    PageList list;
    PrintOutput output;
    int width, fine;
    if (!print_paper(preview->pages, page, &paper_width, &paper_height)) return 0;
    width = (int)(paper_width / view->cell);
    paper.view = view;
    paper.left = width < view->width ? (view->width - width) / 2 : -view->first_column; /* A narrow page is centered. */
    paper.shown_left = paper.left > 0 ? paper.left : 0;
    paper.shown_right = paper.left + width < view->width ? paper.left + width : view->width;
    paper.top = 1 + preview_top(preview, page, GAP) - view->first_row;
    from = paper.top < 1 ? 1 - paper.top : 0;
    until = view->height + 1 - paper.top;
    if (until > paper_height / PRINT_ROW) until = paper_height / PRINT_ROW;
    if (until <= from) return 1;
    memset(&list, 0, sizeof list);
    memset(&line, 0, sizeof line);
    memset(&output, 0, sizeof output);
    page_list_record(&list, preview->pages, page, from * PRINT_ROW, until * PRINT_ROW);
    output.context = &line;
    output.run = take_run;
    for (row = from; row < until; ++row) {
        const int screen_row = (int)(paper.top + row);
        screen_fill(screen_row, paper.shown_left, paper.shown_right - paper.shown_left, ' ', color_for(COLOR_FIELD));
        line.top = row * PRINT_ROW;
        line.count = 0;
        line.letter_count = 0;
        output.from = line.top;
        output.until = line.top + 1;
        page_list_play(&list, &output);
        find_letters(&line);
        draw_words(&paper, &line, screen_row);
        draw_strokes(&paper, &line, screen_row, 0);
        draw_strokes(&paper, &line, screen_row, 1);
    }
    output.context = &paper;
    output.run = NULL;
    output.from = output.until = 0;
    output.shade = draw_shade; /* Last: it colors the cells and leaves their letters. */
    page_list_play(&list, &output);
    fine = !list.has_failed && !line.has_failed;
    page_list_free(&list);
    memory_free(line.runs);
    memory_free(line.letters);
    return fine;
}

/* Finds how far the text is from the paper's left edge. */
static void find_text(void *context, const PrintRun *run) {
    int32_t *left = context;
    if (run->left < *left) *left = run->left;
}

/* Begins where the text does, rather than in the middle of its lines, if a page is wider than the screen. */
static void choose_first_column(Preview *preview, View *view) {
    int32_t left = preview->widest;
    PrintOutput output;
    view->first_column = view->widest > view->width ? (view->widest - view->width) / 2 : 0;
    if (!view->first_column) return;
    memset(&output, 0, sizeof output);
    output.context = &left;
    output.run = find_text;
    { /* The page goes through a list, because the code that hands it over isn't in memory together with this. */
        PageList list;
        memset(&list, 0, sizeof list);
        page_list_record(&list, preview->pages, preview->first_page, 0, 0);
        page_list_play(&list, &output);
        page_list_free(&list);
    }
    left = left / view->cell - 2;
    if (left < 0) left = 0;
    if (left < view->first_column) view->first_column = (int)left;
}

/* Keeps the view on the papers, and counts the pages that are in it. */
static void place_view(Preview *preview, View *view) {
    int32_t lowest;
    screen_size(&view->height, &view->width);
    view->height = view->height > 3 ? view->height - 2 : 1;
    if (view->first_row < 0) view->first_row = 0;
    while (!preview->is_counted && preview_top(preview, preview->count, GAP) < view->first_row + view->height) preview_count(preview, preview->count, 0);
    lowest = preview_top(preview, preview->count, GAP) - GAP - view->height;
    if (preview->is_counted && view->first_row > lowest) view->first_row = lowest > 0 ? lowest : 0;
    if (view->first_column > view->widest - view->width) view->first_column = view->widest - view->width;
    if (view->first_column < 0) view->first_column = 0;
}

/* Draws the papers in view. Returns 0 if there is too little memory. */
static int draw_view(Preview *preview, const View *view) {
    const Colors desk = color_has_desk() ? (Colors)DESK_COLORS : color_solid(COLOR_PAGE);
    unsigned page = preview_page_at(preview, view->first_row, GAP);
    int row, fine = 1;
    for (row = 1; row <= view->height; ++row) screen_fill(row, 0, view->width, ' ', desk);
    for (; page < preview->count && preview_top(preview, page, GAP) < view->first_row + view->height; ++page)
        if (!draw_paper(preview, view, page)) fine = 0;
    return fine;
}

/* Moves the view as a key or the mouse asks. Returns 0 to leave. */
static int use_key(Preview *preview, View *view, uint32_t key) {
    const int page = view->height > 1 ? view->height - 1 : 1;
    if (key == 27 || (key == KEY_MOUSE && preview_close_clicked(preview))) return 0;
    if (key == KEY_MOUSE) view->first_row += mouse_wheel();
    if (key == KEY_UP) --view->first_row;
    if (key == KEY_DOWN) ++view->first_row;
    if (key == KEY_PAGE_UP) view->first_row -= page;
    if (key == KEY_PAGE_DOWN || key == ' ') view->first_row += page;
    if (key == KEY_LEFT) --view->first_column;
    if (key == KEY_RIGHT) ++view->first_column;
    if (key == KEY_HOME) view->first_row = 0;
    if (key == KEY_END) {
        if (preview_count_all(preview) == 1) view->first_row = preview_top(preview, preview->count - 1, GAP);
    }
    return 1;
}

void text_preview(Preview *preview, const char *reason) {
    static const char usual_keys[] = "PgUp/PgDn, arrows  Move    Home/End  First/last page    Esc  Close";
    char keys[128] = "Esc  Close    Text only: ";
    View view;
    uint32_t key;
    if (reason) append_text(keys, sizeof keys, reason);
    memset(&view, 0, sizeof view);
    /* Small letters get narrower columns, so that a line has room for as many as on paper. */
    view.cell = print_usual_letter(preview->pages);
    if (view.cell < PRINT_CELL / 2) view.cell = PRINT_CELL / 2;
    if (view.cell > PRINT_CELL) view.cell = PRINT_CELL;
    view.widest = (int)(preview->widest / view.cell);
    view.first_row = preview_top(preview, preview->first_page, GAP);
    screen_size(&view.height, &view.width);
    choose_first_column(preview, &view);
    do {
        const char *shown_keys = reason ? keys : usual_keys;
        unsigned page;
        place_view(preview, &view);
        if (!draw_view(preview, &view)) shown_keys = "Esc  Close    Some of this page is missing: there isn't enough memory";
        page = preview_page_at(preview, view.first_row + view.height / 2, GAP); /* The one that takes up the middle. */
        preview_bars(preview, page, shown_keys);
        screen_show();
        while (!preview->is_counted && !screen_key_waiting()) {
            preview_count(preview, preview->count + COUNT_STEP - 1, 1);
            preview_bars(preview, page, shown_keys);
            screen_show();
        }
        key = screen_key();
    } while (use_key(preview, &view, key));
}
