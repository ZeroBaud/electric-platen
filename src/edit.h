#ifndef EP_EDIT_H
#define EP_EDIT_H
/* Typing, deleting, formatting, cutting and pasting, with undo and redo. All changes to an open document
 * go through here. The history is kept in the scratch file, so it has no limit but the disk. */
#include "document.h"
#include "paragraph_extras.h"
#include "sections.h"

/* What happened. Below zero nothing was changed. */
enum {
    EDIT_DONE = 1,
    EDIT_NOTHING = 0,       /* Nothing to do here, such as Backspace at the very beginning. */
    EDIT_NO_ROOM = -1,      /* In memory or on disk. */
    EDIT_WRONG_LETTER = -2, /* The document's code page hasn't got this letter. */
    EDIT_BLOCKED = -3,      /* It would mix a footnote with the main text or with another footnote. */
    EDIT_STYLED = -4,       /* A style decides these looks, and the document's sheet hasn't got it. */
    EDIT_FIELDS = -5        /* A letter style would take the meaning of a date or number away. */
};

/* One side of a change: what the document has, or had, in the stretch that changed. */
typedef struct {
    uint32_t length;
    StoredList pieces, links;
    uint16_t paragraph_format, mark_format; /* Of the last paragraph, whose mark isn't in the text. */
    uint16_t final_section;
} ChangeSide;

/* Which style sheet a document has. */
typedef struct {
    char name[66];       /* As the document stores it. */
    uint16_t sheet;      /* Its number in styles.h, or 0 if it can't be read. */
    uint16_t file;       /* Its number in style_files.h, or 0. */
} Attachment;

/* A step of the history, or part of one. They form a chain in the scratch file. */
typedef struct {
    uint32_t previous, next;
    uint32_t from, first_link;
    ChangeSide old_side, new_side;  /* The lists of the new side are stored when it is undone. */
    uint32_t cursor_before, cursor_after;
    uint8_t kind, with_previous, has_new_lists;
    uint32_t state;      /* Changes that leave the document's own file alike, as those of a style sheet do, have the same. */
} Change;
#define NO_CHANGE 0xFFFFFFFFul

typedef struct {
    Document document;
    Change current;         /* A copy of the change at `done`. */
    uint32_t done, redo;    /* The last change that stands, and the next to redo, or NO_CHANGE. */
    uint32_t saved_state, last_state; /* The state that was last saved, and the highest number given out. */
    uint32_t typed_place;   /* Room in the scratch file for what is typed, so that it lies in a row. */
    unsigned typed_room;
    uint32_t next_record;   /* Room for the next change, taken before the document is changed, or NO_CHANGE. */
    int step_open;          /* 1 while the next letter may still join the last step. */
    uint32_t changed_from, unchanged_behind; /* See edit_changes(). */
    struct StyleFile *style_files; /* See style_files.h. */
    size_t style_file_count, style_file_room;
    uint16_t style_file;    /* The one of the attached sheet, or 0. */
    int typing_format;      /* Letter format chosen for the next letter typed, or -1 for its neighbour's. */
} Editor;

/* Takes over a document that was just opened or made; it is the editor's from now on. */
void editor_begin(Editor *editor, const Document *document);
void editor_free(Editor *editor);
void clipping_free(void); /* What was cut or copied belongs to all documents. */

/* A place counts bytes from the start of the text. Each function moves `*cursor` to where it belongs
   afterwards. `letter` is a Unicode letter or LETTER_TAB. */
int edit_letter(Editor *editor, uint32_t *cursor, uint32_t letter);
int edit_enter(Editor *editor, uint32_t *cursor);
int edit_backspace(Editor *editor, uint32_t *cursor);
int edit_delete(Editor *editor, uint32_t *cursor);
/* The same for a selection, `from` up to `to`. Each is one undo step, but letters typed after
   edit_letter_over() still join its step. */
