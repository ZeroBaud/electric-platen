#ifndef EP_SETTINGS_H
#define EP_SETTINGS_H
/* The user's choices, one "name = value" in each line of ep.ini. It is the same file that the C++ version uses. */
#include <stddef.h>

int settings_begin(const char *program);       /* Finds the file's place: on DOS beside the program. 0 if there is none. */
void settings_end(void);
int settings_beside(const char *name, char *path, size_t room); /* The path of a file in the same folder; 0 if there is none. */
int settings_read(const char *name, char *value, size_t room);  /* 0 if it isn't in the file. */
int settings_write(const char *name, const char *value);        /* Leaves all other lines alone. 0 if that failed. */
#endif
