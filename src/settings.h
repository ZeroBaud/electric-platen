#ifndef EP_SETTINGS_H
#define EP_SETTINGS_H
/* The user's choices, one "name = value" in each line of ep.ini. It is the same file that the C++ version uses. */
#include <stddef.h>

int settings_begin(const char *program);       /* Finds the file's place. 0 if there is none.
   On DOS and Windows it is beside the program. Where Windows forbids that, as in Program Files, it is in the user's own folder. */
void settings_end(void);
int settings_beside(const char *name, char *path, size_t room); /* The path of a file in the same folder; 0 if there is none. */
void settings_make_folder(void); /* Makes that folder, and those above it, if they don't exist yet. */
int settings_read(const char *name, char *value, size_t room);  /* 0 if it isn't in the file. */
int settings_write(const char *name, const char *value);        /* Leaves all other lines alone. 0 if that failed. */
/* Between these two the file is read once and all changes are kept in memory. The second one writes them; 0 if that failed. */
int settings_hold(void);
int settings_release(void);
int settings_remove(const char *name); /* Removes a known assignment, retaining its comment. */
const char *settings_failure(void); /* Persistent explanation of the last failed write. */
void settings_values(const char *name, void (*visit)(void *, const char *), void *context);
/* Visits matching assignments in order; the visitor must share settings.c's loaded group on DOS. */
#endif
