/* Finds, attaches, changes and saves the style sheets of a document. */
#include "style_files.h"
#include "style_parts.h"
#include "file_box.h"
#include "codepage.h"
#include "folder.h"
#include "memory.h"
#include "sections.h"
#include "settings.h"
#include "utf8.h"
#include "files.h"

#include <string.h>
#include <unistd.h>

enum { NAME_ROOM = 66, FIRST_KNOWN = 0, SPECIAL_BYTE = 3, SPECIAL_BIT = 0x40, NAMES_STYLE = 1, WHOLE_PARAGRAPH = 108 };
static const char no_memory[] = "There isn't enough memory for that.";
static const char long_name[] = "The style sheet name must fit in 65 bytes.";
static const char no_sheet[] = "Attach a style sheet first.";
static char message[NAME_ROOM + 100];   /* A problem with a name in it. */

/* ---- Names ---- */

/* 1 for what stands between the parts of a path. */
static int is_divider(char letter) { return letter == '/' || letter == '\\' || letter == ':'; }

/* Small letters for comparing names. */
static int folded(int letter) { return letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter; }

/* 1 if two names are the same but for capitals. */
static int same_name(const char *first, const char *second) {
#ifdef _WIN32
    return same_path(first, second);
#else
    while (*first && folded((unsigned char)*first) == folded((unsigned char)*second)) { ++first; ++second; }
    return *first == *second;
#endif
}

/* Where the last part of a path begins. */
static size_t folder_length(const char *path) {
    size_t length = 0, place;
    for (place = 0; path[place]; ++place) if (is_divider(path[place])) length = place + 1;
    return length;
}

/* 1 for a name that begins at the top of a disk. */
static int is_full(const char *name) { return is_divider(name[0]) || (name[0] && name[1] == ':'); }

/* Makes a sentence such as "Missing style sheet: X". */
static const char *say(const char *before, const char *name, const char *after) {
    message[0] = 0;
    strncat(message, before, 40);
    strncat(message, name, NAME_ROOM);
    strncat(message, after, sizeof message - 1 - strlen(message));
    return message;
}

/* The folder of a document, as a full path. A new document counts from the present folder. */
static int document_folder(const char *document_path, char *folder) {
    size_t length;
    if (!folder_join("", document_path, folder, PATH_ROOM)) return 0;
    if (!*document_path) return 1;
    length = folder_length(folder);
    while (length > 1 && is_divider(folder[length - 1]) && folder[length - 1] != ':' && folder[length - 2] != ':') --length;
    folder[length] = 0;
    return 1;
}

/* The name to store for a sheet: counted from the document's folder where possible, and as DOS writes it.
   Returns 0 if it is too long. */
static int name_from_folder(const char *path, const char *folder, char *name) {
    size_t same = 0, place, used = 0;
    /* How far both are alike, up to a whole folder. */
    for (place = 0; path[place] && folder[place] && folded(path[place]) == folded(folder[place]); ++place)
        if (is_divider(path[place])) same = place + 1;
    if (!folder[place] && is_divider(path[place])) same = place + 1;
    if (same) {
        for (place = same < strlen(folder) ? same : strlen(folder); folder[place]; ++place)
            if (!is_divider(folder[place]) && (!folder[place + 1] || is_divider(folder[place + 1]))) {
                if (used + 3 >= NAME_ROOM) return 0;
                memcpy(name + used, "..\\", 3);
                used += 3;
            }
    }
    if (used + strlen(path + same) >= NAME_ROOM) return 0;
    strcpy(name + used, path + same);
    for (place = 0; name[place]; ++place) if (name[place] == '/') name[place] = '\\';
    return 1;
}

int style_normal_path(char *path, size_t room) { return settings_beside("NORMAL.STY", path, room); }

/* ---- Finding a file whose name may be written in other letters ---- */

/* What is looked for in a folder, and where its real name goes. */
typedef struct { const char *wanted; char *found; size_t room; int is_folder; } NameSearch;

/* Takes the first name, in the order of the alphabet, that matches but for capitals. */
static int match_name(void *context, const FolderEntry *entry) {
    NameSearch *search = context;
    if (entry->is_folder == search->is_folder && same_name(entry->name, search->wanted) && strlen(entry->name) < search->room &&
        (!*search->found || strcmp(entry->name, search->found) < 0)) strcpy(search->found, entry->name);
    return 1;
}

