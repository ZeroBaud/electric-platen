#ifndef EP_BOX_H
#define EP_BOX_H
/* Boxes that ask something, drawn over the document. The caller redraws what was under them. */

/* One line of a box. Its value is text, both ways. */
typedef struct {
    const char *label;          /* "&" stands before the shortcut letter. */
    const char *heading;        /* Starts a group, or NULL. */
    enum { FIELD_CHOICE, FIELD_CHECK, FIELD_TEXT } kind; /* FIELD_TEXT can be typed in, or picked from the choices. */
    const char *const *choices; /* Ends with NULL. NULL for a check box. */
    char value[24];             /* Empty if the text has several. A check box: "On", "Off" or empty. */
    int changed;                /* Set by the box when the user changed it. */
    int (*allowed)(int field, const char *value); /* May typed text be accepted? NULL for the other kinds. */
} BoxField;

/* 1 for OK, 0 for Cancel or Escape. A typed value that isn't allowed keeps the box open, at that field. */
int box_fields(const char *title, BoxField *fields, int field_count, const char *hint);
#endif
