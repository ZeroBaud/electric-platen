/* Reading and changing ep.ini. */
#include "settings.h"
#include "memory.h"
#include "view_settings.h"
#include "files.h"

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

#ifdef _WIN32
#define HAS_BACKSLASHES 1
#else
#define HAS_BACKSLASHES 0
#endif

enum { LARGEST_FILE = 32000 };
static char *settings_file; /* Its full path, or NULL. */
static char *held; /* The file's text between settings_hold() and settings_release(). */
static size_t held_length;
static int held_is_changed;
static char *failure_message; /* Allocated only after a failed save; returned messages must outlive this overlay. */

/* Keep the C++ diagnostic wording without reserving a path-sized resident buffer. */
static void remember_failure(const char *reason, const char *detail) {
    static const char prefix[] = "Cannot save preferences: ";
    const size_t room = sizeof prefix + strlen(reason) + (settings_file ? strlen(settings_file) : 0) + strlen(detail) + 1;
    char *fresh = memory_resize(failure_message,room);
    if (!fresh) return;
    failure_message = fresh;
    strcpy(fresh,prefix); strcat(fresh,reason);
    if (settings_file) strcat(fresh,settings_file);
    strcat(fresh,detail);
}

/* Return memory owned by settings, so another loaded group cannot overwrite it. */
const char *settings_failure(void) { return failure_message ? failure_message : preferences_save_failed; }

/* The file's bytes and a zero, in memory to be freed. An absent file is empty; NULL if it can't be read. */
static char *read_whole(size_t *length) {
    char *text = NULL;
    const int file = open(settings_file, O_RDONLY | O_BINARY);
    const long size = file < 0 ? 0 : (long)lseek(file, 0, SEEK_END);
    *length = 0;
    if ((file >= 0 || errno == ENOENT) && size >= 0 && size < LARGEST_FILE) text = memory_resize(NULL, (size_t)size + 1);
    if (text && size && (lseek(file, 0, SEEK_SET) != 0 || read(file, text, (unsigned)size) != (int)size)) {
        memory_free(text);
        text = NULL;
    }
    if (file >= 0) close(file);
    if (!text) return NULL;
    *length = (size_t)size;
    text[*length] = 0;
    return text;
}

int settings_hold(void) {
    if (!held && settings_file) held = read_whole(&held_length);
    held_is_changed = 0;
    return held != NULL;
}

/* The file's text: the held one, or read for this once. */
static char *take_text(size_t *length) {
    if (held) { *length = held_length; return held; }
    return settings_file ? read_whole(length) : NULL;
}

/* Gives up what take_text() returned. */
static void leave_text(char *text) { if (text != held) memory_free(text); }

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
    char *text = take_text(&length);
    const char *line, *end, *from, *to;
    int found = 0;
    if (!text) return 0;
    for (line = text; *line; line = *end ? end + 1 : end) {
        end = find(line, text + length, '\n');
        if (!sets_name(line, end, name, &from, &to)) continue;
        if ((size_t)(to - from) >= room) {
            if (room) *value = 0; /* An invalid last duplicate must not keep an earlier choice. */
            found = room != 0;
            continue;
        }
        memcpy(value, from, (size_t)(to - from)); /* The last one counts. */
        value[to - from] = 0;
        found = 1;
    }
    leave_text(text);
    return found;
}

/* Scheme migration needs every assignment: a future name must not override an earlier recognised scheme. */
void settings_values(const char *name, void (*visit)(void *, const char *), void *context) {
    size_t length;
    char *text = take_text(&length);
    const char *line, *end, *from, *to;
    if (!text) return;
    for (line = text; *line; line = *end ? end+1 : end) {
        char saved;
        end = find(line,text+length,'\n');
        if (!sets_name(line,end,name,&from,&to)) continue;
        saved = *to; *(char *)to = 0;
        visit(context,from);
        *(char *)to = saved;
    }
    leave_text(text);
}

/* Adds bytes to a text that has room for them. */
static void put(char **to, const char *bytes, size_t length) {
    memcpy(*to, bytes, length);
    *to += length;
}

/* Adds "name = value" and the line's old comment, if it had one. */
static void put_setting(char **to, const char *name, const char *value, const char *comment, const char *end) {
    put(to, name, strlen(name));
    put(to, " = ", 3);
    put(to, value, strlen(value));
    if (comment != end) put(to, " ", 1);
    put(to, comment, (size_t)(end - comment));
    put(to, "\n", 1);
}

/* The old lines with the new value in its old place, or at the end; without the setting if `value` is NULL.
   Returns NULL if there isn't enough memory. */
