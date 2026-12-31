/* A fixed number of 512-byte pages in memory, for all opened files and the scratch file together.
 * The page used longest ago makes room for a new one.
 * A new scratch page is only given out once there is room for it on disk (or, while everything new still fits in half
 * of the memory, without a file). So a full disk refuses new pages, but never a change to one given out before. */
#include "store.h"
#include "memory.h"
#include "files.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { LISTS = 64, NO_SLOT = -1, LONGEST_PATH = 260 };

/* A page in memory. The slots form a ring of use, and lists of those whose pages share a hash value. */
typedef struct {
    uint8_t *bytes;
    uint32_t page;
    int file;               /* -1 while the slot is empty. */
    unsigned length;        /* The last page of a file can be short. */
    int newer, older;       /* Its neighbours in order of use. */
    int next_in_list;
    int is_changed;         /* Not on disk yet. Only scratch pages can be. */
} Slot;

typedef struct {
    int handle;             /* The system's number, or -1. */
    unsigned users;
    uint32_t size;
    char *path;
    int is_temporary;       /* 1 if it goes away with its last user. */
} OpenFile;

static Slot *slots;
static int slot_count, newest, oldest;
static int slot_room;           /* The most slots there can be. */
static int lists[LISTS];
static OpenFile files[MOST_FILES]; /* Number 0 is the scratch file. */
static uint32_t scratch_end, add_place, add_limit;
static uint32_t disk_end; /* How long the scratch file is on disk. */
static uint32_t *free_pages;
static size_t free_count, free_room;
static int has_failed;
unsigned long store_reads, store_writes;
unsigned store_emptied;
int (*store_ask)(const char *path);

/* ---- The slots ---- */

/* The list in which a page of a file is looked up. */
static int list_of(int file, uint32_t page) { return (int)((page + (unsigned)file * 7u) % LISTS); }

/* Takes a slot out of the order of use. */
static void unlink_slot(int number) {
    Slot *slot = &slots[number];
    if (slot->newer != NO_SLOT) slots[slot->newer].older = slot->older; else newest = slot->older;
    if (slot->older != NO_SLOT) slots[slot->older].newer = slot->newer; else oldest = slot->newer;
}

/* Puts a slot in front, as the one used last. */
static void make_newest(int number) {
    Slot *slot = &slots[number];
    slot->newer = NO_SLOT;
    slot->older = newest;
    if (newest != NO_SLOT) slots[newest].newer = number; else oldest = number;
    newest = number;
}

/* Empties a slot. What was in it is forgotten. */
static void empty_slot(int number) {
    Slot *slot = &slots[number];
    int *scan;
    if (slot->file < 0) return;
    ++store_emptied;
    for (scan = &lists[list_of(slot->file, slot->page)]; *scan != number; scan = &slots[*scan].next_in_list) {}
    *scan = slot->next_in_list;
    slot->is_changed = 0;
    slot->file = -1;
}

/* Makes a slot stand for a page. */
static void fill_slot(int number, int file, uint32_t page, unsigned length) {
    Slot *slot = &slots[number];
    int *list = &lists[list_of(file, page)];
    slot->file = file;
    slot->page = page;
    slot->length = length;
    slot->is_changed = 0;
    slot->next_in_list = *list;
    *list = number;
}

/* ---- The scratch file on disk ---- */

/* Names a file in the folder for temporary files, or in the present one. */
static void scratch_name(char *name, unsigned number) {
#ifdef _WIN32
    windows_scratch_name(name, LONGEST_PATH, number);
#else
    const char *folder = getenv("TEMP");
    size_t length;
    char digits[4];
    if (!folder) folder = getenv("TMPDIR");
    if (!folder || strlen(folder) > LONGEST_PATH - 20) folder = "";
    length = strlen(folder);
    memcpy(name, folder, length);
    if (length && folder[length - 1] != '/' && folder[length - 1] != '\\' && folder[length - 1] != ':') name[length++] = '/';
    digits[0] = (char)('0' + number / 100);
    digits[1] = (char)('0' + number / 10 % 10);
    digits[2] = (char)('0' + number % 10);
    digits[3] = 0;
    strcpy(name + length, "EPTMP");
    strcat(name, digits);
    strcat(name, ".TMP");
#endif
}

