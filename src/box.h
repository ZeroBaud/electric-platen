#ifndef EP_BOX_H
#define EP_BOX_H
/* Forms keep their draft separate from the document until OK. */
#include "dialog.h"

typedef struct {
    const char *label;          /* "&" precedes the shortcut, as assigned by the C++ form. */
    const char *heading;        /* Starts a group, or NULL. */
    enum { FIELD_CHOICE, FIELD_CHECK, FIELD_TEXT } kind;
    const char *const *choices; /* Ends with NULL; NULL for a check box. */
    char value[181];            /* 60 DOS letters in UTF-8 plus a terminator; typing normally stops at 24. */
    int changed;
    int was_mixed;              /* The form sets this: the selected text didn't agree, so a check box has a third state. */
    int drops_list;             /* Position choices cycle; only Font and Size drop in Character. */
    int (*allowed)(int field, const char *value);
    void (*step)(char *value, int direction); /* Optional full-range choice stepping. */
    int exclusive_group;        /* Choosing On turns other members Off. */
    int width;                  /* Columns of a field in a measurement form; zero keeps the usual 18. */
    int text_limit;             /* Maximum typed letters; zero keeps the usual 24. */
} BoxField;

/* Optional staging buttons and dependent fields share the caller's single draft. Hook text stays valid until the next key. */
typedef struct {
    const char *const *buttons; /* Extra buttons only; count entries. */
    int count;
    const char *(*button)(void *context, BoxField *fields, int number);  /* An extra button was pressed. */
    void (*changed)(void *context, BoxField *fields, int number);        /* A field got another value. */
    const char *(*accept)(void *context, BoxField *fields);              /* OK. Returns a problem, or NULL to close the box. */
    void *context;
    int hidden;                 /* How many of the last fields aren't shown now. `changed` may set it anew. */
} BoxExtras;

/* A measurement form with staging hooks; note may point into the mutable draft. */
int box_form(const Backdrop *backdrop, const char *title, BoxField *fields, int count,
             const char *note, const BoxExtras *extras);

/* A paragraph-style form: 1 for OK, 0 for Cancel; invalid fields keep it open. */
int box_fields(const Backdrop *backdrop, const char *title, BoxField *fields, int count, const char *note);
/* A character-style choice form, with rows followed by OK and Cancel. */
int box_choices(const Backdrop *backdrop, const char *title, BoxField *fields, int count);
#endif