/* Finds a file by a name that counts from a folder. Returns 0 if it isn't there. */
static int find_file(const char *folder, const char *name, char *path) {
    char part[NAME_ROOM], found[NAME_ROOM * 2], *whole;
    int result = 0;
    if (!folder_join(folder, "", path, PATH_ROOM)) return 0;
    whole = memory_resize(NULL, PATH_ROOM);
    if (!whole) return 0;
    while (is_divider(*name)) ++name;
    for (;;) {
        size_t length = 0;
        NameSearch search;
        while (name[length] && !is_divider(name[length])) ++length;
        memcpy(part, name, length);
        part[length] = 0;
        name += length;
        while (is_divider(*name)) ++name;
        if (!length || !folder_join(path, part, whole, PATH_ROOM)) break;
        if (access(whole, F_OK) != 0) {
            found[0] = 0;
            search.wanted = part;
            search.found = found;
            search.room = sizeof found;
            search.is_folder = *name != 0;
            if (!folder_read(path, match_name, &search) || !*found || !folder_join(path, found, whole, PATH_ROOM)) break;
        }
        strcpy(path, whole);
        if (!*name) { result = !folder_exists(path); break; }
    }
    memory_free(whole);
    return result;
}

/* ---- Files and their versions ---- */

void style_files_free(Editor *editor) {
    while (editor->style_file_count) memory_free(editor->style_files[--editor->style_file_count].path);
    memory_free(editor->style_files);
    editor->style_files = NULL;
    editor->style_file_room = 0;
}

/* Notes a file and the sheet in it. Returns its number, or 0 without memory. */
static unsigned add_file(Editor *editor, const char *path, unsigned sheet) {
    StyleFile file;
    file.path = memory_resize(NULL, strlen(path) + 1);
    if (!file.path) return 0;
    if (editor->style_file_count >= 60000u ||
        !memory_grow((void **)&editor->style_files, &editor->style_file_room, editor->style_file_count + 1, sizeof *editor->style_files)) {
        memory_free(file.path);
        return 0;
    }
    strcpy(file.path, path);
    file.saved = file.working = (uint16_t)sheet;
    file.declined = 0;
    editor->style_files[editor->style_file_count++] = file;
    return (unsigned)editor->style_file_count;
}

/* Reads the Normal sheet: the user's own, or the built-in one. `path` is where the user's would be. */
static StyleSheet *read_normal(char *path, const char **problem) {
    if (!style_normal_path(path, PATH_ROOM)) { *problem = "There is no folder for the Normal style sheet."; return NULL; }
    return access(path, F_OK) == 0 ? style_sheet_read(path, problem) : style_sheet_normal(problem);
}

/* Takes over a sheet under a name. With `cursor` it is an undo step. */
static const char *attach(Editor *editor, const uint32_t *cursor, const char *name, StyleSheet *sheet, const char *path) {
    Attachment attachment;
    if (strlen(name) >= NAME_ROOM) { style_sheet_release(sheet); return long_name; }
    memset(&attachment, 0, sizeof attachment);
    strcpy(attachment.name, name);
    if (sheet) {
        attachment.sheet = (uint16_t)styles_add(sheet);
        attachment.file = attachment.sheet ? (uint16_t)add_file(editor, path, attachment.sheet) : 0;
        if (!attachment.file) return no_memory;
    }
    if (!cursor) edit_set_attachment(editor, &attachment);
    else if (edit_attach(editor, *cursor, &attachment) < 0) return no_memory;
    return NULL;
}

/* Looks for the sheet a document names, in the same places and order as the C++ version. */
static int find_sheet(const char *name, const char *folder, char *path) {
    const char *without_drive = name[0] && name[1] == ':' ? name + 2 : name, *last = name + folder_length(name);
#if defined(__WATCOMC__) || defined(_WIN32)
    if (is_full(name)) { if (access(name, F_OK) == 0) { strcpy(path, name); return 1; } }
#else
    if (is_divider(*name)) { if (find_file("/", name, path)) return 1; }
#endif
    else if (!is_full(name) && find_file(folder, without_drive, path)) return 1;
    if (find_file(folder, last, path)) return 1;
    /* The Normal sheet has a place of its own; one that happens to be in the present folder is not it. */
    if (is_full(name) || (is_normal_sheet_name(name) && style_normal_path(path, PATH_ROOM))) return 0;
    return find_file("", without_drive, path);
}

