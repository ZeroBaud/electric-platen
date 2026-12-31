#ifndef EP_SHEETS_H
#define EP_SHEETS_H
/* Lays out sheets of paper for Layout view, by the C++ version's rules: sections in bands, their columns side by side and
 * equally long, frames that text runs around, and headers and footers. A sheet is a list of rows with their places; the text
 * stays in the document. Only the sheets used last are kept, and of all others where they start. */
#include "lines.h"
#include "printer.h"
#include "sections.h"

enum { SHEET_EDGE = 2,     /* Columns between a sheet's cell 0 and its text. */
       SHEET_GAP = 4 };    /* Rows from a sheet's `height` to the next sheet: two edges and two rows between them. */

/* Measurements of a section in columns and rows. For paper a column can be a single twip: see sheets_begin_paper(). */
typedef struct {
    uint32_t from, until;  /* The section's text. */
    int count, width, gap, height, whole; /* Its text columns; `whole` is as wide as all of them. */
    unsigned start;        /* SECTION_START */
    int end_notes;         /* Its notes flow after the section instead of standing at the foot. */
    uint16_t first_number; /* SECTION_CONTINUES if it goes on. */
    int top_margin, left_margin, paper_width, paper_height, header_row, footer_row;
    int32_t text_twips, left_twips, paper_twips; /* The width of the text, the left margin and the paper. */
    /* The page number on the sheet's edge: see NUMBER_PLACE and the others in sections.h. */
    int number_place, number_alignment, number_style;
    int32_t number_left, number_top;
} SheetSection;

enum { PIECE_HAS_TEXT = 1,  /* The cursor can stand in it. */
       PIECE_IS_COPY = 2,   /* A header or footer as it is printed on this sheet. */
       PIECE_IS_SOURCE = 4, /* The place of such a paragraph in the text: not shown, but the cursor can be there. */
       PIECE_IN_FRAME = 8 };

/* One row of a line, on a sheet. */
typedef struct {
    uint32_t start;        /* The line, */
    int16_t part;          /* and which of its rows: see row_kind(). */
    int16_t row, left;     /* Counted from the sheet's upper edge and from its cell 0. */
    int16_t width;         /* The columns the line was broken in; for rows without text, those they fill. */
    int16_t band;          /* The row where its group of columns begins, or -1 for headers and footers. */
    uint8_t kind, flags;   /* ROW_TEXT and the others; PIECE_ bits. */
} SheetPiece;

/* A row of the text, from which the flow can go on. */
typedef struct {
    uint32_t start;
    int16_t part, width;   /* `width` is what the line was broken in, or 0 for its own. */
} FlowPlace;

/* A note can go on after the sheet containing its number, without keeping a list of notes. */
typedef struct {
    FlowPlace at;          /* The next row of its words; start 0 means it has not been broken yet. */
    unsigned next, until;  /* Its order in NOTE_TEXT links, and the last number admitted with the body. */
    unsigned is_endnotes : 1; /* Section notes use the same row walker, without joining the footnotes. */
    unsigned needs_rule : 1;  /* End notes have one separator before their first row. */
} SheetNotes;

/* Where a sheet starts, and all that depends on the sheets before it. */
typedef struct {
    FlowPlace first;
    SheetNotes notes;      /* Words still owed to numbers on earlier sheets. */
    SheetNotes endnotes;   /* Section notes in progress while the body waits at its section break. */
    uint32_t top;          /* Its upper edge, in rows from the start of the document. */
    uint32_t seen;         /* Body text read before this point; note edits are mapped back to their references separately. */
    uint16_t number;       /* The number printed on the sheet before. */
    unsigned starts_section : 1;
    unsigned is_empty : 1;  /* An empty sheet comes before a section that must start on an odd or even page. */
    unsigned is_unsure : 1; /* Text on the sheet before was edited since: it may start elsewhere now. */
} SheetPoint;

/* A line that was tried in some width while a sheet with frames was laid out: the layout depends on all of them. */
enum { MOST_TRIED = 80 };
typedef struct {
    uint32_t start, reach; /* The text it depends on. */
    int16_t wanted;        /* The width, or 0 for its own. */
} TriedLine;

typedef struct {
    int is_known;
    unsigned index, number; /* Counted from 0, and the number that is printed. */
    uint32_t top;
    int height, body_top, body_height;
    SheetSection section;  /* At its top. */
    SheetPoint after;      /* The next sheet; its place is behind the text if there is none. */
    SheetPiece *pieces;    /* Body rows and the notes below each column, then headers and footers. */
    size_t count, room;
    unsigned used;         /* When it was last asked for. */
    uint32_t narrow_from, narrow_until; /* The text of the lines that were tried in other widths than their own; the first is larger if there are none. */
    TriedLine tried[MOST_TRIED]; /* All lines tried from there on, */
    int tried_count;       /* or MOST_TRIED + 1 if there were too many. */
} Sheet;

