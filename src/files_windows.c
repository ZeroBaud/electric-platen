/* Wide system calls keep the program's paths independent of the active code page. */
#define EP_FILES_IMPLEMENTATION
#include <windows.h>
#include "files.h"
#include "memory.h"
#include <shellapi.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <io.h>

/* Translate Win32 failures into the errors shared callers inspect. */
int windows_failed(void) {
    DWORD error = GetLastError();
    errno = error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? ENOENT :
        error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS ? EEXIST :
        error == ERROR_NOT_ENOUGH_MEMORY ? ENOMEM : EACCES;
    return -1;
}
/* Reject malformed UTF-8 rather than silently changing a name. */
wchar_t *windows_wide(const char *text) {
    int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    wchar_t *wide;
    if (!count) { errno = EINVAL; return NULL; }
    wide = memory_resize(NULL, (size_t)count * sizeof *wide);
    if (!wide) { errno = ENOMEM; return NULL; }
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, count);
    return wide;
}
/* Return a complete UTF-8 string owned by the caller. */
char *windows_utf8(const wchar_t *text) {
    int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, NULL, 0, NULL, NULL);
    char *result;
    if (!count) { errno = EINVAL; return NULL; }
    result = memory_resize(NULL, (size_t)count);
    if (!result) { errno = ENOMEM; return NULL; }
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, result, count, NULL, NULL);
    return result;
}
/* Never inherit document handles or translate their line endings. */
int windows_open(const char *path, int flags, ...) {
    wchar_t *wide = windows_wide(path);
    int result, mode = 0;
    if (!wide) return -1;
    if (flags & O_CREAT) { va_list args; va_start(args, flags); mode = va_arg(args, int); va_end(args); }
    result = _wopen(wide, (flags & ~_O_TEXT) | _O_BINARY | _O_NOINHERIT, mode);
    memory_free(wide); return result;
}
/* The CRT checks the read-only attribute when write access is requested. */
int windows_access(const char *path, int mode) {
    wchar_t *wide = windows_wide(path); int result;
    if (!wide) return -1;
    result = _waccess(wide, mode); memory_free(wide); return result;
}
/* Preserve the portable stat layout without narrowing file sizes early. */
int windows_stat(const char *path, struct stat *status) {
    wchar_t *wide = windows_wide(path); struct _stat64 details; int result;
    if (!wide) return -1;
    result = _wstat64(wide, &details); memory_free(wide);
    if (!result) {
        memset(status, 0, sizeof *status);
        status->st_mode = details.st_mode; status->st_size = details.st_size;
        status->st_mtime = details.st_mtime;
    }
    return result;
}
/* Windows permissions come from the parent folder. */
int windows_mkdir(const char *path, int mode) {
    wchar_t *wide = windows_wide(path); int result; (void)mode;
    if (!wide) return -1;
    result = CreateDirectoryW(wide, NULL) ? 0 : windows_failed(); memory_free(wide); return result;
}
/* Replace the destination without removing it first. */
int windows_rename(const char *from, const char *to) {
    wchar_t *source = windows_wide(from), *target = windows_wide(to); int result = -1, attempt;
    /* A virus scanner may hold a file that was just written for a moment. */
    for (attempt = 0; source && target && result && attempt < 10; ++attempt) {
        if (attempt) Sleep(50);
        result = MoveFileExW(source, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : windows_failed();
        if (result && errno != EACCES) break;
    }
    memory_free(source); memory_free(target); return result;
}
/* Delete a file using its Unicode spelling. */
int windows_remove(const char *path) {
    wchar_t *wide = windows_wide(path); int result;
    if (!wide) return -1;
    result = DeleteFileW(wide) ? 0 : windows_failed(); memory_free(wide); return result;
}
/* The value stays valid until the next lookup. One that is too long for a path counts as missing. */
char *windows_getenv(const char *name) {
    static char value[1024];
    wchar_t *wide = windows_wide(name), text[1024];
    char *result = NULL;
    DWORD count = wide ? GetEnvironmentVariableW(wide, text, 1024) : 0;
    if (count && count < 1024 && WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1, value, sizeof value, NULL, NULL)) result = value;
    memory_free(wide);
    return result;
}
/* Resolve drive-relative names without requiring the file to exist. */
char *windows_fullpath(char *out, const char *path, size_t room) {
    wchar_t *wide = windows_wide(*path ? path : "."), *full; char *text = NULL; DWORD count;
    if (!wide) return NULL;
    count = GetFullPathNameW(wide, 0, NULL, NULL);
    full = memory_resize(NULL, (size_t)count * sizeof *full);
    if (count && full) { DWORD read = GetFullPathNameW(wide, count, full, NULL); if (read && read < count) text = windows_utf8(full); }
    memory_free(wide); memory_free(full);
    if (!text) return NULL;
    if (strlen(text) >= room) { memory_free(text); errno = ENAMETOOLONG; return NULL; }
    strcpy(out, text); memory_free(text); return out;
}
/* Uses the rules of Windows for capitals, also for letters beyond ASCII. */
int same_path(const char *first, const char *second) {
    wchar_t *one = windows_wide(first), *other = windows_wide(second);
    const int is_same = one && other && CompareStringOrdinal(one, -1, other, -1, TRUE) == CSTR_EQUAL;
    memory_free(one);
    memory_free(other);
    return is_same;
}
/* Rights in Windows depend on too much to be read, so this makes a file and has Windows delete it at once. */
int windows_can_write_in(const char *path, size_t length) {
    static const char name[] = "EPTRY.TMP";
    char *trial = memory_resize(NULL, length + sizeof name);
    wchar_t *wide = NULL;
    HANDLE file = INVALID_HANDLE_VALUE;
    if (trial) {
        memcpy(trial, path, length);
        strcpy(trial + length, name);
        wide = windows_wide(trial);
    }
    if (wide) file = CreateFileW(wide, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS,
                                 FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    memory_free(wide);
    memory_free(trial);
    return file != INVALID_HANDLE_VALUE;
}
/* Include the process number so simultaneous copies have distinct scratch names. */
void windows_scratch_name(char *out, size_t room, unsigned number) {
    wchar_t folder[MAX_PATH + 1]; char *text; char digits[24]; unsigned used = 0; DWORD process = GetCurrentProcessId();
    DWORD length = GetTempPathW(MAX_PATH + 1, folder);
    if (!length || length > MAX_PATH) { *out = 0; return; }
    text = windows_utf8(folder); if (!text) { *out = 0; return; }
    do { digits[used++] = (char)('0' + process % 10); process /= 10; } while (process);
    if (strlen(text) + used + 16 >= room) { memory_free(text); *out = 0; return; }
    strcpy(out, text); strcat(out, "EPTMP"); memory_free(text);
    while (used) { size_t length = strlen(out); out[length] = digits[--used]; out[length + 1] = 0; }
    strcat(out, "-");
    digits[0] = (char)('0' + number / 100); digits[1] = (char)('0' + number / 10 % 10); digits[2] = (char)('0' + number % 10); digits[3] = 0;
    strcat(out, digits); strcat(out, ".TMP");
}
/* Read Unicode arguments and the executable's actual location. */
int windows_arguments(int *count, char ***arguments) {
    wchar_t **wide = CommandLineToArgvW(GetCommandLineW(), count), program[32768]; int number; DWORD length;
    if (!wide) return 0;
    *arguments = memory_resize(NULL, (size_t)*count * sizeof **arguments);
    if (!*arguments) { LocalFree(wide); return 0; }
    memset(*arguments, 0, (size_t)*count * sizeof **arguments);
    length = GetModuleFileNameW(NULL, program, 32768);
    if (!length || length == 32768) { LocalFree(wide); return 0; }
    for (number = 0; number < *count; ++number) {
        (*arguments)[number] = windows_utf8(number ? wide[number] : program);
        if (!(*arguments)[number]) { LocalFree(wide); return 0; }
    }
    LocalFree(wide); return 1;
}
/* Release only memory owned by the program. */
void windows_arguments_free(int count, char **arguments) {
    int number; if (!arguments) return;
    for (number = 0; number < count; ++number) memory_free(arguments[number]);
    memory_free(arguments);
}
/* GUI programs report startup failures without a console. */
void windows_problem(const char *problem) {
    wchar_t *wide = windows_wide(problem);
    if (wide) MessageBoxW(NULL, wide, L"Electric Platen", MB_OK | MB_ICONERROR);
    memory_free(wide);
}
