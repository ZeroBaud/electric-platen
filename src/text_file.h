#ifndef EP_TEXT_FILE_H
#define EP_TEXT_FILE_H
/* Plain text files. Saving them is part of word_save(). */
#include "document.h"

/* Opens a Word file or a plain text, whichever the file holds; its name doesn't matter.
   On failure returns 0 and sets `problem` to a sentence for the user. */
int document_open(Document *document, const char *path, const char **problem);

/* Begins an empty document for a file that doesn't exist yet: Word's kind if the name ends in .DOC or is empty, else
   plain text. */
int document_new(Document *document, const char *path);
uint8_t usual_text_form(void); /* The text_form for new plain text on this system. */
#endif
