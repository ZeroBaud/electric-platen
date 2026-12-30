/* Open and Save As, converted from the C++ two-column file browser. */
#include "file_box.h"
#include "folder.h"
#include "memory.h"
#include "utf8.h"
#include "codepage.h"
#include "properties.h"

#include <errno.h>
#include <string.h>

/* Whether names are in the code page of DOS, or in UTF-8; and whether paths have drives and backslashes. */
#ifdef __WATCOMC__
#define CP437_NAMES 1
#else
#define CP437_NAMES 0
#endif
#if defined(__WATCOMC__) || defined(_WIN32)
#define DRIVE_PATHS 1
#else
#define DRIVE_PATHS 0
#endif

enum { NAME_FOCUS, FOLDER_FOCUS, FILE_FOCUS, TYPE_FOCUS, ACCEPT_FOCUS, CANCEL_FOCUS, FOCUS_COUNT };
/* Numbers of the parts that can be clicked; a list's entries count from LIST_CONTROL, folders even and files odd. */
enum { NAME_CONTROL, TYPE_CONTROL = 10, LIST_CONTROL = 200 };
enum { ENTRY_UP, ENTRY_FOLDER, ENTRY_SEPARATOR, ENTRY_PLACE, ENTRY_FILE };
enum { FILTER_DOCUMENTS, FILTER_WORD, FILTER_TEXT, FILTER_ALL, FILTER_STYLES, FILTER_PICTURES, FILTER_PDF };
/* The growth allowance also fits below a 64 KB allocation on hosts with wider size_t. */
enum { LIST_BYTES = 58000 };

typedef struct {
    uint32_t bytes;
    uint16_t name, destination, order, year;
    uint8_t month, day, kind;
} FileRecord;

typedef struct {
    char *names;
    FileRecord *records;
    size_t name_room, record_room, used;
    int count, folders, limited;
} FileList;

/* What differs between the boxes. Only Save As has a file type of the document; the others just filter the list. */
typedef struct {
    const char *title, *accept, *types[5], *ending; /* `ending` is added to a name without one, or NULL. */
    uint8_t filters[4], type_count, saving;
    const char *hint;
} BoxKind;
#define ACCEPT_HINT(word) "Tab  Next    Enter  " word "    Esc  Cancel    Type a letter to jump"
static const BoxKind box_kinds[] = {
    {"Open", "Open", {"Documents", "Word", "Text", "All files", NULL}, NULL,
     {FILTER_DOCUMENTS, FILTER_WORD, FILTER_TEXT, FILTER_ALL}, 4, 0, ACCEPT_HINT("Open")},
    {"Save As", "Save", {"Word", "Text", NULL, NULL, NULL}, NULL, {FILTER_WORD, FILTER_TEXT, 0, 0}, 2, 1, ACCEPT_HINT("Save")},
    {"Attach Style Sheet", "Attach", {"Style sheets", "All files", NULL, NULL, NULL}, ".STY",
     {FILTER_STYLES, FILTER_ALL, 0, 0}, 2, 0, ACCEPT_HINT("Attach")},
    {"Save Styles As", "Save", {"Style sheets", "All files", NULL, NULL, NULL}, ".STY",
     {FILTER_STYLES, FILTER_ALL, 0, 0}, 2, 0, ACCEPT_HINT("Save")},
    {"Insert File", "Insert", {"Documents", "Word", "Text", "All files", NULL}, NULL,
     {FILTER_DOCUMENTS, FILTER_WORD, FILTER_TEXT, FILTER_ALL}, 4, 0, ACCEPT_HINT("Insert")},
    {"Insert Picture", "Insert", {"Pictures", "All files", NULL, NULL, NULL}, NULL,
     {FILTER_PICTURES, FILTER_ALL, 0, 0}, 2, 0, ACCEPT_HINT("Insert")},
    {"Save as PDF", "Save", {"PDF files", "All files", NULL, NULL, NULL}, ".PDF",
     {FILTER_PDF, FILTER_ALL, 0, 0}, 2, 0, ACCEPT_HINT("Save")},
    {"Print to a File", "Print", {"All files", NULL, NULL, NULL, NULL}, ".PRN",
     {FILTER_ALL, 0, 0, 0}, 1, 0, ACCEPT_HINT("Print")},
};

typedef struct {
    FileList list;
    int grab[2], double_pick; /* For the mouse. */
    int name_first;           /* How many letters of the name are out of sight at the left. */
    char folder[PATH_ROOM];   /* The folder that is shown, */
    char name[PATH_ROOM];     /* what stands in the field for the name, */
    char initial[PATH_ROOM];  /* and the whole path that the box began with. */
    char destination[PATH_ROOM], child[PATH_ROOM]; /* Where to go next, and the name to mark there. */
    char work[PATH_ROOM], error_text[PATH_ROOM];
    const char *error;        /* Shown in the box; NULL if all is well. */
    const BoxKind *kind;      /* What sort of file is asked for. */
    int saving;               /* 1 for Save As, 0 for Open. */
    int type;                 /* The chosen file type. */
    int focus;                /* The field, list or button that the keys go to. */
    int selected[2], first[2]; /* In the list of folders and that of files: the marked row, and the first one in sight. */
    int list_height, width, top, left;
    int drawn_first[2], drawn_selected[2], drawn_focus, drawn_type; /* What the screen shows. */
    const char *drawn_error;
    int must_draw;            /* 1 if the whole box must be drawn. */
    int year, month, day;     /* Today. */
    size_t cursor;            /* In bytes of the name. */
} FileBox;

