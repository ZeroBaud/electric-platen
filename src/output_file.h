#ifndef EP_OUTPUT_FILE_H
#define EP_OUTPUT_FILE_H
/* A file that is written from beginning to end, such as pages for a printer. It gets its name only once it is complete, so that a file
   of that name is never lost to one that was broken off. */
#include <stddef.h>

typedef struct OutputFile OutputFile;
OutputFile *output_open(const char *path);          /* NULL if that can't be created, or without memory. */
void output_byte(OutputFile *output, int byte);
int output_close(OutputFile *output, int is_wanted); /* Unless it is wanted, nothing stays of it. Returns 0 if it couldn't be written. */

/* For those that write by themselves: creates a file beside the one that is wanted, under a name that isn't taken, which goes to `name`
   (OUTPUT_PATH_ROOM bytes). Returns its number or -1. Then puts it in the place of the one that is wanted; returns 0 if that fails. */
enum { OUTPUT_PATH_ROOM = 260 };
int output_create_temporary(char *name, const char *path);
int output_replace(const char *temporary, const char *path);
#endif
