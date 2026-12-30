/* Reads PCX files and Word's .SCR pictures. The format: ZSoft Technical Reference Manual, revision 5. Checked against
   Word 5.5's RIBBON.SCR sample. */
#include "picture_image.h"
#include "memory.h"
#include "files.h"
#include <fcntl.h>
#include <string.h>
#ifdef __WATCOMC__
#include <io.h>
#else
#include <unistd.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

struct PictureImage {
    int file;              /* Or -1. */
    uint8_t buffer[512];
    int buffered, taken;   /* The bytes in it, and how many of them were used. */
    long place;            /* In the file, of the first byte behind them. */
    uint32_t palette[256], *colors;
    long data_end;
    int width, height, bits, planes, next_row, repeat, value, failed;
    uint16_t row_bytes;
};

/* Goes on reading at another place. */
static int go_to(PictureImage *picture, long place) {
    picture->buffered = picture->taken = 0;
    picture->place = place;
    return lseek(picture->file, place, SEEK_SET) >= 0;
}

/* Reads a byte, or returns -1. */
static int next_byte(PictureImage *picture) {
    if (picture->taken == picture->buffered) {
        picture->buffered = (int)read(picture->file, picture->buffer, sizeof picture->buffer);
        picture->taken = 0;
        if (picture->buffered <= 0) { picture->buffered = 0; return -1; }
        picture->place += picture->buffered;
    }
    return picture->buffer[picture->taken++];
}

/* Where that byte is in the file. */
static long place_now(const PictureImage *picture) { return picture->place - (picture->buffered - picture->taken); }

/* Read a low-byte-first header word. */
static uint16_t header_word(const unsigned char *header, unsigned place) {
    return (uint16_t)(header[place] | (uint16_t)header[place + 1] << 8);
}

/* Release the open file and the single row. */
void picture_image_close(PictureImage *picture) {
    if (!picture) return;
    if (picture->file >= 0) close(picture->file);
    memory_free(picture->colors);
    memory_free(picture);
}

/* Validate the header and read only the palette, never the complete picture. */
PictureImage *picture_image_open(const char *path) {
    unsigned char header[128];
    int entry;
    int32_t width, height;
    PictureImage *picture = memory_resize(NULL, sizeof *picture);
    if (!picture) return NULL;
    memset(picture, 0, sizeof *picture);
    picture->file = open(path, O_RDONLY | O_BINARY);
    if (picture->file < 0 || read(picture->file, header, 128) != 128) goto broken;
    if ((header[0] != 10 && header[0] != 205) || header[2] != 1) goto broken;
    width = (int32_t)header_word(header, 8) - header_word(header, 4) + 1;
    height = (int32_t)header_word(header, 10) - header_word(header, 6) + 1;
    picture->bits = header[3]; picture->planes = header[65];
    picture->row_bytes = header_word(header, 66);
    if (width < 1 || width > 8000 || height < 1 || height > 8000) goto broken;
    picture->width = (int)width; picture->height = (int)height;
    if (!((picture->bits == 1 && picture->planes >= 1 && picture->planes <= 4) ||
          (picture->bits == 8 && (picture->planes == 1 || picture->planes == 3)))) goto broken;
    if ((uint32_t)picture->row_bytes * 8 < (uint32_t)picture->width * picture->bits) goto broken;
    if ((picture->data_end = (long)lseek(picture->file, 0, SEEK_END)) <= 128) goto broken;
    for (entry = 0; entry < 16; ++entry)
        picture->palette[entry] = (uint32_t)header[16 + entry * 3] << 16 |
            (uint32_t)header[17 + entry * 3] << 8 | header[18 + entry * 3];
    if (picture->bits == 1 && picture->planes == 1) {
        picture->palette[0] = 0; picture->palette[1] = 0xFFFFFFUL;
    }
    if (picture->bits == 8 && picture->planes == 1) {
        if (picture->data_end < 897 || !go_to(picture, picture->data_end - 769) || next_byte(picture) != 12) goto broken;
        picture->data_end -= 769;
        for (entry = 0; entry < 256; ++entry) {
            const int red = next_byte(picture), green = next_byte(picture), blue = next_byte(picture);
            if (blue < 0) goto broken;
            picture->palette[entry] = (uint32_t)red << 16 | (uint32_t)green << 8 | (unsigned)blue;
        }
    }
    picture->colors = memory_resize(NULL, (size_t)picture->width * sizeof *picture->colors);
    if (!picture->colors || !go_to(picture, 128)) goto broken;
    /* Validate every encoded row before drawing, so a late error leaves the placeholder untouched. */
    if (!picture_image_row(picture, picture->height - 1)) goto broken;
    return picture;
broken:
    picture_image_close(picture);
    return NULL;
}

