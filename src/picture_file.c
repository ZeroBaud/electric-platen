/* Recognize the same small picture headers as the C++ reader. */
#include "picture_file.h"
#include "store.h"
#include "memory.h"
#include "folder.h"
#include <string.h>

const char *const picture_kinds[] = {"Capture", "PCX", "TIFF", "Lotus PIC", "HPGL", "Postscript", "print file", NULL};

/* Read a bounded unsigned number in either byte order. */
static uint32_t header_number(const uint8_t *bytes, size_t size, size_t at, unsigned count, int high) {
    uint32_t value = 0;
    unsigned index;
    if (at > size || count > size - at) return 0;
    for (index = 0; index < count; ++index) value = (value << 8) | bytes[at + (high ? index : count - 1 - index)];
    return value;
}

/* Keep plausible dimensions as proportions only. */
static void picture_shape(PictureFile *picture, int32_t across, int32_t down) {
    if (across > 0 && across <= 100000L && down > 0 && down <= 100000L) {
        picture->across = across;
        picture->down = down;
    }
}

/* Find the dimensions in a bounded TIFF directory. */
static void tiff_shape(PictureFile *picture, const uint8_t *bytes, size_t size) {
    int high = bytes[0] == 'M';
    uint32_t table = header_number(bytes, size, 4, 4, high), across = 0, down = 0;
    unsigned entry, count;
    if (table >= size) return;
    count = (unsigned)header_number(bytes, size, (size_t)table, 2, high);
    for (entry = 0; entry < count; ++entry) {
        uint32_t at = table + 2 + (uint32_t)entry * 12;
        unsigned fact, length;
        uint32_t value;
        if (at + 12 > size) break;
        fact = (unsigned)header_number(bytes, size, (size_t)at, 2, high);
        length = header_number(bytes, size, (size_t)at + 2, 2, high) == 3 ? 2 : 4;
        value = header_number(bytes, size, (size_t)at + 8, length, high);
        if (fact == 256) across = value;
        if (fact == 257) down = value;
    }
    if (across <= 100000L && down <= 100000L) picture_shape(picture, (int32_t)across, (int32_t)down);
}

/* Read integer corners from the first PostScript bounding box comment. */
static void postscript_shape(PictureFile *picture, const uint8_t *bytes, size_t size) {
    size_t at;
    int corner;
    int32_t corners[4];
    for (at = 0; at + 14 <= size; ++at) if (!memcmp(bytes + at, "%%BoundingBox:", 14)) break;
    if (at + 14 > size) return;
    at += 14;
    for (corner = 0; corner < 4; ++corner) {
        int negative;
        int32_t value = 0;
        while (at < size && bytes[at] == ' ') ++at;
        negative = at < size && bytes[at] == '-';
        if (negative) ++at;
        if (at == size || bytes[at] < '0' || bytes[at] > '9') return;
        while (at < size && bytes[at] >= '0' && bytes[at] <= '9' && value < 1000000L)
            value = value * 10 + bytes[at++] - '0';
        corners[corner] = negative ? -value : value;
    }
    picture_shape(picture, corners[2] - corners[0], corners[3] - corners[1]);
}

/* Read at most 4096 bytes and release both the file and temporary header. */
int picture_read(PictureFile *picture, const char *path) {
    uint32_t size;
    int file = store_open_file(path, &size), result = 0;
    uint8_t *bytes;
    size_t count;
    picture->kind = "";
    picture->across = picture->down = 0;
    if (file < 0) return 0;
    count = size > 4096 ? 4096 : (size_t)size;
    bytes = count ? memory_resize(NULL, count) : NULL;
    if (bytes && store_read(file, 0, bytes, count)) {
        result = 1;
        if (count >= 128 && (bytes[0] == 10 || bytes[0] == 205) && bytes[2] <= 1) {
            picture->kind = picture_kinds[bytes[0] == 10 ? 1 : 0];
            picture_shape(picture, (int32_t)header_number(bytes, count, 8, 2, 0) - (int32_t)header_number(bytes, count, 4, 2, 0) + 1,
                          (int32_t)header_number(bytes, count, 10, 2, 0) - (int32_t)header_number(bytes, count, 6, 2, 0) + 1);
        } else if (count >= 4 && (!memcmp(bytes, "II*\0", 4) || !memcmp(bytes, "MM\0*", 4))) {
            picture->kind = picture_kinds[2]; tiff_shape(picture, bytes, count);
        } else if (count >= 4 && !memcmp(bytes, "%!PS", 4)) {
            picture->kind = picture_kinds[5]; postscript_shape(picture, bytes, count);
        } else if (count >= 8 && !memcmp(bytes, "\1\0\0\0\1\0\10\0", 8)) picture->kind = picture_kinds[3];
    }
    memory_free(bytes);
    store_release_file(file);
    return result;
}