static char *changed_text(const char *text, size_t *length, const char *name, const char *value) {
    static const char heading[] = "# Electric Platen preferences: on or off\n";
    const char *line, *end, *from, *to;
    char *const fresh = memory_resize(NULL, *length + sizeof heading + strlen(name) + (value ? strlen(value) : 0) + 8);
    char *at = fresh;
    int is_written = 0;
    if (!fresh) return NULL;
    if (!*length) put(&at, heading, sizeof heading - 1);
    for (line = text; line < text + *length; line = end < text + *length ? end + 1 : end) {
        end = find(line, text + *length, '\n');
        if (!sets_name(line, end, name, &from, &to)) {
            put(&at, line, (size_t)(end - line));
            put(&at, "\n", 1);
        } else if (!value) {
            const char *comment = find(line, end, '#');
            if (comment != end) { put(&at, comment, (size_t)(end - comment)); put(&at, "\n", 1); }
        } else if (!is_written) {
            put_setting(&at, name, value, find(line, end, '#'), end);
            is_written = 1;
        }
    }
    if (value && !is_written) put_setting(&at, name, value, text, text);
    *at = 0;
    *length = (size_t)(at - fresh);
    return fresh;
}

/* Makes the folders above the file that don't exist yet. */
static void make_folders(void) {
#ifndef __WATCOMC__
    char *place;
    for (place = settings_file + 1; *place; ++place) {
        const char divider = *place;
        if (divider != '/' && !(HAS_BACKSLASHES && divider == '\\')) continue;
        *place = 0;
        mkdir(settings_file, 0777);
        *place = divider;
    }
#endif
}

/* Writes the whole file. The new one takes the old one's place only once it is complete. */
static int write_whole(const char *text, size_t length) {
    const size_t name_length = strlen(settings_file);
    char *fresh = memory_resize(NULL, name_length + 1);
    const char *reason = "Can't write ";
    int file, fine = 0;
    make_folders();
    if (fresh) {
        strcpy(fresh, settings_file);
        strcpy(fresh + name_length - 3, "new");
        file = open(fresh, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0666);
        if (file >= 0) {
            reason = "Error writing ";
            fine = write(file, text, (unsigned)length) == (int)length;
            if (close(file)) fine = 0;
#ifdef __WATCOMC__
            if (fine) remove(settings_file); /* DOS doesn't rename onto an existing file. */
#endif
            if (fine) { reason = "Can't save "; fine = rename(fresh, settings_file) == 0; }
            if (!fine) remove(fresh);
        }
    }
    memory_free(fresh);
    if (!fine) remember_failure(reason, "");
    return fine;
}

int settings_release(void) {
    const int fine = !held || !held_is_changed || write_whole(held, held_length);
    memory_free(held);
    held = NULL;
    return fine;
}

int settings_write(const char *name, const char *value) {
    size_t length, old_length;
    char *text, *fresh;
    int fine;
    if (!settings_file) { remember_failure("No preferences file location is available", ""); return 0; }
    text = take_text(&old_length);
    length = old_length;
    fresh = text ? changed_text(text, &length, name, value) : NULL;
    if (!fresh) {
        leave_text(text);
        remember_failure("Can't write ", "");
        return 0;
    }
    if (length == old_length && !memcmp(fresh, text, length)) { /* It is so already. */
        leave_text(text);
        memory_free(fresh);
        return 1;
    }
    memory_free(text);
    if (held) {
        held = fresh;
        held_length = length;
        held_is_changed = 1;
        return 1;
    }
    fine = write_whole(fresh, length);
    memory_free(fresh);
    return fine;
}

/* Use the same atomic replacement for removal as for changing a choice. */
int settings_remove(const char *name) { return settings_write(name, NULL); }

/* Joins two parts and the file's name to its path. */
static int set_place(const char *folder, size_t length, const char *rest) {
    settings_file = memory_resize(NULL, length + strlen(rest) + 1);
    if (!settings_file) return 0;
    memcpy(settings_file, folder, length);
    strcpy(settings_file + length, rest);
    return 1;
}

#if defined(__WATCOMC__) || defined(_WIN32)
/* How much of the program's path is its folder. */
static size_t program_folder(const char *program) {
    size_t length = strlen(program);
    while (length && program[length - 1] != '\\' && program[length - 1] != '/' && program[length - 1] != ':') --length;
    return length;
}
#endif

#ifdef __WATCOMC__
int settings_begin(const char *program) { return set_place(program, program_folder(program), "ep.ini"); }
#else
int settings_begin(const char *program) {
#ifdef _WIN32
    static const char home_name[] = "USERPROFILE", rest[] = "\\Electric Platen\\ep.ini";
#else
    static const char home_name[] = "HOME", rest[] = "/.config/electric-platen/ep.ini";
#endif
    const char *folder = getenv("XDG_CONFIG_HOME");
    if (folder && *folder) return set_place(folder, strlen(folder), "/electric-platen/ep.ini");
#ifdef _WIN32
    if (windows_can_write_in(program, program_folder(program))) return set_place(program, program_folder(program), "ep.ini");
#else
    (void)program;
#endif
    folder = getenv(home_name);
    return folder && *folder && set_place(folder, strlen(folder), rest);
}
#endif

void settings_end(void) {
    memory_free(held);
    held = NULL;
    memory_free(settings_file);
    settings_file = NULL;
    memory_free(failure_message);
    failure_message = NULL;
}
