#ifndef EP_FOLDER_H
#define EP_FOLDER_H
/* What the file box asks the system: folder_linux.c and folder_dos.c each do this their own way. */
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *name;
    int is_folder;
    uint32_t size;             /* In bytes. */
    int year, month, day;      /* When it was changed, in local time; a month of 0 if unknown. */
} FolderEntry;
/* Calls `take` with everything in a folder except names that begin with a dot, and on DOS hidden and system files.
   Stops when it returns 0. Returns 0 if the folder can't be read. */
int folder_read(const char *folder, int (*take)(void *context, const FolderEntry *entry), void *context);
/* The places to jump to: home, / and mounted disks, or on DOS the drives. They aren't looked into. */
void folder_places(int (*take)(void *context, const char *label, const char *path), void *context);
int folder_current(char *path, size_t room);               /* 0 if it is unknown or too long. */
/* The full path of a name in a folder, without "." and "..". A name that is a full path itself stays one. 0 if too long. */
int folder_join(const char *folder, const char *name, char *path, size_t room);
int folder_is_top(const char *folder);                     /* 1 if nothing is above it: "/" or "C:\". */
int folder_exists(const char *path);                       /* 1 if this is a folder. */
void folder_today(int *year, int *month, int *day);
#endif
