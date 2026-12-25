#ifndef EP_WORD_FILE_H
#define EP_WORD_FILE_H
/* Reads Word for DOS documents. Facts and sources: docs/reference/word-doc-format/README.md */
#include "document.h"

/* Reads a file into `document`. On failure returns 0, leaves the document empty and
   sets `problem` to a sentence for the user. The file is read piece by piece. */
int word_read(Document *document, const char *path, const char **problem);

/* Writes the document as a Word file, first under another name, so that a failed save leaves the old
   file as it was. On failure returns 0 and sets `problem` to a sentence for the user. Refuses a
   document with `cannot_save`. */
int word_write(const Document *document, const char *path, const char **problem);
#endif