/* What stays of sheets for paper when their memory is given back: where they start, in the scratch file. All 0 at first. */
enum { MOST_POINTS = 1024, MOST_POINT_PAGES = 64, MOST_MARK_PAGES = 8 };
typedef struct {
    int is_valid;          /* 1 if there is anything. */
    int is_useless;        /* 1 if working ahead leads to nothing until something changes. */
    int has_edits;         /* 1 if the text was edited since: from `from` on, except its last `behind` bytes. */
    uint32_t from, behind;
    /* What it was worked out from: the text's length, a sum of its links and settings, the printer, and the day if a date is printed. */
    uint32_t length, sum;
    uint32_t note_sum;     /* Moved reference and text links also change where kept notes belong. */
    char printer[PRINTER_NAME_ROOM];
    int unit, clock_fields, day;
    /* As in Sheets: */
    unsigned known, every, total;
    size_t stored, mark_count;
    uint32_t marked;
    int is_settled;
    uint32_t point_pages[MOST_POINT_PAGES], mark_pages[MOST_MARK_PAGES]; /* Pages of the scratch file. They stay for the next time. */
    unsigned point_page_count, mark_page_count;
} KeptSheets;

typedef struct Sheets Sheets;
Sheets *sheets_begin(const Document *document); /* NULL without memory. */
/* Sheets as they are printed, without hidden text. Every width and place across is in columns of `unit` twips: 1 if letters
   have the printer's own widths (printer_breaks() must have loaded them), or else a tenth of an inch. */
Sheets *sheets_begin_paper(const Document *document, int unit);
/* The same, but goes on from what was kept, if that still holds. `kept` may be NULL. */
Sheets *sheets_begin_kept(const Document *document, int unit, const KeptSheets *kept);
void sheets_keep(Sheets *sheets, KeptSheets *kept); /* Keeps what is known for the next time. */
/* Works out where the sheets for paper start and keeps that, until all is known or `must_stop` says that a key waits. Does
   nothing if memory is short. */
void sheets_work_ahead(const Document *document, KeptSheets *kept, int (*must_stop)(void));
void sheets_free(Sheets *sheets);
/* A sheet, laid out if need be, or NULL behind the last one or without memory. Good until two others were asked for. */
const Sheet *sheet_get(Sheets *sheets, unsigned index);
/* From sheet `index` on, the first one that can have a page number. Passes whole stretches whose numbers are known and leave it out,
   without laying them out; `*largest` grows to the largest number passed. */
unsigned sheets_skip_to(const Sheets *sheets, unsigned index, unsigned number, unsigned *largest);
/* The same as sheet_get() for a foreground command: long page layout can be stopped, including replay of known pages. */
const Sheet *sheet_get_stoppable(Sheets *sheets, unsigned index, int (*must_stop)(void));
/* From now on asks `must_stop` at every line that is laid out. Once it returned 1 there are no sheets any more. */
void sheets_watch(Sheets *sheets, int (*must_stop)(void));
int sheets_stopped(const Sheets *sheets);
const Sheet *sheet_at_row(Sheets *sheets, uint32_t row); /* Or the last sheet. */
/* The sheet that shows a place in the text, and there the row with it. */
const Sheet *sheet_with(Sheets *sheets, uint32_t place, const SheetPiece **piece);
/* The number printed on the sheet of each place, and in which NUMBER_STYLE. */
void sheets_find_numbers(Sheets *sheets, const uint32_t *places, uint16_t *numbers, uint8_t *styles, int count);
/* Lays out one more sheet, unless `must_stop` (may be NULL) says that something else is to be done: then that sheet is begun
   anew the next time. Returns 1 when all are known. */
int sheets_settle(Sheets *sheets, int (*must_stop)(void));
unsigned sheets_known(const Sheets *sheets);  /* How many there are, as far as is known. */
unsigned sheets_certain(const Sheets *sheets); /* How many of them can be laid out at once: after an edit it can be less. */
int sheets_all_certain(const Sheets *sheets); /* 1 if there are no more than those. */
int sheets_reach(Sheets *sheets, uint32_t place); /* 1 if the sheet with a place is among them, or there are no more. */
/* The section at the top of a sheet, without laying it out if that can be told. NULL as for sheet_get(). Good until the next call. */
const SheetSection *sheet_paper(Sheets *sheets, unsigned index);
int sheets_failed(const Sheets *sheets);      /* 1 if there was too little memory for a sheet. */
/* Keeps what is known of the lines around a place on a sheet, where the next edit will probably be: that makes it quick. */
void sheets_expect_edit(Sheets *sheets, unsigned index, uint32_t place);
/* After an edit: the text changed between `from` and `behind` bytes before its end. */
void sheets_edited(Sheets *sheets, uint32_t from, uint32_t behind);

/* The line of a piece, good until the next call for another line. */
TextLine piece_line(Sheets *sheets, const Sheet *sheet, const SheetPiece *piece);
/* Where its line ends and the paragraph's format; quick for a sheet that was just laid out. */
void piece_facts(Sheets *sheets, const Sheet *sheet, const SheetPiece *piece, uint32_t *next, unsigned *format);
LineBreaker *sheets_breaker(Sheets *sheets);
/* Where the paper of a section stands: its left edge and the column behind its right one, seen from cell 0. */
void sheet_span(const SheetSection *section, int overflow, int *left, int *right); /* See sheets_overflow(). */
/* How far the longest line known runs into the margin, if lines break as the printer will. */
int sheets_overflow(const Sheets *sheets);
void sheet_section(const Document *document, uint32_t place, SheetSection *section);
const SheetSection *sheets_section(Sheets *sheets, uint32_t place); /* The same, but remembers the last one. */
/* Writes a page number as its section wants it: 0 for digits, or large or small Roman numerals or letters. Up to 16 letters. */
void write_page_number(char *text, unsigned number, int style);
#endif