const char *styles_load(Editor *editor, const char *document_path) {
    char name[NAME_ROOM], *folder, *path;
    const char *problem = NULL, *result = NULL;
    StyleSheet *sheet = NULL;
    strcpy(name, editor->document.style_sheet);
    if (!*name) return NULL;
    folder = memory_resize(NULL, PATH_ROOM);
    path = memory_resize(NULL, PATH_ROOM);
    if (!folder || !path || !document_folder(document_path, folder)) result = no_memory;
    else if (find_sheet(name, folder, path)) sheet = style_sheet_read(path, &problem);
    else if (!is_normal_sheet_name(name)) result = say("Missing style sheet: ", name, "");
    else if (style_normal_path(path, PATH_ROOM)) sheet = read_normal(path, &problem);
    if (problem) {
        result = say("Cannot read style sheet ", name, ": ");
        strncat(message, problem, sizeof message - 1 - strlen(message));
    } else if (sheet && sheet->cannot_save) {
        result = say("Style sheet ", name, ": ");
        strncat(message, sheet->cannot_save, sizeof message - 1 - strlen(message));
        if (strchr(message, '\n')) *strchr(message, '\n') = 0;
        style_sheet_release(sheet);
    } else if (sheet) result = attach(editor, NULL, name, sheet, path);
    memory_free(folder);
    memory_free(path);
    return result;
}

/* Attaches the Normal sheet: the user's own, or the built-in one. */
const char *styles_attach_normal(Editor *editor, uint32_t cursor) {
    const char *problem = NULL;
    char *path = memory_resize(NULL, PATH_ROOM);
    StyleSheet *sheet;
    if (!path) return no_memory;
    sheet = read_normal(path, &problem);
    if (sheet && sheet->cannot_save) {
        style_sheet_release(sheet);
        problem = "This style sheet contains unsupported properties.";
    } else if (sheet) problem = attach(editor, &cursor, "NORMAL.STY", sheet, path);
    memory_free(path);
    return problem;
}

/* The name a document stores for a sheet file. The user's own Normal sheet is known by its name alone. */
static const char *stored_name(const char *document_path, const char *path, char *name) {
    char *other = memory_resize(NULL, PATH_ROOM);
    const char *problem = NULL;
    if (!other) return no_memory;
    if (style_normal_path(other, PATH_ROOM) && !strcmp(other, path)) strcpy(name, "NORMAL.STY");
    else if (!document_folder(document_path, other)) problem = no_memory;
    else if (!name_from_folder(path, other, name)) problem = "The sheet name must fit in 65 bytes; choose a closer folder.";
    memory_free(other);
    return problem;
}

/* Reads a sheet and attaches it under the name that the document is to store. */
const char *styles_attach_file(Editor *editor, uint32_t cursor, const char *document_path, const char *path) {
    char name[NAME_ROOM];
    StyleSheet *sheet;
    const char *problem = stored_name(document_path, path, name);
    if (problem) return problem;
    sheet = style_sheet_read(path, &problem);
    if (!sheet) return problem;
    if (sheet->cannot_save) {
        style_sheet_release(sheet);
        return "This style sheet contains unsupported properties.";
    }
    return attach(editor, &cursor, name, sheet, path);
}

const char *styles_create_file(const char *path) {
    const char *problem = NULL;
    StyleSheet *sheet = style_sheet_empty(&problem);
    if (!sheet) return problem;
    if (style_sheet_write(sheet, path, &problem)) problem = NULL;
    style_sheet_release(sheet);
    return problem;
}

const char *styles_detach(Editor *editor, uint32_t cursor) {
    return *editor->document.style_sheet ? attach(editor, &cursor, "", NULL, NULL) : NULL;
}

void styles_drop_unused(Editor *editor, uint32_t *cursor) {
    if (!style_file_unsaved(editor, 0) && edit_last_attached(editor) && edit_undo(editor, cursor) == EDIT_DONE) editor->redo = NO_CHANGE;
}

/* ---- Styles ---- */

/* Copies a format's bytes into a room for 255. */
static size_t copy_format(int table, unsigned format, uint8_t *bytes) {
    size_t length;
    const uint8_t *stored = format_bytes(table, format, &length);
    memcpy(bytes, stored, length);
    return length;
}