/* A copy of a text in memory of its own, or NULL without memory. */
static char *copy_of(const char *text) {
    char *copy = memory_resize(NULL, strlen(text) + 1);
    if (copy) strcpy(copy, text);
    return copy;
}

/* Creates the scratch file, only when memory is too small for what is new. */
static int make_scratch_file(void) {
    char name[LONGEST_PATH];
    unsigned number;
    if (files[SCRATCH].handle >= 0) return 1;
    for (number = 0; number < 1000; ++number) {
        scratch_name(name, number);
        files[SCRATCH].handle = open(name, O_RDWR | O_CREAT | O_EXCL | O_BINARY, 0600);
        if (files[SCRATCH].handle >= 0) {
            files[SCRATCH].path = copy_of(name);
            return 1;
        }
        if (errno != EEXIST) return 0;
    }
    return 0;
}

/* 1 if the user wants another try with a file. */
static int try_again(int file) { return store_ask && files[file].path && store_ask(files[file].path); }

/* Reads or writes one page at once. Returns how many bytes that were, or a number below 1. */
static int move_page(int file, uint32_t page, uint8_t *bytes, int writing) {
    int done;
    if (files[file].handle < 0) return -1;
    do {
        done = -1;
        if (lseek(files[file].handle, (long)(page * STORE_PAGE), SEEK_SET) >= 0)
            done = writing ? (int)write(files[file].handle, bytes, STORE_PAGE) : (int)read(files[file].handle, bytes, STORE_PAGE);
    } while ((writing ? done != STORE_PAGE : done < 1) && try_again(file));
    return done;
}

/* Writes a changed page to the scratch file. It stays in memory. */
static int write_slot(int number) {
    Slot *slot = &slots[number];
    if (files[SCRATCH].handle < 0) return 0; /* There is no file as long as memory is enough. */
    if (move_page(SCRATCH, slot->page, slot->bytes, 1) != STORE_PAGE) {
        has_failed = 1;
        return 0;
    }
    ++store_writes;
    slot->is_changed = 0;
    return 1;
}

/* Makes the scratch file at least this long. Returns 0 if the disk is full. */
static int extend_scratch_file(uint32_t end) {
    static const uint8_t zeros[STORE_PAGE] = {0};
    if (!make_scratch_file()) return 0;
    while (disk_end < end) {
        if (lseek(files[SCRATCH].handle, (long)disk_end, SEEK_SET) < 0 ||
            write(files[SCRATCH].handle, zeros, STORE_PAGE) != STORE_PAGE) return 0;
        ++store_writes;
        disk_end += STORE_PAGE;
    }
    return 1;
}

/* ---- Pages ---- */

/* An empty slot: the one used longest ago whose page is safe on disk. */
static int free_slot(void) {
    int number;
    for (number = oldest; number != NO_SLOT; number = slots[number].newer) {
        if (slots[number].is_changed && !write_slot(number)) continue;
        empty_slot(number);
        return number;
    }
    return NO_SLOT;
}

/* The slot that holds a page, read from disk if need be, or NO_SLOT. */
static int slot_for(int file, uint32_t page) {
    int number, received;
    if (newest != NO_SLOT && slots[newest].file == file && slots[newest].page == page) return newest;
    for (number = lists[list_of(file, page)]; number != NO_SLOT; number = slots[number].next_in_list)
        if (slots[number].page == page && slots[number].file == file) {
            /* Reading mostly goes back and forth between a page of text and one of formats. Their order doesn't matter. */
            if (slots[newest].older == number) return number;
            unlink_slot(number);
            make_newest(number);
            return number;
        }
    number = free_slot();
    if (number == NO_SLOT) return NO_SLOT;
    received = move_page(file, page, slots[number].bytes, 0);
    if (received <= 0) {
        has_failed = 1;
        return NO_SLOT;
    }
    ++store_reads;
    fill_slot(number, file, page, (unsigned)received);
    unlink_slot(number);
    make_newest(number);
    return number;
}

