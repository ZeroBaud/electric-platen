/* Real-mode DOS folder access; paths and names are code page 437 bytes. */
#include "folder.h"
#include "memory.h"

#include <dos.h>
#include <errno.h>
#include <string.h>

/* Accept both spellings of a DOS separator. */
static int is_separator(char letter) { return letter == '/' || letter == '\\'; }

/* Fold ASCII names without altering code page 437 letters. */
static char upper_letter(char letter) {
    return letter >= 'a' && letter <= 'z' ? (char)(letter - 'a' + 'A') : letter;
}

/* Recognize a drive prefix without reading past an empty name. */
static int has_drive(const char *path) {
    char letter = upper_letter(path[0]);
    return letter >= 'A' && letter <= 'Z' && path[1] == ':';
}

/* Ask DOS for a drive's current folder without changing the current drive. */
static int drive_current(unsigned drive, char *path, size_t room) {
    union REGS input, output;
    struct SREGS segments;
    char *tail;
    size_t length;
    if (room < 4) return 0;
    tail = memory_resize(NULL, 260);
    if (!tail) return 0;
    memset(&input, 0, sizeof input);
    segread(&segments);
    input.h.ah = 0x47;
    input.h.dl = (unsigned char)drive;
    segments.ds = FP_SEG(tail);
    input.x.si = FP_OFF(tail);
    intdosx(&input, &output, &segments);
    if (output.x.cflag) { memory_free(tail); return 0; }
    length = strlen(tail);
    if (length + 4 > room) { memory_free(tail); return 0; }
    path[0] = (char)('A' + drive - 1);
    path[1] = ':';
    path[2] = '\\';
    memcpy(path + 3, tail, length + 1);
    memory_free(tail);
    return 1;
}

/* Read the current drive and its full folder name. */
int folder_current(char *path, size_t room) {
    union REGS input, output;
    memset(&input, 0, sizeof input);
    input.h.ah = 0x19;
    intdos(&input, &output);
    return drive_current(output.h.al + 1U, path, room);
}

/* Join DOS paths, resolving drive-relative names and removing dot components. */
int folder_join(const char *folder, const char *name, char *path, size_t room) {
    char *source, *base;
    size_t length, place, start, count, used;
    unsigned drive;
    int result = 0;
    if (room < 4 || room > 65519U) return 0;
    source = memory_resize(NULL, room);
    base = memory_resize(NULL, room);
    if (!source || !base) goto done;
    if (has_drive(name) && is_separator(name[2])) {
        base[0] = upper_letter(name[0]); base[1] = ':'; base[2] = '\\'; base[3] = 0;
        name += 2;
    } else if (has_drive(folder) && is_separator(folder[2])) {
        if (strlen(folder) >= room) goto done;
        strcpy(base, folder);
    } else {
        if (!folder_current(base, room)) goto done;
        if (*folder && !folder_join(base, folder, base, room)) goto done;
    }
    if (has_drive(name)) {
        drive = (unsigned)(upper_letter(name[0]) - 'A' + 1);
        name += 2;
        if (!is_separator(*name) && !drive_current(drive, base, room)) goto done;
        base[0] = (char)('A' + drive - 1);
    }
    if (is_separator(*name)) {
        base[3] = 0;
        while (is_separator(*name)) ++name;
    }
    length = strlen(base);
    if (*name && length && !is_separator(base[length - 1])) {
        if (length + 1 >= room) goto done;
        base[length++] = '\\';
        base[length] = 0;
    }
    if (strlen(name) >= room - length) goto done;
    strcpy(source, base);
    strcpy(source + length, name);
    path[0] = upper_letter(source[0]); path[1] = ':'; path[2] = '\\';
    used = place = 3;
    while (source[place]) {
        while (is_separator(source[place])) ++place;
        start = place;
        while (source[place] && !is_separator(source[place])) ++place;
        count = place - start;
        if (!count || (count == 1 && source[start] == '.')) continue;
        if (count == 2 && source[start] == '.' && source[start + 1] == '.') {
            while (used > 3 && path[used - 1] != '\\') --used;
            if (used > 3) --used;
        } else {
            if (used > 3) path[used++] = '\\';
            while (count--) path[used++] = upper_letter(source[start++]);
        }
    }
    path[used] = 0;
    result = 1;
done:
    memory_free(source); memory_free(base);
    return result;
}