static char last_folder[PATH_ROOM];
static uint8_t chosen_filter[sizeof box_kinds / sizeof box_kinds[0]]; /* Remembered while the program runs. */

/* Release both growing blocks, including partially filled drafts. */
static void list_free(FileList *list) {
    memory_free(list->names);
    memory_free(list->records);
    memset(list, 0, sizeof *list);
}

/* Compare ASCII endings without changing UTF-8 or code page bytes. */
static int folded_compare(const char *first, const char *second) {
    while (*first && small_letter((unsigned char)*first) == small_letter((unsigned char)*second)) { ++first; ++second; }
    return (int)small_letter((unsigned char)*first) - (int)small_letter((unsigned char)*second);
}

/* Return the final component's extension, treating a leading dot as part of its name. */
static const char *name_ending(const char *name) {
    const char *ending = NULL, *start = name;
    for (; *name; ++name) {
        if (*name == '/' || (DRIVE_PATHS && *name == '\\')) { start = name + 1; ending = NULL; }
        else if (*name == '.' && name != start) ending = name;
    }
    return ending ? ending : name;
}

/* Filters affect discovered files only; typed names always remain available. */
static int matches_filter(const char *name, int type) {
    const char *ending = name_ending(name);
    if (type == FILTER_PICTURES) {
        static const char *const endings[] = {".scr", ".pcx", ".tif", ".tiff", ".pic", ".plt", ".hgl", ".eps", ".ps", NULL};
        int index;
        for (index = 0; endings[index]; ++index) if (!folded_compare(ending, endings[index])) return 1;
        return 0;
    }
    if (type == FILTER_PDF) return !folded_compare(ending, ".pdf");
    if (type == FILTER_STYLES) return !folded_compare(ending, ".sty");
    return type == FILTER_ALL || (type != FILTER_TEXT && !folded_compare(ending, ".doc")) ||
           (type != FILTER_WORD && !folded_compare(ending, ".txt"));
}

/* Append names and a compact record while bounding both allocations for real-mode DOS. */
static int list_append(FileList *list, const char *name, const char *destination, int kind, const FolderEntry *entry) {
    size_t length = strlen(name) + 1, target_length = destination ? strlen(destination) + 1 : 0;
    FileRecord *record;
    if (length > LIST_BYTES - list->used || target_length > LIST_BYTES - list->used - length ||
        (unsigned)list->count >= LIST_BYTES / sizeof *record ||
        !memory_grow((void **)&list->names, &list->name_room, list->used + length + target_length, 1) ||
        !memory_grow((void **)&list->records, &list->record_room, (size_t)list->count + 1, sizeof *record)) {
        list->limited = 1;
        return 0;
    }
    record = &list->records[list->count];
    memset(record, 0, sizeof *record);
    record->kind = (uint8_t)kind;
    record->order = (uint16_t)list->count++;
    record->name = (uint16_t)list->used;
    memcpy(list->names + list->used, name, length);
    list->used += length;
    if (destination) {
        record->destination = (uint16_t)list->used;
        memcpy(list->names + list->used, destination, target_length);
        list->used += target_length;
    }
    if (entry) {
        record->bytes = entry->size;
        record->year = (uint16_t)entry->year;
        record->month = (uint8_t)entry->month;
        record->day = (uint8_t)entry->day;
    }
    return 1;
}

/* What reading a folder needs: the list to fill, and which files belong in it. */
typedef struct { FileList *list; int filter; } ReadContext;

/* Keep folders and matching files in the same pair of growing blocks. */
static int take_entry(void *context, const FolderEntry *entry) {
    ReadContext *read = context;
    if (!entry->is_folder && !matches_filter(entry->name, read->filter)) return 1;
    return list_append(read->list, entry->name, NULL, entry->is_folder ? ENTRY_FOLDER : ENTRY_FILE, entry);
}

/* Store jump targets as data without examining their destinations. */
static int take_place(void *context, const char *label, const char *path) {
    return list_append(context, label, path, ENTRY_PLACE, NULL);
}

/* Keep folders first, places in discovery order, and files last. */
static int record_compare(const FileList *list, const FileRecord *first, const FileRecord *second) {
    const char *a = list->names + first->name, *b = list->names + second->name;
    int comparison;
    if (first->kind != second->kind) return (int)first->kind - second->kind;
    if (first->kind != ENTRY_FOLDER && first->kind != ENTRY_FILE) return (int)first->order - second->order;
    comparison = folded_compare(a, b);
    return comparison ? comparison : strcmp(a, b);
}

/* Shell sort needs one record of stack space and never recurses. */
static void list_sort(FileList *list) {
    int gap, number, place;
    for (gap = list->count / 2; gap; gap /= 2) {
        for (number = gap; number < list->count; ++number) {
            FileRecord record = list->records[number];
            for (place = number; place >= gap && record_compare(list, &list->records[place - gap], &record) > 0; place -= gap)
                list->records[place] = list->records[place - gap];
            list->records[place] = record;
        }
    }
    list->folders = 0;
    while (list->folders < list->count && list->records[list->folders].kind != ENTRY_FILE) ++list->folders;
}

