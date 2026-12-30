#ifndef EP_FILES_H
#define EP_FILES_H
/* The system's calls for files. Within the program a path is in UTF-8 on Windows as on Linux, so on Windows the usual calls
   are replaced here by those of files_windows.c. Elsewhere this only includes the usual headers. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#include <wchar.h>

/* Text for Windows and back, in memory to be freed; NULL if it isn't valid. */
wchar_t *windows_wide(const char *text);
char *windows_utf8(const wchar_t *text);
int windows_failed(void); /* Puts the reason of the last failure into errno, and returns -1. */

/* Like the calls without `windows_`, but with UTF-8 names. */
int windows_open(const char *path, int flags, ...);
int windows_access(const char *path, int mode);
int windows_stat(const char *path, struct stat *status);
int windows_mkdir(const char *path, int mode);
int windows_rename(const char *from, const char *to); /* Also onto an existing file, which it replaces in one step. */
int windows_remove(const char *path);
char *windows_getenv(const char *name);               /* Good until the next call. */
char *windows_fullpath(char *out, const char *path, size_t room);

int same_path(const char *first, const char *second); /* 1 if two names differ at most in capitals. */
int windows_can_write_in(const char *path, size_t length); /* 1 if a file can be made in the folder these letters name. */
void windows_scratch_name(char *out, size_t room, unsigned number); /* Empty if there is none. */
/* The command line, with the program's full path first. 0 if it can't be read; free it even then. */
int windows_arguments(int *count, char ***arguments);
void windows_arguments_free(int count, char **arguments);
void windows_problem(const char *problem);            /* Shows it in a box, as there is no terminal. */

#ifndef EP_FILES_IMPLEMENTATION
#define open windows_open
#define access windows_access
#define stat(path, status) windows_stat(path, status)
#define mkdir windows_mkdir
#define rename windows_rename
#define remove windows_remove
#define getenv windows_getenv
#define _fullpath windows_fullpath
#define fsync _commit
#endif
#else
#define same_path(first, second) (!strcmp(first, second))
#endif
#endif
