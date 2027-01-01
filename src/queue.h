#ifndef EP_QUEUE_H
#define EP_QUEUE_H
/* The printers of Linux and Windows, which the system keeps in queues: queue_linux.c and queue_windows.c. DOS has none; queue_print.h sees to that.
   A problem is a text for the user, good until the next call of any of these. It says whether something may print all the same. Nothing is ever sent a second time. */
#include "print_pages.h"

int queues_find(void);                 /* Asks the system anew. Returns how many there are. */
const char *queue_name(int number);    /* From 0; the usual printer is the first. In UTF-8, with at most MOST_QUEUE_NAME bytes. Good until queues_free(). */
void queues_free(void);
enum { MOST_QUEUE_NAME = 180 };        /* As many as a field of a box can hold. */

/* NULL, or why this printer can't take drawn pages: it may want only bytes that it knows itself, and would print a PDF file as pages of nonsense. */
const char *queue_wants_bytes(const char *name);

/* A name for a file that only this user can read, for what is to be printed. Returns 0 if there is no room for one. Remove it in any case. */
int queue_file_begin(char *path, size_t room);
void queue_file_end(const char *path);

/* Sends the bytes of a file to a printer as they are, as one job with this many copies. */
const char *queue_send_bytes(const char *name, const char *path, unsigned copies);

/* Prints pages with real fonts, lines and pictures. */
typedef struct {
    unsigned first, last;              /* Counted from 1. These pages exist. */
    unsigned copies;
    void *context;                     /* These four are as in PdfWishes, but begin_page() gets the number of the page in the document. */
    int (*find_picture)(void *context, const char *name, char *path, size_t room);
    int (*begin_page)(unsigned page);
    int (*must_stop)(void);
} QueueWishes;
#ifdef _WIN32
/* Draws them with the system's own fonts. `*was_stopped` is 1 if the user gave up; then the job is taken back. */
const char *queue_draw(PrintPages *pages, const char *name, const QueueWishes *wishes, int *was_stopped);
#else
/* Sends them from a PDF file with the whole document. */
const char *queue_send_pdf(const char *name, const char *path, const QueueWishes *wishes);
#endif
#endif