/* Read a draft before replacing the old folder, retaining a parent's remembered child. */
static int navigate(FileBox *box, const char *destination, const char *child) {
    FileList draft;
    ReadContext read;
    int number;
    memset(&draft, 0, sizeof draft);
    read.list = &draft;
    read.filter = box->kind->filters[box->type];
    if (!folder_join(box->folder, destination, box->work, PATH_ROOM)) {
        box->error = "Path is too long or there is not enough memory.";
        return 0;
    }
    /* Reserve places before directory entries so even a partial listing can navigate away. */
    if (!folder_is_top(box->work)) list_append(&draft, "..", NULL, ENTRY_UP, NULL);
    list_append(&draft, "--- Places ---", NULL, ENTRY_SEPARATOR, NULL);
    if (box->list.count) {
        for (number = 0; number < box->list.count; ++number) {
            const FileRecord *record = &box->list.records[number];
            if (record->kind == ENTRY_PLACE && !list_append(&draft, box->list.names + record->name,
                box->list.names + record->destination, ENTRY_PLACE, NULL)) break;
        }
    } else {
        errno = 0;
        folder_places(take_place, &draft);
        if (errno == ENOMEM) draft.limited = 1;
    }
    if (!folder_read(box->work, take_entry, &read)) {
        int problem = errno;
        list_free(&draft);
        strcpy(box->error_text, "Cannot read folder: ");
        strncat(box->error_text, strerror(problem), PATH_ROOM - strlen(box->error_text) - 1);
        box->error = box->error_text;
        box->must_draw = 1; /* The same text may stand for another error. */
        return 0;
    }
    list_sort(&draft);
    box->selected[0] = box->selected[1] = box->first[0] = box->first[1] = 0;
    for (number = 0; number < draft.folders; ++number)
        if (child && !strcmp(draft.names + draft.records[number].name, child)) box->selected[0] = number;
    if (draft.folders && draft.records[box->selected[0]].kind == ENTRY_SEPARATOR) {
        if (box->selected[0] + 1 < draft.folders) ++box->selected[0];
    }
    box->first[0] = box->selected[0];
    list_free(&box->list);
    box->list = draft;
    box->must_draw = 1;
    strcpy(box->folder, box->work);
    strcpy(last_folder, box->folder);
    box->error = draft.limited ? "Not enough memory: showing only the entries that fit." : "";
    return 1;
}

/* Decode a filename in its host's encoding, keeping code page bytes out of UTF-8 helpers. */
static uint32_t name_letter(const char *name, size_t place, size_t *size) {
    if (CP437_NAMES) { *size = 1; return letter_from_byte((uint8_t)name[place], 437); }
    return letter_at(name, strlen(name), place, size);
}

/* Count displayed letters of a native filename. */
static int name_columns(const char *name) {
    size_t place = 0, size;
    int count = 0;
    while (name[place]) { name_letter(name, place, &size); place += size; ++count; }
    return count;
}

/* Shorten a native filename by letters with the reference's platform-specific ellipsis. */
static void name_draw(int row, int column, const char *name, int room, int tail, Colors colors) {
    int count = name_columns(name), mark = CP437_NAMES ? 3 : 1, skip = 0, number = 0, kept = room;
    size_t place = 0, size;
    if (room <= 0) return;
    if (count > room) {
        if (room < mark) { screen_fill(row, column, room, '.', colors); return; }
        kept -= mark;
        if (tail) {
            if (CP437_NAMES) screen_write(row, column, "...", 3, colors);
            else screen_letter(row, column, 0x2026, colors);
            column += mark;
            skip = count - kept;
        }
    }
    while (name[place] && number < skip + kept) {
        uint32_t letter = name_letter(name, place, &size);
        if (number++ >= skip) screen_letter(row, column++, letter, colors);
        place += size;
    }
    if (count > room && !tail) {
        if (CP437_NAMES) screen_write(row, column, "...", 3, colors);
        else screen_letter(row, column, 0x2026, colors);
    }
}

/* Append an unsigned decimal number without using formatted I/O. */
static char *decimal_text(char *text, uint32_t value) {
    char digits[10];
    int count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) *text++ = digits[--count];
    *text = 0;
    return text;
}

/* Draw binary size units rounded upward, as in appearance.hpp. */
static void size_draw(int row, int right, uint32_t bytes, Colors colors) {
    char text[16], *end;
    uint32_t unit = bytes < 1024UL ? 1 : bytes < 1048576UL ? 1024UL : 1048576UL;
    end = decimal_text(text, bytes / unit + (bytes % unit != 0));
    *end++ = ' ';
    *end++ = unit == 1 ? 'B' : unit == 1024 ? 'K' : 'M';
    *end = 0;
    screen_write(row, right - (int)strlen(text), text, strlen(text), colors);
}

/* Find a month's length without a time library or floating point. */
static int month_days(int year, int month) {
    static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return days[month - 1] + (month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0));
}

/* Use local civil dates for Today, Yesterday, and compact month labels. */
static void date_draw(const FileBox *box, const FileRecord *record, int row, int column, Colors colors) {
    static const char *const months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    int year = box->year, month = box->month, day = box->day;
    char text[20], *end;
    const char *label = text;
    if (!record->month || record->month > 12) return;
    if (record->year == year && record->month == month && record->day == day) label = "Today";
    else {
        if (--day == 0 && month) {
            if (--month == 0) { month = 12; --year; }
            day = month_days(year, month);
        }
        if (record->year == year && record->month == month && record->day == day) label = "Yesterday";
        else {
            strcpy(text, months[record->month - 1]); text[3] = ' ';
            end = decimal_text(text + 4, record->day);
            if (record->year != box->year) { *end++ = ' '; decimal_text(end, record->year); }
        }
    }
    screen_write(row, column, label, strlen(label), colors);
}

