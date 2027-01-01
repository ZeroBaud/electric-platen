/* What queue_linux.c asks of the programs of CUPS. check.py puts made-up ones in their place: they only write down what they were given. */
#include "../src/memory.h"
#include "../src/queue.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int wrong;

/* Counts and names what isn't so. */
static void expect(int is_so, const char *what) { if (!is_so) { puts(what); ++wrong; } }

/* Compares the arguments of the last job, each with a bar behind it; @ stands for the file's path. */
static void expect_job(const char *folder, const char *path, const char *wanted) {
    char name[300], found[2000] = "", right[2000] = "";
    FILE *file;
    snprintf(name, sizeof name, "%s/lp.txt", folder);
    file = fopen(name, "r");
    if (file) { found[fread(found, 1, sizeof found - 1, file)] = 0; fclose(file); }
    remove(name);
    for (; *wanted; ++wanted) {
        const size_t length = strlen(right);
        if (*wanted == '@') strcpy(right + length, path);
        else { right[length] = *wanted; right[length + 1] = 0; }
    }
    if (strcmp(found, right)) { printf("lp got %s, not %s\n", found, right); ++wrong; }
}

int main(int count, char **arguments) {
    QueueWishes wishes;
    struct stat status;
    char path[260], folder[260];
    const char *problem;
    FILE *file;
    if (count != 2) return 2;
    expect(queues_find() == 3, "not three printers");
    expect(!strcmp(queue_name(0), "Usual") && !strcmp(queue_name(1), "Odd") && !strcmp(queue_name(2), "Broken"), "another order of printers");
    expect(queue_wants_bytes("Odd") != NULL && queue_wants_bytes("Usual") == NULL, "the wrong one wants bytes");
    expect(queue_file_begin(path, sizeof path), "no file");
    strcpy(folder, path);
    *strrchr(folder, '/') = 0;
    expect(!stat(folder, &status) && (status.st_mode & 0777) == 0700, "others can read the file");
    file = fopen(path, "w");
    expect(file && !fclose(file), "the file can't be written");
    expect(!queue_send_bytes("Usual", path, 3), "three copies were refused");
    expect_job(arguments[1], path, "-d|Usual|-t|Electric Platen|-o|raw|@|@|@|");
    memset(&wishes, 0, sizeof wishes);
    wishes.first = 4; wishes.last = 12; wishes.copies = 2;
    expect(!queue_send_pdf("Usual", path, &wishes), "the pages were refused");
    expect_job(arguments[1], path, "-d|Usual|-t|Electric Platen|-n|2|-P|4-12|@|");
    problem = queue_send_pdf("Broken", path, &wishes);
    expect(problem && strstr(problem, "\nNo such printer."), "nothing was said of a refusal");
    queue_file_end(path);
    expect(stat(folder, &status) != 0, "the file's folder is still there");
    setenv("PATH", "/nonexistent", 1);
    problem = queue_send_bytes("Usual", path, 1);
    expect(problem && strstr(problem, "couldn't be started"), "a missing lp wasn't noticed");
    expect(queues_find() == 0, "printers without lpstat");
    queues_free();
    expect(!memory_in_use(), "memory wasn't given back");
    if (!wrong) puts("same");
    return wrong != 0;
}