int edit_letter_over(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to, uint32_t letter);
int edit_enter_over(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
int edit_erase(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
/* Copying changes nothing in the document. What was copied before stays if this one fails. */
int edit_copy(const Editor *editor, uint32_t from, uint32_t to);
int edit_cut(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
/* Puts the clipping, from whichever document, in the place of the selection. The cursor ends up behind it. */
int edit_paste(Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to);
int edit_can_paste(void);
/* All of the text the cursor is in: the main text, or one footnote. */
void edit_select_all(const Editor *editor, uint32_t cursor, uint32_t *from, uint32_t *to);
int edit_undo(Editor *editor, uint32_t *cursor);
int edit_redo(Editor *editor, uint32_t *cursor);

/* Formatting. `values` has one entry for each property, MIXED for those to leave alone. The cursor isn't
   moved. Each call that changes something is one undo step. */
/* If both places are the same, it is for the next letter typed there, and no undo step. */
int edit_format_letters(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values);
/* The paragraphs around two places and all between. If the document's last one is among them, a plain
   empty one is added after it, as Word does. */
int edit_format_paragraphs(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values);
/* The same for tabs, borders, positions and headers: several changes, one after another, as one undo step. The results
   can also be a PROBLEM_ of paragraph_extras.h; then nothing was changed. */
int edit_change_paragraphs(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const FormatChange *changes, int count);
/* What they have now, as for edit_paragraph_values(). `kind` is a CHANGE_ but not CHANGE_TAB; HEADER_DISTANCE is in `values` too. */
void edit_extra_values(const Editor *editor, uint32_t from, uint32_t to, int kind, int *values);
/* The tab stops the paragraphs would have after some changes, in order of place. Returns how many, or a PROBLEM_. */
int edit_tab_stops(const Editor *editor, uint32_t from, uint32_t to, const FormatChange *changes, int count, TabStop *stops, int most);
/* Header or footer: `values` has HEADER_VALUES entries, with the distance, which goes to the section. One undo step. */
int edit_header_footer(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, const int *values);
int edit_header_distance(const Editor *editor, uint32_t place, int is_footer); /* What the section at a place has. */
/* The sections around two places and all between. `group` is SECTION_SETTINGS, MARGIN_SETTINGS or NUMBER_SETTINGS. */
void edit_section_values(const Editor *editor, uint32_t from, uint32_t to, int group, int32_t *values);
int edit_format_sections(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int group, const int32_t *values);
/* Applies a style of the document's sheet: to letters, to paragraphs or to sections, whichever it is for. The text then
   only names the style. If both places are the same, a letter style is for the next letter typed there. */
int edit_apply_style(Editor *editor, uint32_t cursor, uint32_t from, uint32_t to, int code);
/* Attaches a sheet, or changes to another version of it. The text isn't touched. One undo step. */
int edit_attach(Editor *editor, uint32_t cursor, const Attachment *attachment);
Attachment edit_attachment(const Editor *editor);
void edit_set_attachment(Editor *editor, const Attachment *attachment); /* The same without a step, for a document just opened. */
int edit_last_attached(const Editor *editor); /* 1 if the last step attached a sheet where none could be shown before. */
/* The settings of the section around a place, and the stored format of the letter before it or chosen for the next. */
void edit_section_at(const Editor *editor, uint32_t place, uint8_t *section);
unsigned edit_cursor_format(const Editor *editor, uint32_t place);
/* Lets `change` correct the attachments that undo and redo would bring back. */
void edit_visit_attachments(Editor *editor, void (*change)(void *context, Attachment *attachment), void *context);
int edit_paragraph_style(const Editor *editor, uint32_t place); /* The number of the style the paragraph came from. */
/* What the same letters or paragraphs have now: a value for each property, or MIXED. */
void edit_letter_values(const Editor *editor, uint32_t from, uint32_t to, int *values);
int edit_letters_have(const Editor *editor, uint32_t from, uint32_t to, int property); /* 1 if a property is on for all letters there. Mostly quicker. */
void edit_paragraph_values(const Editor *editor, uint32_t from, uint32_t to, int *values);

/* Where the document may differ since the last call: from `*from` on, except its last `*behind` bytes. 0 if nowhere. */
int edit_changes(Editor *editor, uint32_t *from, uint32_t *behind);
void edit_cursor_moved(Editor *editor); /* The next letter starts a new undo step. */
int edit_unsaved(const Editor *editor); /* 1 if the document differs from the saved one. */
void edit_saved(Editor *editor);
#endif