/* Where a list's column begins, and how wide it is. */
static int column_left(const FileBox *box, int side) { return box->left + (side ? (box->width - 6) * 3 / 8 + 4 : 2); }
static int column_width(const FileBox *box, int side) { return side ? box->width - (box->width - 6) * 3 / 8 - 6 : (box->width - 6) * 3 / 8; }
/* How many entries a list has. */
static int entry_count(const FileBox *box, int side) { return side ? box->list.count - box->list.folders : box->list.folders; }

/* Draw one entry of a list if it is in sight. `is_drawn` is 1 if something stands there that must go. */
static void entry_draw(const FileBox *box, int side, int number, int is_drawn) {
    const int left = column_left(box, side), width = column_width(box, side), row = box->top + 7 + number - box->first[side];
    const int is_chosen = number == box->selected[side], has_focus = box->focus == (side ? FILE_FOCUS : FOLDER_FOCUS);
    const FileRecord *record = &box->list.records[(side ? box->list.folders : 0) + number];
    const char *name = box->list.names + record->name;
    Colors colors = color_for(is_chosen && has_focus ? COLOR_BOX_CHOSEN : COLOR_FIELD), details;
    if (number < box->first[side] || number >= box->first[side] + box->list_height || number >= entry_count(box, side)) return;
    if (is_drawn || (is_chosen && has_focus)) screen_fill(row, left + 1, width - (entry_count(box, side) > box->list_height ? 3 : 2), ' ', colors);
    if (is_chosen && !has_focus) colors |= LOOK_UNDERLINE << LOOK_SHIFT;
    details = is_chosen ? colors : color_for(COLOR_FIELD_SOFT);
    if (side) {
        name_draw(row, left + 2, name, width - 26, 0, colors);
        size_draw(row, left + width - 19, record->bytes, details);
        date_draw(box, record, row, left + width - 17, details);
    } else if (record->kind == ENTRY_SEPARATOR) {
        screen_fill(row, left + 2, width - 5 < 17 ? width - 5 : 17, 0x2500, colors);
    } else {
        const uint32_t mark = record->kind == ENTRY_UP ? 0x2191 : !strcmp(name, "Home") ? 0x2302 :
                              record->kind == ENTRY_PLACE ? 0x25CA : (CP437_NAMES ? 0x25A0 : 0x25AA);
        const Colors tint = is_chosen ? colors : color_for(record->kind == ENTRY_UP || record->kind == ENTRY_PLACE ? COLOR_FIELD_ACCENT : COLOR_FIELD_ICON);
        screen_letter(row, left + 2, mark, tint);
        screen_letter(row, left + 3, ' ', colors);
        name_draw(row, left + 4, record->kind == ENTRY_UP ? "Up one level" : name, width - 7, 0, colors); /* The mark and a space take room too. */
    }
}

/* Draw a list with its frame and scroll bar. */
static void list_draw(const FileBox *box, int side) {
    const int left = column_left(box, side), width = column_width(box, side), count = entry_count(box, side);
    int row;
    well_draw(box->top + 7, left + 1, box->list_height, width - 2, count, box->first[side]);
    for (row = 0; row < box->list_height; ++row) entry_draw(box, side, box->first[side] + row, 0);
    if (!count) screen_write(box->top + 7, left + 2, "(no matching files)", (size_t)(width - 4 < 19 ? width - 4 : 19), color_for(COLOR_FIELD));
}

/* Find the previous native letter boundary. */
static size_t previous_letter(const char *name, size_t cursor) {
    if (!cursor) return 0;
    --cursor;
    if (!CP437_NAMES) while (cursor && ((unsigned char)name[cursor] & 0xC0) == 0x80) --cursor;
    return cursor;
}

/* Paint the breadcrumb with the same separators and tail clipping as the reference. */
static void path_draw(FileBox *box) {
    const char *path = box->folder;
    char *steps = memory_resize(NULL, PATH_ROOM * 5U);
    size_t used = 0, place = 0;
    Colors colors = (Colors)(color_for(COLOR_BOX_ACCENT) | LOOK_BOLD << LOOK_SHIFT);
    if (!steps) { name_draw(box->top + 3, box->left + 14, path, box->width - 17, 1, colors); return; }
    while (path[place]) {
        size_t start = place, length;
        if (path[place] == '/' || (DRIVE_PATHS && path[place] == '\\')) ++place;
        else while (path[place] && path[place] != '/' && (!DRIVE_PATHS || path[place] != '\\')) ++place;
        length = place - start;
        if (used) {
            steps[used++] = ' ';
            if (CP437_NAMES) steps[used++] = '>';
            else used += put_letter(steps + used, 0x25B8);
            steps[used++] = ' ';
        }
        memcpy(steps + used, path + start, length); used += length;
        /* Separators delimit components but only the root is itself a component. */
        if (path[place] == '/' || (DRIVE_PATHS && path[place] == '\\')) ++place;
    }
    steps[used] = 0;
    name_draw(box->top + 3, box->left + 14, steps, box->width - 17, 1, colors);
    memory_free(steps);
}

