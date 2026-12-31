/* Files, folders and settings on Windows: names with any letters, drives, network paths, and safe replacing.
 * files_check FOLDER (a new folder for the test's own files). Prints "same" if all is right. Only for Windows. */
#include "../src/edit.h"
#include "../src/files.h"
#include "../src/folder.h"
#include "../src/memory.h"
#include "../src/settings.h"
#include "../src/store.h"
#include "../src/style_sheet.h"
#include "../src/text_file.h"
#include "../src/word_file.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* A folder and a document with accents, Cyrillic, and a letter beyond the 16-bit ones. */
#define FOLDER_NAME "caf\xC3\xA9 \xD0\x96 \xF0\x9F\x98\x80"
#define FILE_NAME "R\xC3\xA9sum\xC3\xA9 \xD0\x96.DOC"
enum { ROOM = 260 };
static int faults;

/* Notes something that isn't as it should be. */
static void expect(int is_right, const char *what) {
    if (is_right) return;
    printf("wrong: %s (errno %d, Windows %lu)\n", what, errno, (unsigned long)GetLastError());
    ++faults;
}

/* UTF-8 as Windows wants it, apart from the program's own code for that. */
static const wchar_t *wide(const char *text) {
    static wchar_t letters[2][ROOM * 2];
    static int turn;
    turn = !turn;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, letters[turn], ROOM * 2);
    return letters[turn];
}

/* 1 if there is such a file or folder. */
static int is_there(const char *path) { return GetFileAttributesW(wide(path)) != INVALID_FILE_ATTRIBUTES; }

/* The size of a file, or -1. */
static long size_of(const char *path) {
    WIN32_FILE_ATTRIBUTE_DATA facts;
    return GetFileAttributesExW(wide(path), GetFileExInfoStandard, &facts) ? (long)facts.nFileSizeLow : -1;
}

/* Makes a file with a text in it. */
static void make_file(const char *path, const char *text) {
    FILE *file = _wfopen(wide(path), L"wb");
    expect(file != NULL, path);
    if (file) { fputs(text, file); fclose(file); }
}

/* Joins a folder and a name, and compares; without `wanted` it must be refused. */
static void join(const char *folder, const char *name, const char *wanted) {
    char path[ROOM], text[ROOM * 3];
    const int is_joined = folder_join(folder, name, path, sizeof path);
    snprintf(text, sizeof text, "%s + %s = %s", folder, name, is_joined ? path : "refused");
    expect(wanted ? is_joined && !strcmp(path, wanted) : !is_joined, text);
}

/* What a listed folder must hold. */
typedef struct { int documents, folders, hidden, count; } Listing;

/* Counts the names that are looked for. */
static int take_name(void *context, const FolderEntry *entry) {
    Listing *listing = context;
    ++listing->count;
    if (!strcmp(entry->name, FILE_NAME) && !entry->is_folder && entry->size == 5 && entry->year > 2000 && entry->month) ++listing->documents;
    if (!strcmp(entry->name, "Folder") && entry->is_folder) ++listing->folders;
    if (!strcmp(entry->name, "secret.doc") || entry->name[0] == '.') ++listing->hidden;
    return 1;
}

/* Counts the places to jump to, and notes that the drive of the test is one of them. */
static int take_place(void *context, const char *label, const char *path) {
    char *drives = context;
    if (label[0] && label[1] == ':') drives[(path[0] - 'A') & 31] = 1;
    return 1;
}

/* Paths of all kinds. The present folder is `folder`. */
static void check_paths(const char *folder) {
    char long_name[ROOM + 20], path[ROOM];
    join("C:\\one", "two.doc", "C:\\one\\two.doc");
    join("C:\\one\\", "../Two/./three.DOC", "C:\\Two\\three.DOC");
    join("C:/one/two", "..\\..\\..\\x", "C:\\x");
    join("C:\\one", "\\two", "C:\\two");
    join("C:\\one", "/two/", "C:\\two");
    join("C:\\one", "D:\\two", "D:\\two");
    join("C:\\one", "", "C:\\one");
    join("C:\\", "..", "C:\\");
    join("\\\\server\\Shared Files", "a\\b.doc", "\\\\server\\Shared Files\\a\\b.doc");
    join("\\\\server\\share\\a", "..\\..\\..\\b", "\\\\server\\share\\b");
    join("\\\\server\\share\\a", "\\b", "\\\\server\\share\\b");
    join("C:\\one", "//server/share/b", "\\\\server\\share\\b");
    join("C:\\one", FILE_NAME, "C:\\one\\" FILE_NAME);
    memset(long_name, 'n', sizeof long_name);
    long_name[sizeof long_name - 1] = 0;
    join("C:\\", long_name, NULL);
    expect(folder_is_top("C:\\") && folder_is_top("\\\\server\\share\\"), "tops");
    expect(!folder_is_top("C:\\one") && !folder_is_top("\\\\server\\share\\one"), "not tops");
    expect(folder_current(path, sizeof path) && !strcmp(path, folder), "the present folder");
    join("", "x.doc", strcat(strcpy(path, folder), "\\x.doc"));
}

