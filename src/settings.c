/* Reading and changing ep.ini. */
#include "settings.h"
#include "memory.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __WATCOMC__
#include <direct.h>
#endif

#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { LARGEST_FILE = 32000 };
static char *settings_file; /* Its full path, or NULL. */

/* The file's bytes and a zero, in memory to be freed. An absent file is empty; NULL if it can't be read. */
static char *read_whole(size_t *length) {
    char *text = memory_resize(NULL, LARGEST_FILE + 1u);
    int file, count = 0;
    *length = 0;
    if (!text) return NULL;
    file = open(settings_file, O_RDONLY | O_BINARY);
    if (file < 0 && errno != ENOENT) { memory_free(text); return NULL; }
    if (file >= 0) {
        while (*length < LARGEST_FILE && (count = (int)read(file, text + *length, (unsigned)(LARGEST_FILE - *length))) > 0) *length += (size_t)count;
        close(file);
    }
    if (count < 0 || *length == LARGEST_FILE) { memory_free(text); return NULL; }
    text[*length] = 0;
    return text;
}

/* Leaves out the blanks around a part of a line. */
static void trim(const char **from, const char **to) {
    while (*from < *to && (**from == ' ' || **from == '\t' || **from == '\r')) ++*from;
    while (*to > *from && ((*to)[-1] == ' ' || (*to)[-1] == '\t' || (*to)[-1] == '\r')) --*to;
}

/* The first place of a letter in a part of a line, or its end. */
static const char *find(const char *from, const char *to, char letter) {
    while (from < to && *from != letter) ++from;
    return from;
}

/* If a line sets this name, returns 1 and where its value stands. A "#" begins a comment. */
static int sets_name(const char *line, const char *end, const char *name, const char **from, const char **to) {
    const char *comment = find(line, end, '#'), *equals = find(line, comment, '='), *name_end = equals;
    if (equals == comment) return 0;
    trim(&line, &name_end);
    if ((size_t)(name_end - line) != strlen(name) || memcmp(line, name, strlen(name))) return 0;
    *from = equals + 1;
    *to = comment;
    trim(from, to);
    return 1;
}

int settings_beside(const char *name, char *path, size_t room) {
    size_t length, folder = 0;
    if (!settings_file) return 0;
    for (length = 0; settings_file[length]; ++length)
        if (settings_file[length] == '/' || settings_file[length] == '\\' || settings_file[length] == ':') folder = length + 1;
    if (folder + strlen(name) >= room) return 0;
    memcpy(path, settings_file, folder);
    strcpy(path + folder, name);
    return 1;
}

int settings_read(const char *name, char *value, size_t room) {
    size_t length;
    char *text = settings_file ? read_whole(&length) : NULL;
    const char *line, *end, *from, *to;
    int found = 0;
    if (!text) return 0;
    for (line = text; *line; line = *end ? end + 1 : end) {
        end = find(line, text + length, '\n');
        if (!sets_name(line, end, name, &from, &to) || (size_t)(to - from) >= room) continue;
        memcpy(value, from, (size_t)(to - from)); /* The last one counts. */
        value[to - from] = 0;
        found = 1;
    }
    memory_free(text);
    return found;
}

/* Writes bytes and returns 0 if that failed. */
static int put(int file, const char *bytes, size_t length) {
    return !length || write(file, bytes, (unsigned)length) == (int)length;
}

/* Writes "name = value" and the line's old comment, if it had one. */
static int put_setting(int file, const char *name, const char *value, const char *comment, const char *end) {
    return put(file, name, strlen(name)) && put(file, " = ", 3) && put(file, value, strlen(value)) &&
           (comment == end || put(file, " ", 1)) && put(file, comment, (size_t)(end - comment)) && put(file, "\n", 1);
}

/* Writes the old lines with the new value in its old place, or at the end. */
static int put_all(int file, const char *text, size_t length, const char *name, const char *value) {
    static const char heading[] = "# Electric Platen preferences: on or off\n";
    const char *line, *end, *from, *to;
    int is_written = 0, fine = length || put(file, heading, sizeof heading - 1);
    for (line = text; fine && line < text + length; line = end < text + length ? end + 1 : end) {
        end = find(line, text + length, '\n');
        if (!sets_name(line, end, name, &from, &to)) fine = put(file, line, (size_t)(end - line)) && put(file, "\n", 1);
        else if (!is_written) {
            fine = put_setting(file, name, value, find(line, end, '#'), end);
            is_written = 1;
        }
    }
    return fine && (is_written || put_setting(file, name, value, text, text));
}

/* Makes the folders above the file that don't exist yet. */
static void make_folders(void) {
#ifndef __WATCOMC__
    char *place;
    for (place = settings_file + 1; *place; ++place) {
        if (*place != '/') continue;
        *place = 0;
        mkdir(settings_file, 0777);
        *place = '/';
    }
#endif
}

int settings_write(const char *name, const char *value) {
    size_t length, name_length;
    char *text, *fresh;
    int file, fine = 0;
    if (!settings_file) return 0;
    make_folders();
    text = read_whole(&length);
    name_length = strlen(settings_file);
    fresh = memory_resize(NULL, name_length + 1);
    if (text && fresh) {
        /* A new file takes the old one's place only once it is complete. */
        strcpy(fresh, settings_file);
        strcpy(fresh + name_length - 3, "new");
        file = open(fresh, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
        if (file >= 0) {
            fine = put_all(file, text, length, name, value);
            if (close(file)) fine = 0;
#ifdef __WATCOMC__
            if (fine) remove(settings_file); /* DOS doesn't rename onto an existing file. */
#endif
            fine = fine && rename(fresh, settings_file) == 0;
            if (!fine) remove(fresh);
        }
    }
    memory_free(fresh);
    memory_free(text);
    return fine;
}

/* Joins two parts and the file's name to its path. */
static int set_place(const char *folder, size_t length, const char *rest) {
    settings_file = memory_resize(NULL, length + strlen(rest) + 1);
    if (!settings_file) return 0;
    memcpy(settings_file, folder, length);
    strcpy(settings_file + length, rest);
    return 1;
}

int settings_begin(const char *program) {
#ifdef __WATCOMC__
    size_t length = strlen(program);
    while (length && program[length - 1] != '\\' && program[length - 1] != '/' && program[length - 1] != ':') --length;
    return set_place(program, length, "ep.ini");
#else
    const char *folder = getenv("XDG_CONFIG_HOME");
    (void)program;
    if (folder && *folder) return set_place(folder, strlen(folder), "/electric-platen/ep.ini");
    folder = getenv("HOME");
    return folder && *folder && set_place(folder, strlen(folder), "/.config/electric-platen/ep.ini");
#endif
}

void settings_end(void) {
    memory_free(settings_file);
    settings_file = NULL;
}
