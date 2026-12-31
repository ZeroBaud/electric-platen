#ifndef EP_WINDOW_PARTS_H
#define EP_WINDOW_PARTS_H
/* What window.c, which does what the keys ask, shares with page_paint.c and bars.c, which draw. */
#include "colors.h"
#include "edit.h"
#include "lines.h"
#include "file_box.h"
#include "font_lists.h"
#include "memory.h"
#include "menu.h"
#include "mouse.h"
#include "pages.h"
#include "sheets.h"

/* One row of the text area. A line of text can have several: see row_kind(). */
typedef struct {
    TextLine line;
    int part;             /* Which of the line's rows this is. */
    int is_page_rule;     /* 1 for the rule above that row, where a new page begins. */
    unsigned page, page_line; /* Where the row will be printed; the page is 0 while that isn't known. */
    uint32_t selected_from, selected_to;
    int selected_mark;    /* 1 if the paragraph mark at its end is selected. */
    int is_known;         /* 1 while `line` is right. */
    int is_typed_in;      /* 1 if `line` only lacks a letter that was just typed or erased in it. */
    int is_text_right;    /* 1 if only the end of `line` may be wrong, as an edit behind it can change that. If it isn't, nothing needs painting. */
    int painted_at;       /* Which row of the screen shows it, or -1. */
    int is_empty;         /* 1 below the end of the text. */
    PagePoint before;     /* What the page count was before it, */
    int starts_line;      /* and 1 if a line starts with it. */
    int is_apart;         /* 1 if a page begins or ends here, so that no frame above or below touches this one. */
} Row;

enum { MESSAGE_ROOM = 160 };
typedef struct SearchBox SearchBox;

typedef struct {
    Editor *editor;
    char path[PATH_ROOM]; /* Where Save writes, or empty. */
    LineBreaker breaker;
    uint32_t top;         /* The line that the first visible row belongs to, */
    int top_part;         /* and which of its rows that is. */
    int top_is_rule;      /* 1 to show the page rule above that row too. */
    Pages pages;
    PagePoint below;      /* What the page count is behind the last visible row. */
    int is_typing;        /* 1 between a typed letter and the next drawing. */
    int typing_hidden;    /* Pending letter format, decoded before drawing so a typing burst needs no new lookups. */
    int has_typed_letter; /* The same, but only if that was a letter inside a word: then its line is all that can change, */
    int is_above_right;   /* and 1 if the pages of the rows above it stay too. */
    int is_undrawn;       /* 1 if letters were typed, but nothing that follows from them was worked out yet: */
    uint32_t typed_from, typed_length; /* the first one's place, and the length of the text before it. */
    int unseen_letters;   /* How many of them aren't on the screen, as they couldn't be shown at once. */
    int draws_slowly;     /* 1 if the last drawing took so long that a typist would notice. */
    int shows_selection;  /* 1 if the last drawing showed selected text. */
    int pages_known;      /* 0 while the pages of the visible rows are still being counted. */
    uint32_t cursor, anchor;
    int is_selecting;     /* 1 while the text from `anchor` to `cursor` is selected. */
    Row *rows;            /* `row_count` of them, and one more for the cursor's line while that is out of sight. */
    int cursor_row;       /* Its number in `rows`; `row_count` if the mouse scrolled it out of sight. */
    int is_scrolled;      /* 1 after the mouse moved the text: the next key goes back to the cursor. */
    int wanted_column;    /* For moving up and down past short lines, or -1. */
    const char *message;  /* Shown once in the bottom row, or NULL. */
    char notice[80];      /* Room for a message that has a name in it. */
    struct SearchBox *search; /* Made when it is first used, or NULL. */
    int mouse_selects;    /* 1 while the mouse is held down in the text. */
    int is_edge_drag;     /* 1 while it is held at an edge, where the text goes on moving; `edge_event` is where. */
    MouseEvent edge_event;
    int vertical_grab, horizontal_grab, ruler_grab; /* What the mouse holds: see mouse_bar() and ruler_mouse(). */
    int needs_layout;     /* 1 if everything must be placed anew before the next drawing. */
    int has_keys;         /* 1 once a key was pressed: from then on counting pages waits for a pause. */
    int has_formatted;    /* 1 if the last key changed how text looks, or was Undo: then the pause is short, as nobody is typing. */

    /* Where everything stands on the screen. A row of -1 isn't shown. */
    int height, width;
    int has_ribbon, has_ruler, has_status_bar; /* What the user wants to see. */
    int ribbon_row, title_row, ruler_row, text_top, status_row;
    int row_count;        /* Of text. */
    int page_width;       /* The widest section's columns. */
    int section_whole;    /* The columns of the section with the cursor, all side by side: Draft view centers these. */
    int overflow;         /* How far the longest line seen runs into the margin, if lines break as the printer will. */
    int text_left, text_width; /* The part of the screen that shows the page. */
    int first_column;     /* The page's first visible column. */
    KeptSheets kept_pages; /* Where the printed pages start: worked out ahead for Print Preview. */
    struct LayoutView *layout; /* NULL in Draft view. Then `first_row` is the first visible row of the sheets, */
    uint32_t first_row;
    int line_left;        /* and this is how far the cursor's column of text is from their left edge, or 0. */

    /* What the bars show now, so that only what changes is drawn. A negative number is nothing. */
    long shown_letters;
    int shown_font_width; /* Of the font's field. */
    int shown_unsaved, shown_alignment, shown_style, shown_column;
    unsigned shown_style_sheet; /* `shown_style` is a style of this version of a sheet. */
    unsigned shown_page, shown_total, shown_page_line;
    int ruler_preview;    /* 1 + the format the ruler shows instead of the cursor's paragraph's, or 0. */
    int shown_ruler_left, shown_ruler_format, shown_ruler_width, shown_thumb, shown_thumb_length;
    char shown_message[MESSAGE_ROOM];
    size_t shown_message_length;
} Window;

