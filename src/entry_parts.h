#ifndef EP_ENTRY_PARTS_H
#define EP_ENTRY_PARTS_H
/* What entries.c shares with lists.c. Not for the rest of the program. */
#include "edit_parts.h"
#include "entries.h"

/* New text that is written into the scratch file a little at a time, so that its length doesn't matter. */
typedef struct {
    uint8_t bytes[64];
    unsigned used;
    uint32_t place, length; /* Of all of it. The place is known once something was written out. */
    uint32_t sum;           /* Of its letters, to compare two texts. */
    int has_failed;         /* 1 if the disk is full. */
} NewText;
void text_begin(NewText *text);
void text_add(NewText *text, uint8_t byte);
void text_add_all(NewText *text, const char *bytes);
int text_finish(NewText *text); /* Writes out what is left. 0 if anything failed. */

/* The words of an entry, as they go into a list. Of an index entry each level ends with a zero. */
typedef struct {
    NewText *text;           /* NULL if only their number matters. */
    int has_letters;         /* In the level that is being read. */
    uint32_t spaces;         /* Seen, but only kept if a letter follows. */
    unsigned level, levels;  /* The one being read, and how many there are until the last with words. */
} EntryWords;

typedef struct {
    uint32_t place, end;     /* Where the mark begins, and behind the last letter that belongs to it. */
    unsigned depth;          /* Contents only: 0 for a main heading. */
    unsigned levels;         /* With words; 0 if the entry is empty. */
} Entry;

/* Reads the mark that begins exactly at a place. `text` may be NULL. Returns 0 if there is none. */
int read_entry(TextReader *reader, uint32_t place, int kind, NewText *text, Entry *entry);

typedef struct {
    int is_there;
    uint32_t from;           /* The start of its first line, */
    uint32_t last_end, to;   /* and the end of its last, before and behind that one's mark. */
} ListPlace;

/* Goes through all entries of a kind, leaving out finished lists. */
typedef struct {
    TextReader reader;
    ListPlace lists[2];      /* By LIST_. */
    uint32_t place;
    int kind;
} EntryWalk;
void walk_entries(EntryWalk *walk, const Document *document, int kind);
int next_entry(EntryWalk *walk, NewText *text, Entry *entry); /* 0 when there are no more. */

int is_hidden_at(TextReader *reader, uint32_t place); /* 1 for hidden text. */
extern const char *const list_markers[2][2]; /* The first and last line of a list, by LIST_. */
#endif