/* Paint the horizontally scrolling name and return the cursor's visible column. */
static int name_area_draw(FileBox *box) {
    int column, cursor_column = 0, field_width = box->width - 19;
    size_t first = 0, size, place;
    box->name_first = 0;
    screen_fill(box->top + 2, box->left + 14, box->width - 17, ' ', color_for(COLOR_FIELD));
    for (place = 0; place < box->cursor; place += size) { name_letter(box->name, place, &size); ++cursor_column; }
    while (cursor_column >= field_width) {
        name_letter(box->name, first, &size);
        first += size;
        --cursor_column;
        ++box->name_first;
    }
    place = first; column = 0;
    while (box->name[place] && column < field_width) {
        uint32_t letter = name_letter(box->name, place, &size);
        screen_letter(box->top + 2, box->left + 15 + column++, letter, color_for(COLOR_FIELD)); place += size;
    }
    return cursor_column;
}

/* Paint the name and put the cursor in it while keys go there. */
static void show_name(FileBox *box) {
    const int column = name_area_draw(box);
    screen_cursor(box->focus == NAME_FOCUS ? box->top + 2 : -1, box->left + 15 + column);
    screen_show();
}

/* Keep format choices in their own row so other kinds can add options later. */
static void type_area_draw(const FileBox *box) {
    const char *const *types = box->kind->types;
    int choice, column = box->left + 12;
    label_draw(box->top + box->list_height + 8, box->left + 3, box->saving ? "Save as" : "Show", COLOR_BOX);
    for (choice = 0; choice < box->kind->type_count; ++choice) {
        Colors colors = color_for(COLOR_BOX);
        if (box->focus == TYPE_FOCUS && choice == box->type) colors |= LOOK_UNDERLINE << LOOK_SHIFT;
        screen_letter(box->top + box->list_height + 8, column, choice == box->type ? (CP437_NAMES ? 0x25CF : 0x25C9) : 0x25CB, colors);
        screen_letter(box->top + box->list_height + 8, column + 1, ' ', colors);
        screen_write(box->top + box->list_height + 8, column + 2, types[choice], strlen(types[choice]), colors);
        control_place(TYPE_CONTROL + choice, box->top + box->list_height + 8, column, (int)strlen(types[choice]) + 2);
        column += (int)strlen(types[choice]) + 5;
    }
}

/* Paint the field, independent columns, format choices, error line, and shared buttons. */
static void box_draw(FileBox *box) {
    const char *buttons[2];
    int rows, columns, height, side;
    buttons[0] = box->kind->accept;
    buttons[1] = "Cancel";
    folder_today(&box->year, &box->month, &box->day);
    screen_size(&rows, &columns);
    box->width = columns >= 110 ? 84 : 72;
    box->list_height = rows - 18;
    if (box->list_height < 3) box->list_height = 3;
    if (box->list_height > 11) box->list_height = 11;
    height = box->list_height + 13;
    box->top = rows > height ? (rows - height) / 2 : 0;
    box->left = (columns - box->width) / 2;
    panel_draw(box->top, box->left, height, box->width, box->kind->title);
    control_place(NAME_CONTROL, box->top + 2, box->left + 15, box->width - 19);
    label_draw(box->top + 2, box->left + 3, "File &name", COLOR_BOX);
    well_draw(box->top + 2, box->left + 14, 1, box->width - 17, 0, 0);
    screen_write(box->top + 3, box->left + 3, "Folder", 6, color_for(COLOR_BOX));
    path_draw(box);
    for (side = 0; side < 2; ++side) {
        label_draw(box->top + 5, column_left(box, side) + 1, side ? "&Files" : "Fol&ders", COLOR_BOX);
        list_draw(box, side);
    }
    screen_write(box->top + 5, box->left + box->width - 26, "Size   Changed", 14, color_for(COLOR_BOX));
    type_area_draw(box);
    screen_fill(box->top + height - 4, box->left + 1, box->width - 2, 0x2500, color_for(COLOR_EDGE_DARK));
    buttons_draw(box->top + height - 3, box->left, box->width, buttons, 2, box->focus - ACCEPT_FOCUS);
    hint_draw(*box->error ? box->error : box->kind->hint);
    show_name(box);
}

/* Remember what a drawing shows, to compare it with what the next one has to show. */
static void note_drawn(FileBox *box) {
    memcpy(box->drawn_first, box->first, sizeof box->first);
    memcpy(box->drawn_selected, box->selected, sizeof box->selected);
    box->drawn_focus = box->focus;
    box->drawn_type = box->type;
    box->drawn_error = box->error;
    box->must_draw = 0;
}

/* Draw what a key changed. In a list that is mostly the name and two entries, and a slow PC takes long to draw the whole box. */
static void changes_draw(FileBox *box) {
    int side;
    if (box->must_draw || box->focus != box->drawn_focus || box->type != box->drawn_type || box->error != box->drawn_error) box_draw(box);
    else {
        for (side = 0; side < 2; ++side) {
            if (box->first[side] != box->drawn_first[side]) list_draw(box, side);
            else if (box->selected[side] != box->drawn_selected[side]) {
                entry_draw(box, side, box->drawn_selected[side], 1);
                entry_draw(box, side, box->selected[side], 1);
            }
        }
        show_name(box);
    }
    note_drawn(box);
}