/* How many bytes a file has. */
static uint32_t size_of(int file) { return file == SCRATCH ? scratch_end : files[file].size; }

/* Reuses the newest live slot directly; empty_slot and writes keep its identity and bytes current. */
const uint8_t *store_view(int file, uint32_t place, size_t *available) {
    const unsigned offset = (unsigned)(place % STORE_PAGE);
    int number;
    if (newest != NO_SLOT && file >= 0 && slots[newest].file == file &&
        slots[newest].page == place / STORE_PAGE && offset < slots[newest].length &&
        (file != SCRATCH || place < scratch_end)) {
        *available = slots[newest].length - offset;
        return slots[newest].bytes + offset;
    }
    if (file < 0 || file >= MOST_FILES || place >= size_of(file)) return NULL;
    number = slot_for(file, place / STORE_PAGE);
    if (number == NO_SLOT) return NULL;
    if (offset >= slots[number].length) {
        has_failed = 1; /* The file became shorter while it was open. */
        return NULL;
    }
    *available = slots[number].length - offset;
    return slots[number].bytes + offset;
}

int store_read(int file, uint32_t place, void *bytes, size_t length) {
    uint8_t *to = bytes;
    while (length) {
        size_t available;
        const uint8_t *from = store_view(file, place, &available);
        if (!from) return 0;
        if (available > length) available = length;
        memcpy(to, from, available);
        to += available;
        place += (uint32_t)available;
        length -= available;
    }
    return 1;
}

/* ---- New bytes ---- */

/* Puts a scratch page that was never used into memory, filled with zeros. */
static int begin_page(uint32_t page) {
    const int number = free_slot();
    if (number == NO_SLOT) return 0;
    memset(slots[number].bytes, 0, STORE_PAGE);
    fill_slot(number, SCRATCH, page, STORE_PAGE);
    slots[number].is_changed = 1;
    unlink_slot(number);
    make_newest(number);
    return 1;
}

/* Gives out new scratch pages in a row. Returns where they start, or NO_ROOM. */
static uint32_t more_pages(size_t count) {
    const uint32_t start = scratch_end, end = start + (uint32_t)count * STORE_PAGE;
    const int needs_file = files[SCRATCH].handle >= 0 || end / STORE_PAGE > (uint32_t)(slot_count / 2);
    if (needs_file && !extend_scratch_file(end)) return NO_ROOM;
    scratch_end = end;
    if (needs_file) return start; /* The disk has zeros there already. */
    for (; count; --count) if (!begin_page(end / STORE_PAGE - (uint32_t)count)) return NO_ROOM;
    return start;
}

int store_write(uint32_t place, const void *bytes, size_t length) {
    const uint8_t *from = bytes;
    while (length) {
        const unsigned offset = (unsigned)(place % STORE_PAGE);
        const size_t amount = length < STORE_PAGE - offset ? length : STORE_PAGE - offset;
        const int number = slot_for(SCRATCH, place / STORE_PAGE);
        if (number == NO_SLOT) return 0;
        memcpy(slots[number].bytes + offset, from, amount);
        slots[number].is_changed = 1;
        from += amount;
        place += (uint32_t)amount;
        length -= amount;
    }
    return 1;
}

uint32_t store_add(const void *bytes, size_t length) {
    uint32_t place;
    if (length > add_limit - add_place) {
        /* Goes on without a gap if nothing else got room in between. */
        const int joins = add_limit == scratch_end;
        const size_t missing = joins ? length - (size_t)(add_limit - add_place) : length;
        const uint32_t start = more_pages((missing + STORE_PAGE - 1) / STORE_PAGE);
        if (start == NO_ROOM) return NO_ROOM;
        if (!joins) add_place = start;
        add_limit = scratch_end;
    }
    place = add_place;
    if (!store_write(place, bytes, length)) return NO_ROOM;
    add_place += (uint32_t)length;
    return place;
}

void store_add_together(void) {
    if (add_limit != scratch_end) add_place = add_limit = scratch_end;
}