/* Compare path letters according to the host's filename rules. */
static unsigned path_letter(unsigned letter) {
#if defined(__WATCOMC__) || defined(_WIN32)
    if (letter == '\\') return '/';
    if (letter >= 'A' && letter <= 'Z') return letter + 'a' - 'A';
#endif
    return letter;
}

/* Store a relative DOS spelling when the picture lies below the document's folder. */
int picture_link_name(char *name, size_t room, const char *picture, const char *document) {
    char *work = memory_resize(NULL, 520);
    const char *chosen = picture;
    size_t prefix = 0, index;
    int relative = 0, result = 0;
    if (!work) return 0;
    if (*document && folder_current(work, 260) && folder_join(work, document, work + 260, 260)) {
        char *full = work + 260;
        for (index = 0; full[index]; ++index)
            if (full[index] == '/' || full[index] == '\\') prefix = index + 1;
        for (index = 0; index < prefix && picture[index] && path_letter((unsigned char)picture[index]) == path_letter((unsigned char)full[index]); ++index) {}
        if (prefix && index == prefix && picture[index]) { chosen += prefix; relative = 1; }
    }
    if (strlen(chosen) < room) {
        strcpy(name, chosen);
        if (relative || (name[0] && name[1] == ':'))
            for (index = 0; name[index]; ++index) if (name[index] == '/') name[index] = '\\';
        result = 1;
    }
    memory_free(work);
    return result;
}

/* What is looked for in a folder. */
typedef struct {
    const char *wanted;  /* The name. */
    char *path;          /* The folder; the name that was found goes behind it. */
    size_t room;         /* For the path. */
    int is_found;
} PictureSearch;

/* Takes the file whose name differs only in capitals and small letters. Returns 0 to stop. */
static int take_picture(void *context, const FolderEntry *entry) {
    PictureSearch *search = context;
    const char *one = search->wanted, *other = entry->name;
    if (entry->is_folder) return 1;
    while (*one && path_letter((unsigned char)*one) == path_letter((unsigned char)*other)) { ++one; ++other; }
    if (*one || *other || strlen(search->path) + strlen(entry->name) >= search->room) return 1;
    strcat(search->path, entry->name);
    search->is_found = 1;
    return 0;
}

int picture_find(const char *name, const char *document, char *path, size_t room) {
    PictureSearch search;
    size_t length = 0, index, start = 0;
    const int is_full = name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
    if (!is_full) {
        for (index = 0; document[index]; ++index) if (document[index] == '/' || document[index] == '\\') length = index + 1;
        if (!length && document[0] && document[1] == ':') length = 2;
    }
    if (length + strlen(name) >= room) return 0;
    memcpy(path, document, length);
    strcpy(path + length, name);
    for (index = length; path[index]; ++index) {
        if (path[index] == '\\') path[index] = '/';
        if (path[index] == '/' || (index == length + 1 && path[index] == ':')) start = index + 1 - length;
    }
    path[length + start] = 0;
    search.wanted = name + start;
    search.path = path;
    search.room = room;
    search.is_found = 0;
    if (!*search.wanted) return 0;
    folder_read(*path ? path : ".", take_picture, &search);
    return search.is_found;
}
