/* The printers of Linux, through the programs of CUPS: lpstat and lpoptions tell about them, lp takes a job. They are started without a shell,
   so that nothing in a name can be taken for a command. Their options: the pages lp(1), lpstat(1) and lpoptions(1) of CUPS 2. */
#include "queue.h"
#include "memory.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { MOST_COPIES = 99 };
enum { NOT_STARTED = -1, BROKEN_OFF = -2 }; /* Instead of the number with which a program ended. */
static const char job_title[] = "Electric Platen";

static char *name_list;             /* All names, each with a zero behind it. */
static const char **names;          /* Where each begins, the usual printer first. */
static int name_count;
static char problem_text[240];      /* A problem with what lp said about it. */

/* What a program wrote. */
typedef struct { char *text; size_t length, room; } Answer;

/* In the new process: becomes the program. `output` takes what it writes to `stream`; the rest of that would only spoil the screen. */
static void become(char *const *arguments, int output, int stream) {
    const int nothing = open("/dev/null", O_RDWR);
    if (nothing >= 0) { dup2(nothing, 0); dup2(nothing, 1); dup2(nothing, 2); }
    dup2(output, stream);
    setenv("LC_ALL", "C", 1); /* Its answers are read here, so they must be in English. */
    execvp(arguments[0], arguments);
    _exit(127);
}

/* Keeps some more of an answer, with a zero at its end. Without memory the rest is lost. */
static void keep_answer(Answer *answer, const char *bytes, size_t count) {
    if (!memory_grow((void **)&answer->text, &answer->room, answer->length + count + 1, 1)) return;
    memcpy(answer->text + answer->length, bytes, count);
    answer->length += count;
    answer->text[answer->length] = 0;
}

/* Runs a program to its end and keeps what it writes to one stream: 1 for its answer, 2 for its complaints. Returns the number with which it
   ended, or one of those above. */
static int run(char *const *arguments, int stream, Answer *answer) {
    char bytes[512];
    int ends[2], status;
    ssize_t count;
    pid_t child;
    memset(answer, 0, sizeof *answer);
    if (pipe(ends)) return NOT_STARTED;
    child = fork();
    if (!child) { close(ends[0]); become(arguments, ends[1], stream); }
    close(ends[1]);
    while (child > 0 && ((count = read(ends[0], bytes, sizeof bytes)) > 0 || (count < 0 && errno == EINTR))) /* A window that changes its size interrupts it. */
        if (count > 0) keep_answer(answer, bytes, (size_t)count);
    close(ends[0]);
    if (child < 0) return NOT_STARTED;
    while (waitpid(child, &status, 0) < 0) if (errno != EINTR) return BROKEN_OFF;
    if (!WIFEXITED(status)) return BROKEN_OFF;
    return WEXITSTATUS(status) == 127 ? NOT_STARTED : WEXITSTATUS(status);
}

/* The name behind "system default destination: ", or NULL. A printer with saved options has a slash and their name behind its own. */
static char *usual_name(Answer *answer) {
    char *name = answer->text ? strstr(answer->text, ": ") : NULL;
    if (name) { name += 2; name[strcspn(name, "/\n")] = 0; }
    return name;
}

void queues_free(void) {
    memory_free(name_list);
    memory_free(names);
    name_list = NULL;
    names = NULL;
    name_count = 0;
}

int queues_find(void) {
    static char *const list[] = {"lpstat", "-e", NULL}, *const usual[] = {"lpstat", "-d", NULL};
    Answer answer, usual_answer;
    char *name, *next;
    const char *first;
    size_t room = 0;
    queues_free();
    if (run(list, 1, &answer) || !answer.text) { memory_free(answer.text); return 0; }
    run(usual, 1, &usual_answer);
    first = usual_name(&usual_answer);
    name_list = answer.text;
    for (name = name_list; *name; name = next) {
        const size_t length = strcspn(name, "\n");
        next = name + length + (name[length] != 0);
        name[length] = 0;
        if (!length || length > MOST_QUEUE_NAME || !memory_grow((void **)&names, &room, (size_t)name_count + 1, sizeof *names)) continue;
        if (first && !strcmp(name, first)) { memmove(names + 1, names, (size_t)name_count * sizeof *names); names[0] = name; }
        else names[name_count] = name;
        ++name_count;
    }
    memory_free(usual_answer.text);
    return name_count;
}