uint32_t store_reserve(uint32_t length) {
    return more_pages((size_t)((length + STORE_PAGE - 1) / STORE_PAGE));
}

uint32_t store_new_page(void) {
    return free_count ? free_pages[--free_count] : more_pages(1);
}

void store_free_page(uint32_t place) {
    /* Without memory for the list the page is lost, which only costs room on disk. */
    if (memory_grow((void **)&free_pages, &free_room, free_count + 1, sizeof *free_pages)) free_pages[free_count++] = place;
}

int store_failed(void) {
    const int failed = has_failed;
    has_failed = 0;
    return failed;
}

/* ---- Files ---- */

#ifdef _WIN32
#define SAME_NAME(first, second) same_path(first, second)
#else
#define SAME_NAME(first, second) (stricmp(first, second) == 0)
#endif

/* 1 if two paths lead to the same file. */
static int same_file(const char *first, const char *second) {
#if defined(__WATCOMC__) || defined(__DJGPP__) || defined(_WIN32)
    char full_first[LONGEST_PATH], full_second[LONGEST_PATH];
    return _fullpath(full_first, first, LONGEST_PATH) && _fullpath(full_second, second, LONGEST_PATH) &&
        SAME_NAME(full_first, full_second);
#else
    char *full_first = realpath(first, NULL), *full_second = realpath(second, NULL);
    const int same = full_first && full_second && strcmp(full_first, full_second) == 0;
    free(full_first);
    free(full_second);
    return same;
#endif
}

/* The number of an open file, or 0. */
static int open_with_path(const char *path) {
    int file;
    for (file = 1; file < MOST_FILES; ++file)
        if (files[file].users && same_file(files[file].path, path)) return file;
    return 0;
}

int store_open_file(const char *path, uint32_t *size) {
    int file;
    long length;
#if defined(__WATCOMC__) || defined(_WIN32)
    /* DOS would let a file be deleted through one opening while another still reads it, and Windows wouldn't let it be renamed,
       so there is only one. */
    file = open_with_path(path);
    if (file) {
        ++files[file].users;
        *size = files[file].size;
        return file;
    }
#endif
    for (file = 1; file < MOST_FILES && files[file].users; ++file) {}
    if (file == MOST_FILES) return -1;
    files[file].path = copy_of(path);
    files[file].handle = open(path, O_RDONLY | O_BINARY);
    length = files[file].handle < 0 ? -1 : (long)lseek(files[file].handle, 0, SEEK_END);
    if (length < 0 || !files[file].path) {
        if (files[file].handle >= 0) close(files[file].handle);
        files[file].handle = -1;
        memory_free(files[file].path);
        files[file].path = NULL;
        return -1;
    }
    files[file].users = 1;
    files[file].is_temporary = 0;
    files[file].size = *size = (uint32_t)length;
    return file;
}

void store_use_file(int file) {
    if (file > SCRATCH && file < MOST_FILES) ++files[file].users;
}

/* Closes a file and forgets its pages. */
static void close_file(int file) {
    int number;
    for (number = 0; number < slot_count; ++number) if (slots[number].file == file) empty_slot(number);
    if (files[file].handle >= 0) close(files[file].handle);
    files[file].handle = -1;
    files[file].users = 0;
    if (files[file].is_temporary && files[file].path) remove(files[file].path);
    memory_free(files[file].path);
    files[file].path = NULL;
}

void store_release_file(int file) {
    if (file <= SCRATCH || file >= MOST_FILES || !files[file].users) return;
    if (--files[file].users == 0) close_file(file);
}

/* Renames a file that may be open. DOS doesn't like that, so it is closed for the moment. */
static int rename_open(int file, const char *from, const char *to) {
    char *path = copy_of(to);
    int done;
    if (!path) return 0;
    if (file) close(files[file].handle);
    done = rename(from, to) == 0;
    if (file) files[file].handle = open(done ? to : from, O_RDONLY | O_BINARY);
    if (file && done) {
        memory_free(files[file].path);
        files[file].path = path;
    } else memory_free(path);
    return done;
}

