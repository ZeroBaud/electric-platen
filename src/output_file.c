/* Files that are written from beginning to end. */
#include "output_file.h"
#include "files.h"
#include "memory.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef __WATCOMC__
#include <io.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0
#endif

enum { BUFFER_SIZE = 1024 };

struct OutputFile {
    int file, has_failed;
    unsigned length;                    /* Of what waits in the buffer. */
    uint8_t buffer[BUFFER_SIZE];
    char path[OUTPUT_PATH_ROOM], temporary[OUTPUT_PATH_ROOM];
};

int output_create_temporary(char *name, const char *path) {
    size_t length = strlen(path), scan = length;
    int file = -1, digit;
    if (length + 5 > OUTPUT_PATH_ROOM) return -1;
    strcpy(name, path);
    while (scan && name[scan - 1] != '/' && name[scan - 1] != '\\' && name[scan - 1] != ':' && name[scan - 1] != '.') --scan;
    if (scan && name[scan - 1] == '.') name[scan - 1] = 0;
    strcat(name, ".EP0");
    for (digit = 0; digit < 10 && file < 0; ++digit) {
        name[strlen(name) - 1] = (char)('0' + digit);
        file = open(name, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, 0666);
        if (file < 0 && errno != EEXIST) return -1;
    }
    return file;
}

int output_replace(const char *temporary, const char *path) {
#ifdef __WATCOMC__
    remove(path); /* DOS can't put a file in the place of another. */
#endif
    return !rename(temporary, path);
}

OutputFile *output_open(const char *path) {
    OutputFile *output = memory_resize(NULL, sizeof *output);
    if (!output) return NULL;
    memset(output, 0, sizeof *output);
    output->file = output_create_temporary(output->temporary, path);
    if (output->file < 0) { memory_free(output); return NULL; }
    strcpy(output->path, path); /* It fits, or there would be no temporary file. */
    return output;
}

/* Writes the buffer to the disk. */
static void empty_buffer(OutputFile *output) {
    if (output->length && !output->has_failed && write(output->file, output->buffer, output->length) != (int)output->length) output->has_failed = 1;
    output->length = 0;
}

void output_byte(OutputFile *output, int byte) {
    if (output->length == BUFFER_SIZE) empty_buffer(output);
    output->buffer[output->length++] = (uint8_t)byte;
}

int output_close(OutputFile *output, int is_wanted) {
    int fine;
    empty_buffer(output);
    if (close(output->file)) output->has_failed = 1;
    fine = !output->has_failed;
    if (is_wanted && fine) fine = output_replace(output->temporary, output->path);
    if (!is_wanted || !fine) remove(output->temporary);
    memory_free(output);
    return fine;
}
