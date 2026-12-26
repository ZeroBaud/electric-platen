/* Linux folder access; jump targets are listed without opening them. */
#include "folder.h"
#include "memory.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Return the current folder without truncating it. */
int folder_current(char *path, size_t room) {
    return room != 0 && getcwd(path, room) != NULL;
}

/* Join and simplify an absolute path, allowing the output to alias either input. */
int folder_join(const char *folder, const char *name, char *path, size_t room) {
    char *source;
    size_t length, used = 1, place = 0, start, count;
    int result = 0;
    if (!room || room > 65519U) return 0;
    source = memory_resize(NULL, room);
    if (!source) return 0;
    source[0] = 0;
    if (*name != '/') {
        if (*folder != '/' && !folder_current(source, room)) goto done;
        length = strlen(source);
        if (length && length + 1 < room) source[length++] = '/';
        if (length + strlen(folder) >= room) goto done;
        strcpy(source + length, folder);
        length += strlen(folder);
        if (*name && length && source[length - 1] != '/') {
            if (length + 1 >= room) goto done;
            source[length++] = '/';
        }
        source[length] = 0;
    }
    length = strlen(source);
    if (strlen(name) >= room - length) goto done;
    strcpy(source + length, name);
    if (room < 2) goto done;
    path[0] = '/';
    while (source[place]) {
        while (source[place] == '/') ++place;
        start = place;
        while (source[place] && source[place] != '/') ++place;
        count = place - start;
        if (!count || (count == 1 && source[start] == '.')) continue;
        if (count == 2 && source[start] == '.' && source[start + 1] == '.') {
            while (used > 1 && path[used - 1] != '/') --used;
            if (used > 1) --used;
        } else {
            if (used > 1) path[used++] = '/';
            memcpy(path + used, source + start, count);
            used += count;
        }
    }
    path[used] = 0;
    result = 1;
done:
    memory_free(source);
    return result;
}

/* Recognize the filesystem root. */
int folder_is_top(const char *folder) { return strcmp(folder, "/") == 0; }

/* Follow a named folder only when the user asks to enter it. */
int folder_exists(const char *path) {
    struct stat status;
    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

/* Supply today's local calendar date. */
void folder_today(int *year, int *month, int *day) {
    time_t now = time(NULL);
    struct tm *date = localtime(&now);
    *year = date ? date->tm_year + 1900 : 0;
    *month = date ? date->tm_mon + 1 : 0;
    *day = date ? date->tm_mday : 0;
}

/* Read visible regular files and folders, closing the stream even after an early stop. */
int folder_read(const char *folder, int (*take)(void *, const FolderEntry *), void *context) {
    DIR *stream = opendir(folder);
    struct dirent *item;
    int result = 1;
    if (!stream) return 0;
    for (;;) {
        struct stat status;
        FolderEntry entry;
        struct tm *date;
        errno = 0;
        item = readdir(stream);
        if (!item) { if (errno) result = 0; break; }
        if (item->d_name[0] == '.') continue;
        if (fstatat(dirfd(stream), item->d_name, &status, 0) != 0) continue;
        if (!S_ISDIR(status.st_mode) && !S_ISREG(status.st_mode)) continue;
        entry.name = item->d_name;
        entry.is_folder = S_ISDIR(status.st_mode);
        entry.size = status.st_size > UINT32_MAX ? UINT32_MAX : (uint32_t)status.st_size;
        date = localtime(&status.st_mtime);
        entry.year = date ? date->tm_year + 1900 : 0;
        entry.month = date ? date->tm_mon + 1 : 0;
        entry.day = date ? date->tm_mday : 0;
        if (!take(context, &entry)) break;
    }
    closedir(stream);
    return result;
}

/* List mount-container names without examining the destinations. */
static int container_places(const char *container, int (*take)(void *, const char *, const char *), void *context) {
    DIR *stream = opendir(container);
    struct dirent *item;
    char *path;
    int more = 1;
    if (!stream) return more;
    path = memory_resize(NULL, 260);
    if (!path) { closedir(stream); return 0; }
    while (more && (item = readdir(stream)) != NULL) {
        if (!strcmp(item->d_name, ".") || !strcmp(item->d_name, "..")) continue;
        if (folder_join(container, item->d_name, path, 260)) more = take(context, item->d_name, path);
    }
    memory_free(path);
    closedir(stream);
    return more;
}

/* Offer Home, root, and the same mount containers as the C++ browser. */
void folder_places(int (*take)(void *, const char *, const char *), void *context) {
    const char *home = getenv("HOME"), *user = getenv("USER");
    char *container;
    if (home && *home && !take(context, "Home", home)) return;
    if (!take(context, "/", "/") || !container_places("/mnt", take, context)) return;
    if (!user || !*user) return;
    container = memory_resize(NULL, 260);
    if (!container) return;
    if (folder_join("/media", user, container, 260) && container_places(container, take, context) &&
        folder_join("/run/media", user, container, 260)) container_places(container, take, context);
    memory_free(container);
}