const char *style_set_remark(const StyleSheet *sheet, Style *style, const char *text) {
    const size_t length = strlen(text);
    uint8_t remark[STYLE_REMARK];
    size_t place = 0, size;
    int count = 0;
    while (place < length) {
        const int byte = byte_from_letter(letter_at(text, length, place, &size), sheet->code_page == 850 ? 850 : 437);
        if (byte < 0) return "This code page has no such letter.";
        if (count == STYLE_REMARK) return "A remark can have at most 28 letters.";
        remark[count++] = (uint8_t)byte;
        place += size;
    }
    while (count && remark[count - 1] == ' ') --count;
    memset(style->remark, 0, sizeof style->remark);
    memcpy(style->remark, remark, (size_t)count);
    style->remark_length = (uint8_t)count;
    return NULL;
}

const char *style_at_cursor(const Editor *editor, uint32_t place, int code, Style *style) {
    const unsigned sheet = editor->document.shown_sheet;
    uint8_t bytes[255];
    TextReader reader;
    unsigned paragraph;
    size_t length;
    int number;
    if (!style_plain(code, style)) return no_memory;
    if (style_kind(code) == STYLE_OF_SECTIONS) {
        uint8_t section[SECTION_SIZE];
        edit_section_at(editor, place, section);
        if (section[0] & NAMES_STYLE) return "The cursor's section style cannot be resolved.";
        section[0] = (uint8_t)(code * 2);
        number = format_number(SECTION_FORMATS, section, section_shorten(section));
        if (number < 0) return no_memory;
        style->layout = (uint16_t)number;
        return NULL;
    }
    reader_begin(&reader, &editor->document, place);
    paragraph = format_of_paragraph(&reader, place);
    length = copy_format(LETTER_FORMATS, shown_letters(sheet, edit_cursor_format(editor, place), paragraph), bytes);
    if (length == 1 && (bytes[0] & NAMES_STYLE)) return "The cursor's character style cannot be resolved.";
    if (length > SPECIAL_BYTE) bytes[SPECIAL_BYTE] &= (uint8_t)~SPECIAL_BIT;
    if (!length) length = 1;
    bytes[0] = 0; /* A style says everything itself. */
    number = format_number(LETTER_FORMATS, bytes, length);
    if (number < 0) return no_memory;
    style->letters = (uint16_t)number;
    if (style_kind(code) == STYLE_OF_LETTERS) return NULL;
    length = copy_format(PARAGRAPH_FORMATS, shown_paragraph(sheet, paragraph), bytes);
    if (length && (bytes[0] & NAMES_STYLE)) return "The cursor's paragraph style cannot be resolved.";
    for (; length < WHOLE_PARAGRAPH; ++length) bytes[length] = (uint8_t)paragraph_usual_byte(length);
    bytes[0] = (uint8_t)(code * 2);
    bytes[2] = (uint8_t)code;
    number = format_number(PARAGRAPH_FORMATS, bytes, length);
    if (number < 0) return no_memory;
    style->layout = (uint16_t)number;
    return NULL;
}

int style_next_free(const Editor *editor, int kind) {
    const StyleSheet *sheet = styles_sheet(editor->document.shown_sheet);
    const int last = kind == STYLE_OF_LETTERS ? 29 : kind == STYLE_OF_PARAGRAPHS ? 104 : 127;
    int code = kind == STYLE_OF_LETTERS ? 1 : kind == STYLE_OF_PARAGRAPHS ? 31 : 106;
    char name[STYLE_NAME_ROOM];
    for (; code <= last; ++code) {
        style_name(code, name);
        if (*name && !style_find(sheet, code)) return code;
    }
    return -1;
}

/* Puts a changed version of the attached sheet in its place, as an undo step. A format chosen for the next letter stays. */
static const char *change_sheet(Editor *editor, uint32_t cursor, const Style *style, int code) {
    const int typing_format = editor->typing_format;
    const char *problem = NULL;
    Attachment attachment = edit_attachment(editor);
    StyleSheet *sheet = style_sheet_change(styles_sheet(attachment.sheet), style, code, &problem);
    if (!sheet) return problem;
    attachment.sheet = (uint16_t)styles_add(sheet);
    if (!attachment.sheet || edit_attach(editor, cursor, &attachment) < 0) return no_memory;
    editor->typing_format = typing_format;
    return NULL;
}