/* Return the width without exposing decoder state. */
int picture_image_width(const PictureImage *picture) { return picture->width; }
/* Return the height without exposing decoder state. */
int picture_image_height(const PictureImage *picture) { return picture->height; }

/* Decode one byte, preventing image data from consuming the trailing palette. */
static int decoded_byte(PictureImage *picture) {
    if (!picture->repeat) {
        int value;
        if (place_now(picture) >= picture->data_end || (value = next_byte(picture)) < 0) return -1;
        picture->repeat = 1;
        if (value >= 192) {
            picture->repeat = value & 63;
            if (!picture->repeat || place_now(picture) >= picture->data_end || (value = next_byte(picture)) < 0) return -1;
        }
        picture->value = value;
    }
    --picture->repeat;
    return picture->value;
}

/* Goes past a row without finding out its colors. Returns 0 if the data is damaged. */
static int skip_row(PictureImage *picture) {
    uint32_t left = (uint32_t)picture->row_bytes * (unsigned)picture->planes;
    while (left) {
        if (!picture->repeat) {
            if (decoded_byte(picture) < 0) return 0;
            --left;
        }
        if ((uint32_t)picture->repeat > left) { picture->repeat -= (int)left; return 1; }
        left -= (unsigned)picture->repeat;
        picture->repeat = 0;
    }
    return 1;
}

/* Adds the bits of one plane to the numbers of eight colors. */
static void add_bits(PictureImage *picture, uint32_t place, unsigned value, int plane) {
    const unsigned first = (unsigned)place * 8;
    unsigned bit;
    if (!value || place * 8 >= (unsigned)picture->width) return;
    for (bit = 0; bit < 8 && first + bit < (unsigned)picture->width; ++bit)
        if (value & (128u >> bit)) picture->colors[first + bit] |= 1ul << plane;
}

/* Finds the colors of the next row. Returns 0 if the data is damaged. */
static int read_row(PictureImage *picture) {
    int plane, column;
    unsigned place;
    memset(picture->colors, 0, (size_t)picture->width * sizeof *picture->colors);
    for (plane = 0; plane < picture->planes; ++plane) {
        for (place = 0; place < picture->row_bytes; ++place) {
            const int value = decoded_byte(picture);
            if (value < 0) return 0;
            if (picture->bits == 1) add_bits(picture, place, (unsigned)value, plane);
            else if (place < (unsigned)picture->width)
                picture->colors[place] |= picture->planes == 3 ? (uint32_t)value << (16 - plane * 8) : (unsigned)value;
        }
    }
    if (picture->planes == 3 && picture->bits == 8) return 1;
    for (column = 0; column < picture->width; ++column) picture->colors[column] = picture->palette[picture->colors[column]];
    return 1;
}

/* Decode forward a row at a time, rewinding when a caller revisits an earlier row. */
const uint32_t *picture_image_row(PictureImage *picture, int row) {
    if (row < 0 || row >= picture->height || picture->failed) return NULL;
    if (row == picture->next_row - 1) return picture->colors;
    if (row < picture->next_row) {
        if (!go_to(picture, 128)) return NULL;
        picture->next_row = picture->repeat = 0;
    }
    for (; picture->next_row <= row; ++picture->next_row)
        if (!(picture->next_row < row ? skip_row(picture) : read_row(picture))) { picture->failed = 1; return NULL; }
    return picture->colors;
}
