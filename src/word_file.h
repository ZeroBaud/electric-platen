#ifndef EP_WORD_FILE_H
#define EP_WORD_FILE_H
/* Word for DOS files. Facts and sources: docs/reference/word-doc-format/README.md */
#include "document.h"

/* Opens a file as a document. Reads only its header and the tables of links, sections and names; text and formats
   are read when they are used. On failure returns 0 and sets `problem` to a sentence for the user. */
int word_open(Document *document, const char *path, const char **problem);

/* A plain text is saved as plain text, without formatting.
   Writes the document from its pieces under another name, then puts that file in the place of the old one, which
   becomes .BAK if `keep_old`. The open files stay readable, so undo still works. Refuses if something would be lost,
   also when that only shows while writing. On failure returns 0, with the old file as it was. */
int word_save(const Document *document, const char *path, int keep_old, const char **problem);
#endif