const char *style_put(Editor *editor, uint32_t cursor, const Style *style) {
    const StyleSheet *sheet = styles_sheet(editor->document.shown_sheet);
    const Style *existing = style_find(sheet, style->code);
    const char *problem;
    char name[STYLE_NAME_ROOM];
    const char *letter;
    if (!sheet || !editor->style_file) return no_sheet;
    style_name(style->code, name);
    if (style->code >= STYLE_CODES || (!existing && !*name)) return "Choose a known Word style name.";
    for (letter = style->key; *letter; ++letter) if (*letter < 33 || *letter > 126) return "Use printable keys without spaces.";
    if ((!existing || !style_same_key(existing->key, style->key)) && (problem = style_key_problem(sheet, style)) != NULL) return problem;
    if (existing && style_same(existing, style)) return NULL;
    return change_sheet(editor, cursor, style, style->code);
}

/* 1 if a format names a style, or came from it. */
static int identifies(int table, unsigned format, int code) {
    size_t length;
    const uint8_t *bytes = format_bytes(table, format, &length);
    if (!length) return table == PARAGRAPH_FORMATS && code == NORMAL_STYLE;
    return bytes[0] >> 1 == code;
}

/* The same, but only if it does nothing but name it. */
static int names(int table, unsigned format, int code) {
    size_t length;
    const uint8_t *bytes = format_bytes(table, format, &length);
    return length && (bytes[0] & NAMES_STYLE) && bytes[0] >> 1 == code;
}

/* 1 if another style is built on this one. */
static int used_by_style(const StyleSheet *sheet, int code) {
    const int kind = style_kind(code);
    int number;
    for (number = 0; number < sheet->count; ++number) {
        const Style *other = &sheet->styles[number];
        if (other->code == code) continue;
        if (kind == STYLE_OF_LETTERS && names(LETTER_FORMATS, other->letters, code)) return 1;
        if (kind != STYLE_OF_LETTERS && style_kind(other->code) == kind &&
            names(kind == STYLE_OF_PARAGRAPHS ? PARAGRAPH_FORMATS : SECTION_FORMATS, other->layout, code)) return 1;
    }
    return 0;
}

/* 1 if a section of the document has this style. */
static int used_by_section(const Document *document, int code) {
    size_t link;
    if (document->final_section && identifies(SECTION_FORMATS, document->final_section - 1u, code)) return 1;
    for (link = 0; link < document->link_count; ++link)
        if (document->links[link].kind == SECTION_END && identifies(SECTION_FORMATS, document->links[link].value, code)) return 1;
    return 0;
}

int style_in_use(const Editor *editor, int code) {
    const Document *document = &editor->document;
    const StyleSheet *sheet = styles_sheet(document->shown_sheet);
    const int is_letters = style_kind(code) == STYLE_OF_LETTERS, table = is_letters ? LETTER_FORMATS : PARAGRAPH_FORMATS;
    TextReader reader;
    uint32_t place, until;
    if (!style_find(sheet, code)) return 0;
    if (is_letters && editor->typing_format >= 0 && identifies(LETTER_FORMATS, (unsigned)editor->typing_format, code)) return 1;
    if (used_by_style(sheet, code)) return 1;
    if (style_kind(code) == STYLE_OF_SECTIONS) return used_by_section(document, code);
    if (identifies(table, is_letters ? document->last_mark_format : document->last_paragraph_format, code)) return 1;
    if (document->final_section && identifies(table, is_letters ? document->closing_mark_format : document->closing_paragraph_format, code)) return 1;
    reader_begin(&reader, document, 0);
    for (place = 0; place < document->length; place = until) {
        unsigned format;
        if (is_letters) format = letter_format_at(&reader, place, &until);
        else {
            format = format_of_paragraph(&reader, place);
            until = paragraph_next(&reader, place);
        }
        if (identifies(table, format, code)) return 1;
    }
    return 0;
}

const char *style_delete(Editor *editor, uint32_t cursor, int code) {
    if (!style_find(styles_sheet(editor->document.shown_sheet), code)) return "Choose a style to delete.";
    if (style_in_use(editor, code)) return "This style is in use. Give that text another style before deleting it.";
    return change_sheet(editor, cursor, NULL, code);
}