/* Replace only recognized endings, or add a missing ending on final acceptance. */
static int change_ending(char *name, int text, int add_missing) {
    const char *ending = name_ending(name);
    size_t length = strlen(name);
    if (!folded_compare(ending, ".doc") || !folded_compare(ending, ".txt") || (add_missing && !*ending)) {
        length = (size_t)(ending - name);
        if (length + 5 > PATH_ROOM) return 0;
        strcpy(name + length, text ? ".TXT" : ".DOC");
    }
    return 1;
}

/* Follow recognized Save As endings while leaving other typed endings untouched. */
static void name_type(FileBox *box) {
    int previous = box->type;
    const char *ending = name_ending(box->name);
    if (!box->saving) return;
    if (!folded_compare(ending, ".doc")) box->type = 0;
    else if (!folded_compare(ending, ".txt")) box->type = 1;
    if (previous != box->type) navigate(box, box->folder, NULL);
}

/* Edit at native character boundaries with a bounded byte buffer. */
static void edit_name(FileBox *box, uint32_t key) {
    size_t length = strlen(box->name), size;
    char letter[4];
    if (box->cursor > length) box->cursor = length;
    if (key == 8 || key == 127) {
        if (box->cursor) {
            size_t previous = previous_letter(box->name, box->cursor);
            memmove(box->name + previous, box->name + box->cursor, length - box->cursor + 1);
            box->cursor = previous;
        }
    } else if (key == KEY_LEFT) box->cursor = previous_letter(box->name, box->cursor);
    else if (key == KEY_RIGHT && box->cursor < length) { name_letter(box->name, box->cursor, &size); box->cursor += size; }
    else if (key == KEY_HOME) box->cursor = 0;
    else if (key == KEY_END) box->cursor = length;
    else if (key == KEY_DELETE && box->cursor < length) {
        name_letter(box->name, box->cursor, &size);
        memmove(box->name + box->cursor, box->name + box->cursor + size, length - box->cursor - size + 1);
    } else if (key >= 32 && key < KEY_UP && key != 127) {
        if (CP437_NAMES) {
            int byte = byte_from_letter(key, 437);
            if (byte < 32) return;
            letter[0] = (char)byte; size = 1;
        } else size = put_letter(letter, key);
        if (length + size >= PATH_ROOM) { box->error = "File name is too long."; return; }
        memmove(box->name + box->cursor + size, box->name + box->cursor, length - box->cursor + 1);
        memcpy(box->name + box->cursor, letter, size); box->cursor += size;
    }
    name_type(box);
}

/* Split an already normalized path, preserving the root and remembering its final name. */
static void split_path(char *path, char *name) {
    char *separator = strrchr(path, DRIVE_PATHS ? '\\' : '/');
    if (!separator) { strcpy(name, path); path[0] = 0; return; }
    strcpy(name, separator + 1);
    if (separator == path || (DRIVE_PATHS && separator == path + 2)) separator[1] = 0;
    else *separator = 0;
}

/* Enter a selected folder or accept a file; the caller alone asks about replacing files. */
static int accept_file(FileBox *box, char *path) {
    if (box->focus == FOLDER_FOCUS) {
        const FileRecord *record;
        if (!box->list.folders) return 0;
        record = &box->list.records[box->selected[0]];
        if (record->kind == ENTRY_SEPARATOR) return 0;
        box->child[0] = 0;
        if (record->kind == ENTRY_UP) {
            strcpy(box->destination, box->folder);
            split_path(box->destination, box->child);
        } else if (record->kind == ENTRY_PLACE) strcpy(box->destination, box->list.names + record->destination);
        else if (!folder_join(box->folder, box->list.names + record->name, box->destination, PATH_ROOM)) {
            box->error = "Path is too long or there is not enough memory."; return 0;
        }
        if (navigate(box, box->destination, box->child) && !box->saving) box->name[0] = 0;
        if (box->cursor > strlen(box->name)) box->cursor = strlen(box->name);
        return 0;
    }
    if (box->focus == FILE_FOCUS) {
        const char *name;
        if (box->list.count == box->list.folders) return 0;
        name = box->list.names + box->list.records[box->list.folders + box->selected[1]].name;
        if (strlen(name) >= PATH_ROOM) { box->error = "File name is too long."; return 0; }
        strcpy(box->name, name);
        box->cursor = strlen(box->name);
    }
    if (!*box->name) return 0;
    if (!folder_join(box->folder, box->name, box->destination, PATH_ROOM)) {
        box->error = "Path is too long or there is not enough memory."; return 0;
    }
    if (folder_exists(box->destination)) {
        if (navigate(box, box->destination, NULL)) box->name[0] = 0;
        box->cursor = strlen(box->name);
        return 0;
    }
    if (box->saving && strcmp(box->destination, box->initial) && !*name_ending(box->destination) &&
        !change_ending(box->destination, box->type, 1)) {
        box->error = "Path is too long."; return 0;
    }
    if (box->kind->ending && !*name_ending(box->destination)) {
        if (strlen(box->destination) + strlen(box->kind->ending) >= PATH_ROOM) { box->error = "Path is too long."; return 0; }
        strcat(box->destination, box->kind->ending);
    }
    strcpy(path, box->destination);
    split_path(box->destination, box->child);
    strcpy(last_folder, box->destination);
    return 1;
}