/* Lists a folder, and what must not be shown. */
static void check_listing(void) {
    Listing listing = {0, 0, 0, 0};
    char drives[32] = {0}, present[ROOM];
    make_file(FILE_NAME, "12345");
    make_file("secret.doc", "x");
    make_file(".dotted", "x");
    SetFileAttributesW(L"secret.doc", FILE_ATTRIBUTE_HIDDEN);
    CreateDirectoryW(L"Folder", NULL);
    expect(folder_read(".", take_name, &listing), "reading a folder");
    expect(listing.documents == 1 && listing.folders == 1 && !listing.hidden && listing.count == 2, "what is in the folder");
    expect(!folder_read("nowhere", take_name, &listing), "reading a folder that isn't there");
    expect(folder_exists("Folder") && folder_exists("folder\\") && !folder_exists(FILE_NAME) && !folder_exists("nowhere"), "folder_exists");
    folder_places(take_place, drives);
    expect(folder_current(present, sizeof present) && drives[(present[0] - 'A') & 31], "the drives");
    SetFileAttributesW(L"secret.doc", FILE_ATTRIBUTE_NORMAL);
    DeleteFileW(L"secret.doc");
    DeleteFileW(L".dotted");
}

/* Saves over an open document, by a name with other capitals, while undo still needs the old files. */
static void check_saving(void) {
    static const char other_capitals[] = "R\xC3\xA9SUM\xC3\xA9 \xD0\x96.doc", backup[] = "R\xC3\xA9sum\xC3\xA9 \xD0\x96.BAK";
    Document document;
    Editor editor;
    const char *problem = NULL;
    uint32_t cursor = 0, length;
    int round, step;
    long first_size;
    DeleteFileW(wide(FILE_NAME));
    if (!document_new(&document, FILE_NAME)) { expect(0, "a new document"); return; }
    editor_begin(&editor, &document);
    for (step = 0; step < 3000; ++step) edit_letter(&editor, &cursor, 'a' + (uint32_t)step % 26);
    expect(word_save(&editor.document, FILE_NAME, 1, &problem), problem ? problem : "saving a new file");
    editor_free(&editor);
    first_size = size_of(FILE_NAME);
    expect(first_size > 3000 && !is_there(backup), "the new file");
    if (!document_open(&document, FILE_NAME, &problem)) { expect(0, problem); return; }
    editor_begin(&editor, &document);
    length = editor.document.length;
    for (round = 0; round < 3; ++round) {
        cursor = 100;
        edit_cursor_moved(&editor);
        for (step = 0; step < 600; ++step) edit_letter(&editor, &cursor, 'z');
        problem = NULL;
        expect(word_save(&editor.document, round == 1 ? other_capitals : FILE_NAME, 1, &problem), problem ? problem : "saving again");
        expect(is_there(backup) && size_of(FILE_NAME) > first_size, "the file and its backup");
        while (edit_undo(&editor, &cursor) == EDIT_DONE) {}
        expect(editor.document.length == length, "undo after saving");
    }
    /* A file that is protected must stay as it is. */
    SetFileAttributesW(wide(FILE_NAME), FILE_ATTRIBUTE_READONLY);
    problem = NULL;
    expect(!word_save(&editor.document, FILE_NAME, 1, &problem) && problem, "a protected file");
    SetFileAttributesW(wide(FILE_NAME), FILE_ATTRIBUTE_NORMAL);
    /* Another program holds the file: the save fails, and nothing is lost or left behind. */
    {
        const long size = size_of(FILE_NAME);
        HANDLE holder = CreateFileW(wide("other.doc"), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        DWORD count;
        expect(WriteFile(holder, "busy", 4, &count, NULL) && count == 4, "a file in use");
        problem = NULL;
        expect(!word_save(&editor.document, "other.doc", 1, &problem) && problem, "saving over a file in use");
        CloseHandle(holder);
        expect(size_of("other.doc") == 4 && size_of(FILE_NAME) == size, "the file that was in use");
        DeleteFileW(L"other.doc");
    }
    editor_free(&editor);
}

/* Writes a style sheet twice, the second time over the first, in folders that aren't there yet. */
static void check_styles(void) {
    static const char path[] = "new\\\xD0\x96\\MY.STY";
    const char *problem = NULL;
    StyleSheet *sheet = style_sheet_normal(&problem);
    int round;
    expect(sheet != NULL, "the Normal style sheet");
    if (!sheet) return;
    for (round = 0; round < 2; ++round) expect(style_sheet_write(sheet, path, &problem), problem ? problem : "a style sheet");
    expect(is_there("new\\\xD0\x96\\MY.BAK"), "the style sheet's backup");
    style_sheet_release(sheet);
    sheet = style_sheet_read(path, &problem);
    expect(sheet != NULL, "reading the style sheet");
    style_sheet_release(sheet);
}

/* ep.ini belongs beside the program, or in the user's own folder if nothing can be written there. Both names can have any letters. */
static void check_settings(const char *folder) {
    char path[ROOM], program[ROOM], value[20];
    int round;
    strcat(strcpy(path, folder), "\\data");
    _wputenv(L"XDG_CONFIG_HOME=");
    SetEnvironmentVariableW(L"XDG_CONFIG_HOME", NULL);
    { wchar_t setting[ROOM * 2] = L"USERPROFILE="; wcscat(setting, wide(path)); _wputenv(setting); }
    CreateDirectoryW(wide(path), NULL);
    strcat(strcpy(program, folder), "\\EP.EXE");
    for (round = 0; round < 4; ++round) {
        if (round == 2) strcat(strcpy(program, folder), "\\no such folder\\EP.EXE"); /* Nothing can be written there. */
        expect(settings_begin(program), "the place of ep.ini");
        expect(settings_write("layout", round & 1 ? "on" : "off"), settings_failure());
        expect(settings_read("layout", value, sizeof value) && !strcmp(value, round & 1 ? "on" : "off"), "reading a setting");
        settings_end();
        if (round == 1) expect(is_there("ep.ini") && !is_there("data\\Electric Platen"), "ep.ini beside the program");
    }
    expect(is_there("data\\Electric Platen\\ep.ini"), "ep.ini in the user's folder");
    expect(!is_there("EPTRY.TMP"), "the trial file was left behind");
}

/* 1 if a file with such a name is in the present folder. */
static int any_file(const wchar_t *pattern) {
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(pattern, &found);
    if (search == INVALID_HANDLE_VALUE) return 0;
    FindClose(search);
    return 1;
}

/* Runs all checks in a folder of their own. */
int main(int count, char **arguments) {
    char folder[ROOM];
    wchar_t letters[ROOM];
    if (count != 2) return 2;
    CreateDirectoryA(arguments[1], NULL);
    SetCurrentDirectoryA(arguments[1]);
    CreateDirectoryW(wide(FOLDER_NAME), NULL);
    if (!SetCurrentDirectoryW(wide(FOLDER_NAME)) || !GetCurrentDirectoryW(ROOM, letters)) return 2;
    WideCharToMultiByte(CP_UTF8, 0, letters, -1, folder, sizeof folder, NULL, NULL);
    /* Temporary files go here too, so the scratch file's name also has such letters. */
    SetEnvironmentVariableW(L"TEMP", letters);
    SetEnvironmentVariableW(L"TMP", letters);
    { wchar_t setting[ROOM + 8] = L"TEMP="; wcscat(setting, letters); _wputenv(setting); }
    if (!store_open(4) || !formats_open()) return 2;
    check_paths(folder);
    check_listing();
    check_saving();
    check_styles();
    check_settings(folder);
    formats_close();
    store_close();
    expect(!any_file(L"EP*.TMP"), "a temporary file was left behind");
    expect(!memory_in_use(), "memory was not freed");
    if (!faults) puts("same");
    return faults != 0;
}