/* ---- Saving ---- */

/* The file of a number, 0 being the attached one, or NULL. */
static StyleFile *file_of(const Editor *editor, unsigned file) {
    if (!file) file = editor->style_file;
    return file && file <= editor->style_file_count ? &editor->style_files[file - 1] : NULL;
}

int style_file_unsaved(const Editor *editor, unsigned after) {
    for (; after < editor->style_file_count; ++after) {
        const StyleFile *file = &editor->style_files[after];
        if (file->working != file->saved && file->working != file->declined) return (int)after + 1;
    }
    return 0;
}

const char *style_file_path(const Editor *editor, unsigned file) {
    const StyleFile *found = file_of(editor, file);
    return found ? found->path : "";
}

void style_file_decline(Editor *editor, unsigned file) {
    StyleFile *found = file_of(editor, file);
    if (found) found->declined = found->working;
}

void style_files_reconsider(Editor *editor) {
    size_t number;
    for (number = 0; number < editor->style_file_count; ++number) editor->style_files[number].declined = 0;
}

const char *style_file_save(Editor *editor, unsigned file) {
    StyleFile *found = file_of(editor, file);
    const char *problem = NULL;
    if (!found || !found->working) return "Attach a sheet before saving styles.";
    if (!style_sheet_write(styles_sheet(found->working), found->path, &problem)) return problem;
    found->saved = found->working;
    found->declined = 0;
    return NULL;
}

const char *style_file_save_as(Editor *editor, uint32_t cursor, unsigned file, const char *document_path, const char *path) {
    StyleFile *found = file_of(editor, file);
    const unsigned number = file ? file : editor->style_file;
    char name[NAME_ROOM];
    const char *problem = NULL;
    Attachment attachment;
    unsigned saved;
    if (!found || !found->working) return "Attach a sheet before saving styles.";
    if (!strcmp(found->path, path)) return style_file_save(editor, file);
    if (number == editor->style_file && (problem = stored_name(document_path, path, name)) != NULL) return problem;
    if (!style_sheet_write(styles_sheet(found->working), path, &problem)) return problem;
    if (number != editor->style_file) { /* Kept only for undo; the document uses another sheet by now. */
        found->declined = found->working;
        return NULL;
    }
    memset(&attachment, 0, sizeof attachment);
    strcpy(attachment.name, name);
    attachment.sheet = found->working;
    saved = add_file(editor, path, found->working); /* `found` may have moved. */
    if (!saved) return no_memory;
    attachment.file = (uint16_t)saved;
    if (edit_attach(editor, cursor, &attachment) < 0) return no_memory;
    found = file_of(editor, number);
    found->working = found->saved;
    found->declined = 0;
    return NULL;
}

/* What styles_document_moved() needs for each name. */
typedef struct { const Editor *editor; const char *folder; } Move;

/* Counts one attachment's name from the new folder. It stays as it is if it is a full path or would get too long. */
static void move_name(void *context, Attachment *attachment) {
    const Move *move = context;
    char name[NAME_ROOM], *normal;
    int is_normal;
    if (!attachment->file || is_full(attachment->name)) return;
    normal = memory_resize(NULL, PATH_ROOM);
    if (!normal) return;
    is_normal = style_normal_path(normal, PATH_ROOM) && !strcmp(normal, style_file_path(move->editor, attachment->file));
    memory_free(normal);
    if (is_normal || !name_from_folder(style_file_path(move->editor, attachment->file), move->folder, name)) return;
    memset(attachment->name, 0, sizeof attachment->name);
    strcpy(attachment->name, name);
}

void styles_document_moved(Editor *editor, const char *old_path, const char *new_path) {
    char *old_folder = memory_resize(NULL, PATH_ROOM), *folder = memory_resize(NULL, PATH_ROOM);
    Move move;
    if (old_folder && folder && document_folder(old_path, old_folder) && document_folder(new_path, folder) && strcmp(old_folder, folder)) {
        Attachment present = edit_attachment(editor);
        move.editor = editor;
        move.folder = folder;
        move_name(&move, &present);
        memcpy(editor->document.style_sheet, present.name, sizeof editor->document.style_sheet);
        edit_visit_attachments(editor, move_name, &move);
    }
    memory_free(old_folder);
    memory_free(folder);
}