/* Move and jump in either list, skipping the places separator. */
static void list_key(FileBox *box, uint32_t key) {
    int side = box->focus == FILE_FOCUS, offset = side ? box->list.folders : 0;
    int count = side ? box->list.count - offset : box->list.folders;
    int selected = box->selected[side], number, matched = 0;
    int motion = key >= KEY_UP && key < KEY_ALT && key != KEY_RESIZED;
    if (!count) return;
    if (key == KEY_UP) --selected;
    else if (key == KEY_DOWN) ++selected;
    else if (key == KEY_HOME) selected = 0;
    else if (key == KEY_END) selected = count - 1;
    else if (key == KEY_PAGE_UP) selected -= box->list_height;
    else if (key == KEY_PAGE_DOWN) selected += box->list_height;
    else if (key >= 33 && key < 127) {
        for (number = 1; number <= count; ++number) {
            int candidate = (selected + number) % count;
            const char *name = box->list.names + box->list.records[offset + candidate].name;
            if (small_letter((unsigned char)*name) == small_letter(key)) { selected = candidate; matched = 1; break; }
        }
    }
    if (selected < 0) selected = 0;
    if (selected >= count) selected = count - 1;
    if (!side && box->list.records[selected].kind == ENTRY_SEPARATOR) {
        int step = key == KEY_UP || key == KEY_PAGE_UP ? -1 : 1;
        if (selected + step >= 0 && selected + step < count) selected += step;
        else if (selected - step >= 0 && selected - step < count) selected -= step;
    }
    box->selected[side] = selected;
    if (box->first[side] > selected) box->first[side] = selected;
    if (box->first[side] < selected - box->list_height + 1) box->first[side] = selected - box->list_height + 1;
    if (side && (motion || matched)) {
        const char *name = box->list.names + box->list.records[offset + selected].name;
        if (strlen(name) < PATH_ROOM) { strcpy(box->name, name); box->cursor = strlen(box->name); }
        else box->error = "File name is too long.";
    }
}

/* Scrolls a list with the wheel or its bar. Returns 1 if it moved, 2 if the mouse is on the bar, and else 0. */
static int list_mouse(FileBox *box, int side, int left, int width) {
    const int count = side ? box->list.count - box->list.folders : box->list.folders, height = box->list_height;
    const int top = box->top + 7, last = count > height ? count - height : 0, before = box->first[side];
    int length, wanted, first = before;
    const int thumb = well_thumb(height, count, first, &length);
    if (count <= height) return 0; /* Nothing to scroll. */
    if (mouse_wheel() && mouse_inside(top, left + 1, height, width - 2)) first += mouse_wheel();
    else if (length) switch (mouse_bar(&box->grab[side], top, left + width - 2, height, 1, thumb, length, &wanted)) {
    case BAR_BACK: --first; break;
    case BAR_ON: ++first; break;
    case BAR_PAGE_BACK: first -= height; break;
    case BAR_PAGE_ON: first += height; break;
    case BAR_DRAG: first = (int)((long)wanted * last / (height - 2 - length)); break;
    }
    if (first > last) first = last;
    if (first < 0) first = 0;
    box->first[side] = first;
    return first != before ? 1 : length && mouse_inside(top, left + width - 2, height, 1) ? 2 : 0;
}

/* The entry of the lists under the mouse as LIST_CONTROL + twice its number + 1 for files, or -1. */
static int entry_under_mouse(const FileBox *box, int folder_width) {
    const int side = mouse.column >= box->left + folder_width + 4;
    const int left = side ? box->left + folder_width + 5 : box->left + 3;
    const int width = side ? box->width - folder_width - 8 : folder_width - 2;
    const int item = box->first[side] + mouse.row - box->top - 7;
    if (!mouse_inside(box->top + 7, left, box->list_height, width) || item >= (side ? box->list.count - box->list.folders : box->list.folders)) return -1;
    return LIST_CONTROL + item * 2 + side;
}

/* Does what a click on a part of the box asks. Returns 1 if that is to accept or cancel. */
static int use_part(FileBox *box, int part) {
    if (part >= LIST_CONTROL) {
        const int side = (part - LIST_CONTROL) & 1, item = (part - LIST_CONTROL) / 2;
        box->focus = side ? FILE_FOCUS : FOLDER_FOCUS;
        box->selected[side] = item;
        if (side) {
            const char *name = box->list.names + box->list.records[box->list.folders + item].name;
            if (strlen(name) < PATH_ROOM) { strcpy(box->name, name); box->cursor = strlen(name); }
            else box->error = "File name is too long.";
        }
        return box->double_pick;
    }
    if (part >= CONTROL_BUTTON) { box->focus = ACCEPT_FOCUS + part - CONTROL_BUTTON; return 1; }
    if (part >= TYPE_CONTROL) {
        box->focus = TYPE_FOCUS;
        box->type = part - TYPE_CONTROL;
        if (box->saving && !change_ending(box->name, box->type, 0)) box->error = "File name is too long.";
        box->cursor = strlen(box->name);
        navigate(box, box->folder, NULL);
    } else {
        int letters = box->name_first + mouse.column - box->left - 15;
        size_t size;
        box->focus = NAME_FOCUS;
        for (box->cursor = 0; box->name[box->cursor] && letters > 0; box->cursor += size, --letters) name_letter(box->name, box->cursor, &size);
    }
    return 0;
}

