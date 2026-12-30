/* Windows folder access uses Unicode names and never probes jump targets. */
#include "folder.h"
#include <windows.h>
#include "files.h"
#include "memory.h"
#include <string.h>

/* Resolve the current directory without truncation. */
int folder_current(char *path, size_t room) { return windows_fullpath(path, ".", room) != NULL; }
/* Recognize either Windows separator. */
static int divider(char letter) { return letter == '/' || letter == '\\'; }
/* Find the root boundary, including both parts of a network share. */
static size_t root_length(const char *path) {
    size_t place = 0; unsigned parts = 0;
    if (path[0] && path[1] == ':') return divider(path[2]) ? 3 : 2;
    if (divider(path[0]) && divider(path[1])) {
        place = 2;
        while (path[place]) { if (divider(path[place]) && ++parts == 2) return place + 1; ++place; }
        return place;
    }
    return divider(path[0]) ? 1 : 0;
}
/* Normalize full names while keeping parent traversal inside a share. */
int folder_join(const char *folder, const char *name, char *path, size_t room) {
    char *source, *full; size_t length, place, used, root; int result = 0;
    if (!room || room > 65519 || strlen(name) >= 65519 || strlen(folder) >= 65519) return 0;
    source = memory_resize(NULL, 65519); full = memory_resize(NULL, 65519);
    if (!source || !full) goto done;
    if (!folder_current(full, 65519)) goto done;
    if (*folder && !windows_fullpath(full, folder, 65519)) goto done;
    length = strlen(full);
    if (name[0] && name[1] == ':') strcpy(source, name);
    else if (divider(name[0]) && divider(name[1])) strcpy(source, name);
    else {
        if (divider(name[0])) length = root_length(full);
        if (length + strlen(name) + 2 >= 65519) goto done;
        memcpy(source, full, length);
        if (length && !divider(source[length - 1])) source[length++] = '\\';
        strcpy(source + length, name + (divider(name[0]) ? 1 : 0));
    }
    if (!windows_fullpath(full, source, 65519)) goto done;
    root = root_length(full); used = root; place = root;
    memcpy(source, full, root);
    while (full[place]) {
        size_t start, count;
        while (divider(full[place])) ++place;
        start = place; while (full[place] && !divider(full[place])) ++place;
        count = place - start;
        if (!count || (count == 1 && full[start] == '.')) continue;
        if (count == 2 && full[start] == '.' && full[start + 1] == '.') {
            while (used > root && !divider(source[used - 1])) --used;
            if (used > root) --used;
        } else {
            if (used && !divider(source[used - 1])) source[used++] = '\\';
            memcpy(source + used, full + start, count); used += count;
        }
    }
    if (used >= room) goto done;
    source[used] = 0; strcpy(path, source); result = 1;
done:
    memory_free(source); memory_free(full); return result;
}
/* A share and a drive each have their own top. */
int folder_is_top(const char *folder) { return strlen(folder) == root_length(folder); }
/* Only examine destinations the caller actually asks about. */
int folder_exists(const char *path) {
    wchar_t *wide = windows_wide(path); DWORD attributes;
    if (!wide) return 0;
    attributes = GetFileAttributesW(wide); memory_free(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
/* Supply the local calendar date. */
void folder_today(int *year, int *month, int *day) {
    SYSTEMTIME date; GetLocalTime(&date); *year = date.wYear; *month = date.wMonth; *day = date.wDay;
}
/* Enumerate visible entries without changing their spelling. */
int folder_read(const char *folder, int (*take)(void *, const FolderEntry *), void *context) {
    char *pattern = memory_resize(NULL, strlen(folder) + 4); wchar_t *wide;
    WIN32_FIND_DATAW item; HANDLE search; int result = 1;
    if (!pattern) return 0;
    strcpy(pattern, folder); strcat(pattern, "\\*"); wide = windows_wide(pattern); memory_free(pattern);
    if (!wide) return 0;
    search = FindFirstFileW(wide, &item); memory_free(wide);
    if (search == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND && folder_exists(folder)) return 1; /* An empty disk. */
        windows_failed();
        return 0;
    }
    for (;;) {
        FolderEntry entry; FILETIME local; SYSTEMTIME date; char *name;
        if (item.cFileName[0] == L'.' || (item.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM))) goto next;
        name = windows_utf8(item.cFileName); if (!name) goto next; /* Broken names can't be opened anyway. */
        entry.name = name; entry.is_folder = (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        entry.size = item.nFileSizeHigh ? UINT32_MAX : item.nFileSizeLow;
        entry.year = entry.month = entry.day = 0;
        if (FileTimeToLocalFileTime(&item.ftLastWriteTime, &local) && FileTimeToSystemTime(&local, &date)) {
            entry.year = date.wYear; entry.month = date.wMonth; entry.day = date.wDay;
        }
        result = take(context, &entry); memory_free(name);
        if (!result) { result = 1; break; }
next:
        if (!FindNextFileW(search, &item)) {
            result = GetLastError() == ERROR_NO_MORE_FILES;
            if (!result) windows_failed();
            break;
        }
    }
    FindClose(search); return result;
}
/* Listing drive letters never wakes an empty or remote drive. */
void folder_places(int (*take)(void *, const char *, const char *), void *context) {
    const char *home = getenv("USERPROFILE"); DWORD drives = GetLogicalDrives(); unsigned drive;
    if (home && *home && !take(context, "Home", home)) return;
    for (drive = 0; drive < 26; ++drive) if (drives & (1UL << drive)) {
        char label[3] = "A:", path[4] = "A:\\";
        label[0] = path[0] = (char)('A' + drive);
        if (!take(context, label, path)) return;
    }
}
