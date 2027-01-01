/* Prints pages with real fonts on the printers of Linux and Windows, and lists those for the Print box. */
#include "queue_print.h"
#include "memory.h"
#include "pdf_file.h"
#include "picture_file.h"
#include "printer.h"
#include "progress.h"
#include <string.h>

static const char **places; /* The list for the box. */
static unsigned pages_begun; /* Of this job, through all its copies. */

void queue_places_free(void) {
    memory_free(places);
    places = NULL;
    queues_free();
}

const char *const *queue_places(const char *last) {
    int count, number;
    queue_places_free();
    count = queues_find();
    if (count) places = memory_resize(NULL, ((size_t)count + 2) * sizeof *places);
    if (!places) { queues_free(); return NULL; }
    for (number = 0; number < count; ++number) places[number] = queue_name(number);
    places[count] = last;
    places[count + 1] = NULL;
    return places;
}

int queue_find(const char *name) {
    int number;
    if (places) for (number = 0; places[number + 1]; ++number) if (!strcmp(places[number], name)) return number + 1;
    return -1;
}

const char *queue_use_fonts(const char *before) {
    const char *problem;
    printer_breaks(0);
    problem = printer_choose(!strcmp(before, "PDF.EPF") ? before : "pdf.epf"); /* The same name, so that pages worked out ahead still hold. */
    return problem ? problem : printer_breaks(1);
}

/* Finds a linked picture. */
static int find_picture(void *context, const char *name, char *path, size_t room) {
    const Window *window = context;
    return picture_find(name, window->path, path, room);
}

/* Says which page begins, counted through all copies. */
static int begin_page(unsigned page) { (void)page; return progress_page(++pages_begun); }

/* Finds out which pages are wanted, before anything is sent. Returns a TEXT_ result. */
static int choose_pages(PrintPages *pages, const TextWishes *wishes, QueueWishes *job) {
    int is_found = text_pages_range(pages, wishes, &job->first, &job->last);
    while (is_found && !print_stopped(pages) && !print_failed(pages) && !print_count_on(pages)) {}
    if (print_failed(pages)) return TEXT_NO_MEMORY;
    if (!is_found || print_stopped(pages)) return TEXT_STOPPED;
    if (!job->last || job->last > print_known(pages)) job->last = print_known(pages);
    return job->first > job->last ? TEXT_NO_SUCH_PAGE : TEXT_WRITTEN;
}

int queue_print_pages(Window *window, PrintPages *pages, const TextWishes *wishes, const char *name, const char *path, unsigned copies,
                      const char **problem) {
    QueueWishes job;
    int was_stopped = 0, result;
    *problem = NULL;
    memset(&job, 0, sizeof job);
    progress_begin("Print", 0);
    result = choose_pages(pages, wishes, &job);
    if (result != TEXT_WRITTEN) return result;
    job.copies = copies;
    job.context = window;
    job.find_picture = find_picture;
    job.begin_page = begin_page;
    job.must_stop = wishes->must_stop;
    pages_begun = 0;
#ifdef _WIN32
    (void)path;
    progress_begin("Print", (job.last - job.first + 1) * copies);
    *problem = queue_draw(pages, name, &job, &was_stopped);
#else
    {
        PdfWishes file;
        file.title = file_name(window->path);
        file.context = window;
        file.find_picture = find_picture;
        file.begin_page = begin_page;
        file.must_stop = wishes->must_stop;
        progress_begin("Print", print_known(pages));
        *problem = pdf_write(pages, path, &file, &was_stopped);
        if (!*problem && !was_stopped) *problem = queue_send_pdf(name, path, &job);
    }
#endif
    return was_stopped ? TEXT_STOPPED : TEXT_WRITTEN;
}