/* Follows the mouse. Returns 1 if a button was clicked or an entry double-clicked, 0 if the box changed, or -1. */
static int box_mouse(FileBox *box) {
    const int folder_width = (box->width - 6) * 3 / 8;
    const int folders = list_mouse(box, 0, box->left + 2, folder_width);
    const int files = list_mouse(box, 1, box->left + folder_width + 4, box->width - folder_width - 6);
    int part;
    if (folders == 1 || files == 1) return 0;
    if (mouse_wheel() || folders || files) return -1;
    part = control_under_mouse();
    if (part < 0) part = entry_under_mouse(box, folder_width);
    if (mouse.kind == MOUSE_PRESS) box->double_pick = mouse.double_click;
    part = mouse_clicked(part);
    return part < 0 ? -1 : use_part(box, part);
}

/* Run the common six-control keyboard policy without redrawing the backdrop per key. */
static int box_run(FileBox *box, const Backdrop *backdrop, char *path) {
    backdrop->draw(backdrop->context);
    box->must_draw = 1;
    for (;;) {
        uint32_t key;
        int action, clicked = -1;
        changes_draw(box);
        do key = screen_key(); while (key == KEY_MOUSE && (clicked = box_mouse(box)) < 0);
        if (key == KEY_MOUSE && !clicked) continue;
        if (key == KEY_MOUSE) key = 13;
        if (key == KEY_RESIZED) { backdrop->draw(backdrop->context); box->must_draw = 1; continue; }
        action = dialog_action(key, box->focus <= FILE_FOCUS, box->focus >= ACCEPT_FOCUS);
        if (action == ACTION_CANCEL || (action == ACTION_ACCEPT && box->focus == CANCEL_FOCUS)) return 0;
        if (action == ACTION_ACCEPT) { if (accept_file(box, path)) return 1; continue; }
        if (action == ACTION_NEXT || action == ACTION_PREVIOUS) {
            box->focus = (box->focus + (action == ACTION_NEXT ? 1 : FOCUS_COUNT - 1)) % FOCUS_COUNT;
        } else if (action == ACTION_SHORTCUT) {
            key = small_letter(key >= KEY_ALT ? key - KEY_ALT : key);
            if (key == 'n') box->focus = NAME_FOCUS;
            if (key == 'd') box->focus = FOLDER_FOCUS;
            if (key == 'f') box->focus = FILE_FOCUS;
            if (key == 't') box->focus = TYPE_FOCUS;
        } else if (box->focus == NAME_FOCUS) {
            edit_name(box, key);
            if (key == KEY_DOWN) box->focus = FOLDER_FOCUS;
        } else if (box->focus == FOLDER_FOCUS || box->focus == FILE_FOCUS) list_key(box, key);
        else if (box->focus == TYPE_FOCUS) {
            if (key == ' ' || key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN) {
                int count = box->kind->type_count, backwards = key == KEY_LEFT || key == KEY_UP;
                box->type = (box->type + (backwards ? count - 1 : 1)) % count;
                if (box->saving && !change_ending(box->name, box->type, 0)) box->error = "File name is too long.";
                if (box->cursor > strlen(box->name)) box->cursor = strlen(box->name);
                navigate(box, box->folder, NULL);
            }
        } else if (key == KEY_LEFT || key == KEY_RIGHT) box->focus = box->focus == ACCEPT_FOCUS ? CANCEL_FOCUS : ACCEPT_FOCUS;
    }
}

/* Stop after the first entry when checking whether a starting folder can be read. */
static int probe_entry(void *context, const FolderEntry *entry) {
    (void)context;
    (void)entry;
    return 0;
}

/* Initialize one browser and return all temporary memory on acceptance or cancellation. */
int file_box(const Backdrop *backdrop, int kind, char path[PATH_ROOM], int *is_text) {
    FileBox *box = memory_resize(NULL, sizeof *box);
    int result, initial_folder = 0;
    if (!box) return 0;
    memset(box, 0, sizeof *box);
    box->kind = &box_kinds[kind];
    box->saving = box->kind->saving;
    box->type = box->saving ? (is_text && *is_text != 0) : chosen_filter[kind == BOX_INSERT_FILE ? BOX_OPEN : kind];
    box->error = "";
    if (!folder_current(box->folder, PATH_ROOM)) { memory_free(box); return 0; }
    strcpy(box->name, path);
    if (*path && folder_join(box->folder, path, box->initial, PATH_ROOM)) {
        strcpy(box->destination, box->initial);
        split_path(box->destination, box->child);
        if (folder_read(box->destination, probe_entry, NULL)) {
            strcpy(box->folder, box->destination);
            strcpy(box->name, box->child);
            initial_folder = 1;
        }
    }
    if (!initial_folder && *last_folder && folder_read(last_folder, probe_entry, NULL)) strcpy(box->folder, last_folder);
    navigate(box, box->folder, NULL);
    name_type(box);
    box->cursor = strlen(box->name);
    result = box_run(box, backdrop, path);
    if (box->saving) { if (is_text) *is_text = box->type; }
    else chosen_filter[kind == BOX_INSERT_FILE ? BOX_OPEN : kind] = (uint8_t)box->type;
    list_free(&box->list);
    memory_free(box);
    return result;
}