/* Gives an open file a temporary name beside its old one. */
static int move_aside(int file, const char *path) {
    char name[LONGEST_PATH];
    size_t folder = strlen(path);
    unsigned number;
    if (folder > LONGEST_PATH - 14) return 0;
    while (folder && path[folder - 1] != '/' && path[folder - 1] != '\\' && path[folder - 1] != ':') --folder;
    memcpy(name, path, folder);
    for (number = 0; number < 1000; ++number) {
        strcpy(name + folder, "EPOLD000.TMP");
        name[folder + 5] = (char)('0' + number / 100);
        name[folder + 6] = (char)('0' + number / 10 % 10);
        name[folder + 7] = (char)('0' + number % 10);
        if (access(name, F_OK) != 0) {
            if (!rename_open(file, path, name)) return 0;
            files[file].is_temporary = 1;
            return 1;
        }
    }
    return 0;
}

int store_rename_file(const char *from, const char *to) {
    const int exists = access(to, F_OK) == 0;
    const int moved = exists ? open_with_path(to) : 0;
    const int renamed = open_with_path(from);
    if (moved && !move_aside(moved, to)) return 0;
#if defined(__WATCOMC__) || defined(__DJGPP__)
    if (exists && !moved && remove(to) != 0) return 0; /* DOS doesn't rename onto an existing file. */
#endif
    if (rename_open(renamed, from, to)) return 1;
    if (moved && rename_open(moved, files[moved].path, to)) files[moved].is_temporary = 0;
    return 0;
}

/* ---- Beginning and end ---- */

void store_take_back(void) {
    while (slot_count < slot_room) {
        Slot *slot = &slots[slot_count];
        slot->bytes = memory_resize(NULL, STORE_PAGE);
        if (!slot->bytes) return;
        slot->file = -1;
        slot->is_changed = 0;
        make_newest(slot_count++);
    }
}

void store_lend(int pages) {
    enum { FEWEST = 8 };
    /* With fewer pages, what is new could fill them all. So it needs its place on disk from now on. */
    if (scratch_end && !extend_scratch_file(scratch_end)) return;
    for (; pages > 0 && slot_count > FEWEST; --pages) {
        const int last = slot_count - 1; /* The last ones lie side by side in memory. */
        if (slots[last].is_changed && !write_slot(last)) return;
        empty_slot(last);
        unlink_slot(last);
        memory_free(slots[last].bytes);
        slots[last].bytes = NULL;
        slot_count = last;
    }
}

int store_has_plenty(void) {
    enum { ENOUGH = 60000u };
    void *room = memory_resize(NULL, ENOUGH);
    memory_free(room);
    return room != NULL;
}

void store_make_room(void) {
    enum { PAGES_LENT = 24 }; /* All but the fewest: real pages should fit even with little free memory. */
    if (!store_has_plenty()) store_lend(PAGES_LENT);
}

int store_open(size_t pages) {
    int file;
    store_close();
    slots = memory_resize(NULL, pages * sizeof *slots);
    if (!slots) return 0;
    memset(slots, 0, pages * sizeof *slots);
    for (file = 0; file < LISTS; ++file) lists[file] = NO_SLOT;
    for (file = 0; file < MOST_FILES; ++file) files[file].handle = -1;
    newest = oldest = NO_SLOT;
    slot_room = (int)pages;
    store_take_back();
    if (slot_count >= 4) return 1; /* Fewer than asked for only makes it slower. */
    store_close();
    return 0;
}

void store_close(void) {
    int number;
    if (!slots) return;
    ++store_emptied;
    files[SCRATCH].is_temporary = 1;
    for (number = 0; number < MOST_FILES; ++number) if (files[number].handle >= 0) close_file(number);
    for (number = 0; number < slot_count; ++number) memory_free(slots[number].bytes);
    memory_free(slots);
    memory_free(free_pages);
    slots = NULL;
    free_pages = NULL;
    slot_count = slot_room = has_failed = 0;
    free_count = free_room = 0;
    scratch_end = disk_end = add_place = add_limit = 0;
    store_reads = store_writes = 0;
}