/* Recognize a drive root, including either separator spelling. */
int folder_is_top(const char *folder) {
    return has_drive(folder) && is_separator(folder[2]) && folder[3] == 0;
}

/* Ask DOS whether the selected path is a folder. It knows no attributes for a drive's top folder, so that is searched. A separator at
   the end is left out: the DOS of emulators doesn't mind it, but MS-DOS finds no folder then. */
int folder_exists(const char *path) {
    unsigned attributes;
    const size_t length = strlen(path);
    if (folder_is_top(path)) {
        struct find_t found;
        char pattern[] = "C:\\*.*";
        unsigned status;
        pattern[0] = path[0];
        status = _dos_findfirst(pattern, _A_NORMAL | _A_SUBDIR, &found);
        return !status || status == 2 || status == 18; /* An empty disk is a folder too. */
    }
    if (length > 1 && is_separator(path[length - 1])) {
        char *shorter = memory_resize(NULL, length);
        int exists;
        if (!shorter) return 0;
        memcpy(shorter, path, length - 1);
        shorter[length - 1] = 0;
        exists = folder_exists(shorter);
        memory_free(shorter);
        return exists;
    }
    return _dos_getfileattr(path, &attributes) == 0 && (attributes & _A_SUBDIR);
}

/* Read the DOS calendar without a time-library buffer. */
void folder_today(int *year, int *month, int *day) {
    struct dosdate_t date;
    _dos_getdate(&date);
    *year = date.year; *month = date.month; *day = date.day;
}

/* Read ordinary DOS entries, excluding hidden and system files. */
int folder_read(const char *folder, int (*take)(void *, const FolderEntry *), void *context) {
    struct find_t found;
    FolderEntry entry;
    unsigned status;
    char *pattern;
    size_t number;
    if (!folder_exists(folder)) { errno = ENOENT; return 0; }
    pattern = memory_resize(NULL, 260);
    if (!pattern) { errno = ENOMEM; return 0; }
    if (!folder_join(folder, "*.*", pattern, 260)) { memory_free(pattern); return 0; }
    status = _dos_findfirst(pattern, _A_NORMAL | _A_RDONLY | _A_SUBDIR | _A_ARCH, &found);
    memory_free(pattern);
    if (status) {
        if (status == 2 || status == 18) return 1;
        errno = status == 5 ? EACCES : ENOENT;
        return 0;
    }
    do {
        if (found.name[0] == '.' || (found.attrib & (_A_HIDDEN | _A_SYSTEM | _A_VOLID))) continue;
        for (number = 0; found.name[number]; ++number) found.name[number] = upper_letter(found.name[number]);
        entry.name = found.name;
        entry.is_folder = (found.attrib & _A_SUBDIR) != 0;
        entry.size = found.size;
        entry.year = 1980 + (found.wr_date >> 9);
        entry.month = (found.wr_date >> 5) & 15;
        entry.day = found.wr_date & 31;
        if (!take(context, &entry)) return 1;
    } while ((status = _dos_findnext(&found)) == 0);
    if (status == 18) return 1;
    errno = EACCES;
    return 0;
}

/* Offer assigned drives without checking media, as in the C++ file places. */
void folder_places(int (*take)(void *, const char *, const char *), void *context) {
    unsigned drive;
    for (drive = 1; drive <= 26; ++drive) {
        union REGS input, output;
        char label[3], path[4];
        memset(&input, 0, sizeof input);
        /* MS-DOS Programmer's Reference (1991), Logical Drives, printed pp. 20-21. */
        input.x.ax = 0x4409;
        input.h.bl = (unsigned char)drive;
        intdos(&input, &output);
        if (output.x.cflag) continue;
        label[0] = path[0] = (char)('A' + drive - 1);
        label[1] = path[1] = ':';
        label[2] = 0; path[2] = '\\'; path[3] = 0;
        if (!take(context, label, path)) break;
    }
}
