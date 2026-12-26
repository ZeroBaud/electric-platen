#ifndef EP_INSERT_BOXES_H
#define EP_INSERT_BOXES_H
/* The boxes of the Insert menu. */
#include "dialog.h"
#include "insert.h"
#include "picture_file.h"

int break_box(const Backdrop *backdrop); /* A BREAK_ of insert.h, or -1. */

/* What the last annotation had; kept while the program runs. The mark is UTF-8. */
typedef struct { char mark[LONGEST_ANNOTATION_MARK * 3 + 1]; int has_date, has_time; } AnnotationChoice;
int annotation_box(const Backdrop *backdrop, AnnotationChoice *choice); /* 0 for Cancel. */

/* Adds and deletes bookmarks itself; for Go To it sets `*from` and `*to` to the bookmark. `notice` gets what to say in the
   bottom line, or an empty text. Returns BOOKMARK_GO_TO, else the last EDIT_ result, or EDIT_NOTHING. */
enum { BOOKMARK_GO_TO = 100 };
int bookmark_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t *from, uint32_t *to, char *notice, size_t room);

int page_numbers_box(const Backdrop *backdrop, Editor *editor, uint32_t cursor, uint32_t from, uint32_t to); /* An EDIT_ result. */

/* Asks for a picture's kind and size and inserts it. `text_width` is the width in twips to begin with. */
int picture_box(const Backdrop *backdrop, Editor *editor, uint32_t *cursor, uint32_t from, uint32_t to,
                const char *path, const char *document_path, int32_t text_width);
#endif