const char *queue_name(int number) { return names[number]; }

/* CUPS calls a queue without a driver "Local Raw Printer" or the like. It passes on any file as it is. */
const char *queue_wants_bytes(const char *name) {
    char *const arguments[] = {"lpoptions", "-p", (char *)name, NULL};
    Answer answer;
    int is_raw;
    run(arguments, 1, &answer);
    is_raw = answer.text && strstr(answer.text, "Raw Printer") != NULL;
    memory_free(answer.text);
    return is_raw ? "It takes only its own codes. Choose its kind in Printer Setup." : NULL;
}

/* The file gets a folder of its own, which nobody else can open. */
int queue_file_begin(char *path, size_t room) {
    static const char folder[] = "/ep-XXXXXX", file[] = "/print";
    const char *place = getenv("TMPDIR");
    if (!place || *place != '/') place = "/tmp";
    if (strlen(place) + sizeof folder + sizeof file > room) return 0;
    strcpy(path, place);
    strcat(path, folder);
    if (!mkdtemp(path)) return 0;
    strcat(path, file);
    return 1;
}

void queue_file_end(const char *path) {
    char folder[260];
    const char *const end = strrchr(path, '/');
    remove(path);
    if (!end || (size_t)(end - path) >= sizeof folder) return;
    memcpy(folder, path, (size_t)(end - path));
    folder[end - path] = 0;
    rmdir(folder);
}

/* Hands a job to lp, once. Returns what is wrong, or NULL. lp has copied the file when it ends. */
static const char *send(char *const *arguments) {
    Answer complaint;
    const int result = run(arguments, 2, &complaint);
    const char *reason = complaint.text ? complaint.text : "";
    const size_t used = strlen(strcpy(problem_text, "The print system refused the job. Nothing was printed."));
    if (!strncmp(reason, "lp: ", 4)) reason += 4;
    if (*reason && *reason != '\n') {
        size_t length = strcspn(reason, "\n");
        if (length > sizeof problem_text - used - 2) length = sizeof problem_text - used - 2;
        problem_text[used] = '\n';
        memcpy(problem_text + used + 1, reason, length);
        problem_text[used + 1 + length] = 0;
    }
    memory_free(complaint.text);
    if (!result) return NULL;
    if (result == NOT_STARTED) return "The program lp, which prints on Linux, couldn't be started. Nothing was printed.";
    if (result == BROKEN_OFF) return "The program lp was broken off. Perhaps the printer has the job all the same.\nPlease look before you print again.";
    return problem_text;
}

/* The file is named once for each copy: not every queue repeats a job of bytes by itself. */
const char *queue_send_bytes(const char *name, const char *path, unsigned copies) {
    char *arguments[8 + MOST_COPIES] = {"lp", "-d", (char *)name, "-t", (char *)job_title, "-o", "raw"};
    unsigned copy;
    for (copy = 0; copy < copies && copy < MOST_COPIES; ++copy) arguments[7 + copy] = (char *)path;
    return send(arguments);
}

/* Writes a number in digits behind a text. */
static void add_number(char *text, unsigned number) {
    char digits[12];
    int count = 0;
    text += strlen(text);
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count) *text++ = digits[--count];
    *text = 0;
}

const char *queue_send_pdf(const char *name, const char *path, const QueueWishes *wishes) {
    char copies[12] = "", pages[26] = "";
    char *const arguments[] = {"lp", "-d", (char *)name, "-t", (char *)job_title, "-n", copies, "-P", pages, (char *)path, NULL};
    add_number(copies, wishes->copies);
    add_number(pages, wishes->first);
    strcat(pages, "-");
    add_number(pages, wishes->last);
    return send(arguments);
}