/* window.c */
void redraw_all(void *context);        /* Puts the document back on the screen after a menu or box. */
Backdrop window_backdrop(Window *window);
int selection_range(const Window *window, uint32_t *from, uint32_t *to); /* 1 if there is any; else both are the cursor. */
int paragraph_has_tabs(Window *window, uint32_t place);
void refresh_styles(Window *window);   /* After a change that can alter the looks of everything. */
void show_from_start(Window *window);  /* After another document was put in the window. */

/* file_commands.c */
const char *file_name(const char *path);       /* Without its folders; "(Untitled)" if it is empty. */
void new_command(Window *window);
void open_command(Window *window);
int save_command(Window *window, int asks_name); /* 1 if it was saved. */
int may_close(Window *window);         /* Asks whether to save changes; 0 to stay. */
int may_replace(Window *window, const char *path, const char *title); /* Asks before another file is replaced. */
void show_limits(Window *window);      /* Says what the opened file has that can't be saved. */

void append_text(char *target, size_t room, const char *text); /* As much as fits in `room` bytes. */
/* Shows a text in a box over the document, broken into lines. Returns the chosen button, or -1. */
int show_box(Window *window, const char *title, const char *text, const char *const *buttons, int focus);
void show_problem(Window *window, const char *title, const char *text);

/* More of window.c. */
void explain(Window *window, int result); /* Says why something couldn't be done, if it couldn't. */
void follow_insertion(Window *window, uint32_t old_length); /* Shows an edit that was more than a letter. */

/* For the mouse. */
void begin_scrolling(Window *window); /* Lets the text move without the cursor. */
void scroll_rows(Window *window, int rows);
void scroll_columns(Window *window, int first); /* Makes this the first column, as far as the page allows. */
void scroll_to_thumb(Window *window, int thumb); /* Of the vertical bar. */
uint32_t place_at_column(Window *window, const TextLine *line, int wanted); /* The nearest place on a line. */
void toggle_letters(Window *window, int property);
void select_in_row(Row *row, uint32_t from, uint32_t to); /* Notes which part of a row is selected. */

/* window_mouse.c */
int window_mouse(Window *window); /* Returns a command to carry out, or COMMANDS to open the menu there. */

/* go_to.c */
void go_to_command(Window *window); /* Edit > Go To. */
void go_to_bookmark(Window *window, uint32_t from, uint32_t to); /* Selects a bookmark for both commands. */

/* search_commands.c */
void search_command(Window *window, int command); /* COMMAND_SEARCH, COMMAND_FIND_NEXT or COMMAND_REPLACE. */
int search_is_ready(const Window *window); /* 1 if there is something to find again. */

/* insert_commands.c */
void insert_command(Window *window, int command); /* COMMAND_BREAK to COMMAND_CONTENTS. */

/* style_commands.c */
int is_word_byte(int byte);            /* 1 for what makes up words, in a document's code page: letters, digits and _. */
int may_leave_styles(Window *window);  /* Asks about style sheets with unsaved changes; 0 to stay. */
void attach_styles_command(Window *window);
void styles_command(Window *window, int command); /* Apply, Record or Define Styles, or COMMAND_NONE for the status line's list. */

/* page_paint.c */
void paint_row(Window *window, const Row *row, int screen_row);
/* Draws a row of a column on a sheet, whose text begins at a column of the screen. `kind` is a row_kind(). */
void paint_column_row(Window *window, const Row *row, int kind, int screen_row, int left, int overflow);
void add_digits(char *text, unsigned number);

/* ruler_tabs.c */
int ruler_mouse(Window *window, int *command); /* 0 if the mouse is busy elsewhere. */
void set_ruler_tabs(Window *window, uint32_t from, uint32_t to); /* Format > Tabs on Ruler. */

/* bars.c */
void fit_letters_to_paper(const Window *window); /* Only on Windows: the letters suit the paper that the cursor is on. */
void place_bars(Window *window); /* Works out where everything stands, from the screen's size and the page's width. */
void paint_empty_window(Window *window); /* The menu bar and the window without its text; the bars draw themselves anew. */
void paint_title(Window *window);
void paint_ribbon(Window *window);
int ribbon_font_width(const Window *window, const char *name); /* Without its label. */
/* What the mouse is on: the fields of the ribbon and status line, the ribbon's buttons, or the title's x. */
enum { ON_NOTHING = -1, ON_FONT, ON_SIZE, ON_STYLE, ON_CLOSE, ON_BOLD, ON_ITALIC, ON_UNDERLINE, ON_ALIGNMENT /* + its number */ };
int bar_part_under_mouse(const Window *window);
/* How long a scroll bar's thumb is and where it stands, from 0. No length if everything is visible. */
int find_thumb(uint32_t total, uint32_t visible, uint32_t first, int track, int *length);
void paint_ruler(Window *window);
void paint_scroll_bars(Window *window);
void paint_thumb(Window *window, int offset, int length); /* Draws the vertical bar if that has changed. */
void paint_status(Window *window, int column); /* The cursor's column, from 0. */
void paint_message(Window *window, const char *text); /* In the bottom row. */
#endif
