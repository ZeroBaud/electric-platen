#ifndef EP_PICTURE_FILE_H
#define EP_PICTURE_FILE_H
/* What kind of picture a file holds, and how a document names it. */
#include <stddef.h>
#include <stdint.h>

extern const char *const picture_kinds[]; /* As Word writes them; ends with NULL. */
typedef struct {
    const char *kind;      /* One of picture_kinds, or "" if it isn't known. */
    int32_t across, down;  /* Its proportions, or 0. */
} PictureFile;
int picture_read(PictureFile *picture, const char *path); /* 0 if the file can't be read or is empty. */
/* The name to store: relative to the document's folder if the picture is in or below it. `document` may be empty.
   0 if there is no room. */
int picture_link_name(char *name, size_t room, const char *picture, const char *document);
/* Finds a linked picture's file, in capitals or small letters. `document` is where the link is from and may be empty. */
int picture_find(const char *name, const char *document, char *path, size_t room);
#endif
