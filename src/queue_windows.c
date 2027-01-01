/* Windows queues draw the same twip places as the PDF writer, without asking a driver to lay out the letters. */
#include <windows.h>
#include <winspool.h>
#include "queue.h"
#include "page_list.h"
#include "print_strokes.h"
#include "picture_image.h"
#include "printer.h"
#include "memory.h"
#include "files.h"
#include <errno.h>
#include <limits.h>

static const char queue_no_memory[] = "There isn't enough memory for that.";
static const char queue_cannot_draw[] = "Windows couldn't finish this print job. Check the printer before trying again.";
static char **queue_names;
static int queue_count;
enum { QUEUE_FONTS = 16, QUEUE_BASELINE = 185, QUEUE_PATH = 260, QUEUE_STRIP_ROWS = 16 };

/* Release names together so none of the pointers outlive an enumeration. */
void queues_free(void) {
    int number;
    for (number = 0; number < queue_count; ++number) memory_free(queue_names[number]);
    memory_free(queue_names);
    queue_names = NULL;
    queue_count = 0;
}

/* Return only names that the current enumeration owns. */
const char *queue_name(int number) {
    return number >= 0 && number < queue_count ? queue_names[number] : NULL;
}

/* Keep the default first without disturbing the order of the remaining system entries. */
int queues_find(void) {
    BYTE *buffer = NULL;
    DWORD needed = 0, room = 0, returned = 0, number, attempt;
    wchar_t *usual = NULL;
    DWORD usual_room = 0;
    int complete = 0;
    queues_free();
    for (attempt = 0; attempt < 4; ++attempt) {
        if (EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, NULL, 4, buffer, room, &needed, &returned)) {
            complete = 1;
            break;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !needed) break;
        memory_free(buffer);
        buffer = memory_resize(NULL, needed);
        if (!buffer) break;
        room = needed;
    }
    if (!complete || !returned || (size_t)returned > (size_t)INT_MAX / sizeof *queue_names) goto done;
    queue_names = memory_resize(NULL, (size_t)returned * sizeof *queue_names);
    if (!queue_names) goto done;
    GetDefaultPrinterW(NULL, &usual_room);
    for (attempt = 0; usual_room && attempt < 3; ++attempt) {
        DWORD available = usual_room;
        memory_free(usual);
        usual = memory_resize(NULL, (size_t)available * sizeof *usual);
        if (!usual) goto failed;
        if (GetDefaultPrinterW(usual, &usual_room)) break;
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) { memory_free(usual); usual = NULL; break; }
    }
    if (attempt == 3) { memory_free(usual); usual = NULL; }
    for (number = 0; number < returned; ++number) {
        const PRINTER_INFO_4W *entry = (const PRINTER_INFO_4W *)buffer + number;
        char *name;
        if (!entry->pPrinterName) continue;
        name = windows_utf8(entry->pPrinterName);
        if (!name) goto failed;
        if (strlen(name) > MOST_QUEUE_NAME) { memory_free(name); continue; }
        if (usual && CompareStringOrdinal(entry->pPrinterName, -1, usual, -1, TRUE) == CSTR_EQUAL) {
            memmove(queue_names + 1, queue_names, (size_t)queue_count * sizeof *queue_names);
            queue_names[0] = name;
        } else queue_names[queue_count] = name;
        ++queue_count;
    }
    goto done;
failed:
    queues_free();
done:
    memory_free(usual);
    memory_free(buffer);
    return queue_count;
}

/* Every Windows queue has a driver which can accept drawn pages. */
const char *queue_wants_bytes(const char *name) { (void)name; return NULL; }

/* Reserve A00: the helper spells hundreds as a character, and store.c only uses 000 through 999. */
int queue_file_begin(char *path, size_t room) {
    int file;
    if (!room) return 0;
    windows_scratch_name(path, room, 1700);
    if (!*path) return 0;
    file = open(path, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, 0600);
    if (file < 0) { *path = 0; return 0; }
    if (close(file)) { remove(path); *path = 0; return 0; }
    return 1;
}

/* A failed job must leave no document in the temporary folder. */
void queue_file_end(const char *path) { if (path && *path) remove(path); }

/* Send each requested copy in the same RAW job; a short write advances only by what Windows took. */
const char *queue_send_bytes(const char *name, const char *path, unsigned copies) {
    static const char cannot_open[] = "Windows couldn't open this printer. Nothing was printed.";
    static const char cannot_read[] = "The print file couldn't be read. Check the disk before trying again.";
    const char *problem = NULL;
    wchar_t *wide = windows_wide(name);
    HANDLE printer = NULL;
    DOC_INFO_1W information = {L"Electric Platen", NULL, L"RAW"};
    BYTE bytes[4096];
    unsigned copy;
    int file = -1, count;
    if (!wide) return errno == ENOMEM ? queue_no_memory : cannot_open;
    if (!copies) { memory_free(wide); return NULL; }
    file = open(path, O_RDONLY | O_BINARY);
    if (file < 0) { problem = cannot_read; goto done; }
    if (!OpenPrinterW(wide, &printer, NULL)) { problem = cannot_open; goto done; }
    if (!StartDocPrinterW(printer, 1, (BYTE *)&information) || !StartPagePrinter(printer)) {
        problem = queue_cannot_draw;
        goto done;
    }
    for (copy = 0; copy < copies && !problem; ++copy) {
        if (lseek(file, 0, SEEK_SET) < 0) { problem = cannot_read; break; }
        while ((count = (int)read(file, bytes, sizeof bytes)) > 0) {
            DWORD sent = 0;
            while (sent < (DWORD)count) {
                DWORD taken = 0;
                if (!WritePrinter(printer, bytes + sent, (DWORD)count - sent, &taken) || !taken || taken > (DWORD)count - sent) {
                    problem = queue_cannot_draw;
                    break;
                }
                sent += taken;
            }
            if (problem) break;
        }
        if (count < 0) problem = cannot_read;
    }
    if (close(file)) problem = cannot_read;
    file = -1;
    if (!problem && !EndPagePrinter(printer)) problem = queue_cannot_draw;
    if (!problem && !EndDocPrinter(printer)) problem = queue_cannot_draw;
done:
    if (file >= 0 && close(file) && !problem) problem = cannot_read;
    if (printer) {
        if (problem && !AbortPrinter(printer)) problem = queue_cannot_draw;
        if (!ClosePrinter(printer)) problem = queue_cannot_draw;
    }
    memory_free(wide);
    return problem;
}

/* A small cache keeps frequent font changes from allocating a GDI object for each run. */
typedef struct {
    HFONT object;                   /* Owned until it has been deselected. */
    int family;                     /* The description chooses the Windows font family. */
    PrintLook look;                 /* Size, bold and italic identify an entry. */
} QueueFont;

/* The rows of a picture arrive separately, but their scale belongs to the whole picture. */
typedef struct {
    char name[82];                  /* A private copy survives page_list_play's callback. */
    int32_t left, top;              /* The full picture's origin, even above this page. */
    int32_t width, height;          /* The full scale prevents seams between strips. */
    int32_t from, until;            /* Only this interval covers the box on this page. */
    int present;                   /* Distinguishes an empty accumulator from its first row. */
} QueuePicture;

/* All rendering state belongs to one page so the bitmap check uses precisely the printer's drawing code. */
typedef struct {
    HDC device;                    /* Borrowed; the caller owns its lifetime. */
    int across_dpi, down_dpi;       /* Independent device resolutions avoid assuming square dots. */
    int across_offset, down_offset; /* Paper origins include the driver's unprintable margins. */
    const QueueWishes *wishes;      /* Picture lookup and cancellation remain with the caller. */
    const char *problem;           /* The first failing operation stops subsequent drawing. */
    int stopped;                   /* Cancellation is separate from an output failure. */
    QueueFont fonts[QUEUE_FONTS];   /* Bounded cache; no object per letter or paragraph. */
    unsigned next_font;            /* Round-robin replacement keeps the cache simple. */
    HGDIOBJ original_font;          /* Restored before removing any cached font. */
    unsigned gray;                 /* Fill rectangles without changing text's black color. */
    QueuePicture picture;          /* Collect the contiguous rows of one linked picture. */
} QueuePage;

/* Round each horizontal place independently so a line never accumulates rounding errors. */
static int queue_across(const QueuePage *page, int32_t place) {
    return MulDiv(place, page->across_dpi, 1440) - page->across_offset;
}

/* Convert vertical paper positions independently of the horizontal resolution. */
static int queue_down(const QueuePage *page, int32_t place) {
    return MulDiv(place, page->down_dpi, 1440) - page->down_offset;
}

/* Latch a stop request, since some callers consume a key when they answer it. */
static int queue_page_stops(QueuePage *page) {
    if (!page->stopped && page->wishes->must_stop && page->wishes->must_stop()) page->stopped = 1;
    return page->stopped || page->problem != NULL;
}

/* Fill even a sub-dot rule with one dot, using twip edges rather than a mapping mode. */
static void queue_area(void *context, int32_t left, int32_t top, int32_t right, int32_t bottom) {
    QueuePage *page = context;
    RECT area;
    HBRUSH brush;
    unsigned light;
    if (page->problem || page->stopped || right <= left || bottom <= top) return;
    area.left = queue_across(page, left);
    area.right = queue_across(page, right);
    area.top = queue_down(page, top);
    area.bottom = queue_down(page, bottom);
    if (area.right <= area.left) area.right = area.left + 1;
    if (area.bottom <= area.top) area.bottom = area.top + 1;
    light = (100 - page->gray) * 255 / 100;
    brush = CreateSolidBrush(RGB(light, light, light));
    if (!brush) { page->problem = queue_cannot_draw; return; }
    if (!FillRect(page->device, &area, brush)) page->problem = queue_cannot_draw;
    if (!DeleteObject(brush)) page->problem = queue_cannot_draw;
}

/* Shades precede text and restore black for rules and drawn letters. */
static void queue_shade(void *context, const PrintShade *shade) {
    QueuePage *page = context;
    page->gray = shade->percent > 100 ? 100 : shade->percent;
    queue_area(page, shade->left, shade->top, shade->left + shade->width, shade->top + shade->height);
    page->gray = 100;
}

/* Use the description's widths, including explicitly spaced runs, never GDI's font measurements. */
static int queue_width_of(const PrintRun *run, int number) {
    return run->advance ? run->advance :
        printer_letter_width(run->look.font, run->look.bold, run->look.italic, run->look.half_points, run->letters[number]);
}

/* Select a cached Windows font; evict only after returning to the borrowed original font. */
static int queue_select_font(QueuePage *page, const PrintRun *run) {
    static const wchar_t *const faces[] = {L"Courier New", L"Arial", L"Times New Roman"};
    const int family = run->advance ? SHAPE_MONO : printer_font_shape(run->look.font);
    unsigned number;
    QueueFont *font;
    HGDIOBJ previous;
    for (number = 0; number < QUEUE_FONTS; ++number) {
        font = &page->fonts[number];
        if (font->object && font->family == family && font->look.half_points == run->look.half_points &&
            font->look.bold == run->look.bold && font->look.italic == run->look.italic) break;
    }
    if (number == QUEUE_FONTS) {
        font = &page->fonts[page->next_font++ % QUEUE_FONTS];
        if (font->object) {
            previous = SelectObject(page->device, page->original_font);
            if (!previous || previous == HGDI_ERROR || !DeleteObject(font->object)) goto failed;
            font->object = NULL;
        }
        font->object = CreateFontW(-MulDiv(run->look.half_points, page->down_dpi, 144), 0, 0, 0,
            run->look.bold ? FW_BOLD : FW_NORMAL, run->look.italic, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, faces[family]);
        if (!font->object) goto failed;
        font->family = family;
        font->look = run->look;
    } else font = &page->fonts[number];
    previous = SelectObject(page->device, font->object);
    if (!previous || previous == HGDI_ERROR) goto failed;
    return 1;
failed:
    page->problem = queue_cannot_draw;
    return 0;
}

/* These are precisely the non-font shapes in the PDF writer; other Unicode letters remain text. */
static int queue_is_drawn(uint16_t letter) {
    return is_stroke(letter) || letter == 0x2580 || letter == 0x2584 || letter == 0x2588 || letter == 0x258C ||
        (letter >= 0x2590 && letter <= 0x2593) || letter == 0x25A0 || letter == 0x2017 || letter == 0x2310 ||
        (letter >= 0x2552 && letter <= 0x256C);
}

/* Match PDF's blocks, shades and mixed single/double boxes in the original twip coordinates. */
static void queue_drawn_letter(QueuePage *page, uint16_t letter, int32_t left, int32_t top, int32_t width) {
    static const uint8_t mixed[] = {
        0x00, 0x00, 0x21, 0x12, 0x00, 0x81, 0x42, 0x00, 0x24, 0x18, 0x00, 0x84, 0x48, 0x00, 0x25,
        0x1A, 0x00, 0x85, 0x4A, 0x00, 0x00, 0x52, 0xA2, 0x00, 0x58, 0xA8, 0x00, 0x5A, 0xAA
    };
    const int32_t right = left + width, bottom = top + PRINT_ROW, middle = left + width / 2, center = top + PRINT_ROW / 2;
    if (letter >= 0x2591 && letter <= 0x2593) {
        page->gray = (letter - 0x2590u) * 25u;
        queue_area(page, left, top, right, bottom);
        page->gray = 100;
    } else if (letter == 0x2580) queue_area(page, left, top, right, center);
    else if (letter == 0x2584) queue_area(page, left, center, right, bottom);
    else if (letter == 0x2588) queue_area(page, left, top, right, bottom);
    else if (letter == 0x258C) queue_area(page, left, top, middle, bottom);
    else if (letter == 0x2590) queue_area(page, middle, top, right, bottom);
    else if (letter == 0x25A0) queue_area(page, left + width / 5, center - width * 3 / 10, right - width / 5, center + width * 3 / 10);
    else if (letter == 0x2017) {
        queue_area(page, left, top + 205, right, top + 215);
        queue_area(page, left, top + 225, right, top + 235);
    } else if (letter == 0x2310) {
        queue_area(page, left + 20, center, right - 20, center + 12);
        queue_area(page, left + 20, center, left + 32, center + 40);
    } else if (letter >= 0x2552 && letter <= 0x256C) {
        const unsigned ways = mixed[letter - 0x2550];
        const int sideways = (ways >> 6 | (ways >> 4 & 3)) & 2 ? 15 : 0;
        const int upright = (ways >> 2 | ways) & 2 ? 15 : 0;
        int side;
        for (side = -1; side <= 1; side += 2) {
            const int32_t row = center + side * sideways, column = middle + side * upright;
            queue_area(page, ways >> 6 ? left : middle - upright - 5, row - 5,
                       ways >> 4 & 3 ? right : middle + upright + 5, row + 5);
            queue_area(page, column - 5, ways >> 2 & 3 ? top : center - sideways - 5,
                       column + 5, ways & 3 ? bottom : center + sideways + 5);
        }
    }
}

/* Rules follow the same size and baseline calculations as PDF text. */
static void queue_lines(QueuePage *page, const PrintRun *run, int32_t foot) {
    const int32_t size = run->look.half_points * 10L;
    const int32_t thick = size / (run->look.bold ? 11 : 16) > 1 ? size / (run->look.bold ? 11 : 16) : 1;
    const int32_t right = run->left + run->width, under = foot + (size / 10 > 1 ? size / 10 : 1), through = foot - size / 4;
    if (run->look.underlines) queue_area(page, run->left, under, right, under + thick);
    if (run->look.underlines > 1) queue_area(page, run->left, under + 2 * thick, right, under + 3 * thick);
    if (run->look.strike) queue_area(page, run->left, through, right, through + thick);
}

/* Draw text with explicit distances between rounded places, splitting only at the shapes which PDF draws itself. */
static void queue_run(void *context, const PrintRun *run) {
    QueuePage *page = context;
    const StrokePlace whole = {0, 0, 1, 1};
    const int32_t foot = run->top + QUEUE_BASELINE - run->look.baseline * 10;
    int32_t left = run->left;
    int number = 0;
    if (queue_page_stops(page)) return;
    if (run->advance && run->count && is_stroke(run->letters[0])) {
        strokes_paint(run, &whole, queue_area, page);
        return;
    }
    while (number < run->count && !page->problem) {
        const uint16_t letter = run->letters[number];
        if (queue_is_drawn(letter)) {
            const int width = queue_width_of(run, number);
            if (is_stroke(letter)) {
                PrintRun one = *run;
                one.left = left;
                one.width = one.advance = width;
                one.letters = &letter;
                one.count = 1;
                strokes_paint(&one, &whole, queue_area, page);
            } else queue_drawn_letter(page, letter, left, run->top, width);
            left += width;
            ++number;
        } else {
            WCHAR letters[MOST_RUN_LETTERS];
            int distances[MOST_RUN_LETTERS], count = 0;
            const int start = queue_across(page, left);
            while (number < run->count && count < MOST_RUN_LETTERS && !queue_is_drawn(run->letters[number])) {
                const int before = queue_across(page, left);
                letters[count] = run->letters[number];
                left += queue_width_of(run, number++);
                distances[count++] = queue_across(page, left) - before;
            }
            if (!queue_select_font(page, run)) break;
            if (!ExtTextOutW(page->device, start, queue_down(page, foot), 0, NULL, letters, (UINT)count, distances))
                page->problem = queue_cannot_draw;
        }
    }
    queue_lines(page, run, foot);
}

/* Draw a collected picture in bounded top-down BGR strips; white substitutes for a damaged source row. */
static void queue_show_picture(QueuePage *page) {
    QueuePicture *shown = &page->picture;
    PictureImage *image = NULL;
    BYTE *strip = NULL;
    BITMAPINFO information;
    char path[QUEUE_PATH];
    int width, height, row, saved = 0;
    size_t stride;
    if (!shown->present) return;
    shown->present = 0;
    if (queue_page_stops(page) || !page->wishes->find_picture ||
        !page->wishes->find_picture(page->wishes->context, shown->name, path, sizeof path)) return;
    image = picture_image_open(path);
    if (!image) return; /* As in the PDF writer, a missing picture leaves its box. */
    width = picture_image_width(image);
    height = picture_image_height(image);
    if (width < 1 || height < 1 || (size_t)width > (SIZE_MAX - 3) / 3) { page->problem = queue_cannot_draw; goto done; }
    stride = ((size_t)width * 3 + 3) & ~(size_t)3;
    if (stride > SIZE_MAX / QUEUE_STRIP_ROWS) { page->problem = queue_no_memory; goto done; }
    strip = memory_resize(NULL, stride * QUEUE_STRIP_ROWS);
    if (!strip) { page->problem = queue_no_memory; goto done; }
    saved = SaveDC(page->device);
    if (!saved) { page->problem = queue_cannot_draw; goto done; }
    if (IntersectClipRect(page->device, queue_across(page, shown->left), queue_down(page, shown->from),
        queue_across(page, shown->left + shown->width), queue_down(page, shown->until)) == ERROR) {
        page->problem = queue_cannot_draw;
        goto done;
    }
    memset(&information, 0, sizeof information);
    information.bmiHeader.biSize = sizeof information.bmiHeader;
    information.bmiHeader.biWidth = width;
    information.bmiHeader.biPlanes = 1;
    information.bmiHeader.biBitCount = 24;
    information.bmiHeader.biCompression = BI_RGB;
    for (row = 0; row < height && !queue_page_stops(page); row += QUEUE_STRIP_ROWS) {
        const int rows = height - row < QUEUE_STRIP_ROWS ? height - row : QUEUE_STRIP_ROWS;
        const int32_t from = shown->top + (int32_t)((int64_t)shown->height * row / height);
        const int32_t until = shown->top + (int32_t)((int64_t)shown->height * (row + rows) / height);
        const int top = queue_down(page, from), bottom = queue_down(page, until);
        int part, column, result;
        if (until <= shown->from || from >= shown->until || bottom <= top) continue;
        memset(strip, 255, stride * (size_t)rows);
        for (part = 0; part < rows; ++part) {
            const uint32_t *dots = picture_image_row(image, row + part);
            BYTE *destination = strip + (size_t)part * stride;
            for (column = 0; dots && column < width; ++column) {
                const uint32_t color = dots[column];
                destination[column * 3] = (BYTE)color;
                destination[column * 3 + 1] = (BYTE)(color >> 8);
                destination[column * 3 + 2] = (BYTE)(color >> 16);
            }
        }
        information.bmiHeader.biHeight = -rows;
        result = StretchDIBits(page->device, queue_across(page, shown->left), top,
            queue_across(page, shown->left + shown->width) - queue_across(page, shown->left), bottom - top,
            0, 0, width, rows, strip, &information, DIB_RGB_COLORS, SRCCOPY);
        if (!result || result == (int)GDI_ERROR) page->problem = queue_cannot_draw;
    }
done:
    if (saved && !RestoreDC(page->device, saved)) page->problem = queue_cannot_draw;
    memory_free(strip);
    picture_image_close(image);
}

/* Join contiguous rows only when they name the same picture in the same whole-picture position. */
static void queue_take_picture(void *context, const PrintPicture *picture) {
    QueuePage *page = context;
    QueuePicture *shown = &page->picture;
    const int32_t top = picture->top - (int32_t)picture->part * PRINT_ROW;
    if (page->problem || page->stopped) return;
    if (shown->present && (strcmp(shown->name, picture->name) || shown->left != picture->left || shown->top != top ||
        shown->width != picture->width || shown->height != (int32_t)picture->parts * PRINT_ROW || shown->until != picture->top))
        queue_show_picture(page);
    if (page->problem || page->stopped) return;
    if (!shown->present) {
        if (strlen(picture->name) >= sizeof shown->name) return;
        strcpy(shown->name, picture->name);
        shown->left = picture->left;
        shown->top = top;
        shown->width = picture->width;
        shown->height = (int32_t)picture->parts * PRINT_ROW;
        shown->from = picture->top;
        shown->present = 1;
    }
    shown->until = picture->top + PRINT_ROW;
}

/* Render one page into any ordinary device context; the test supplies a bitmap and zero physical offsets. */
static const char *queue_draw_page(PrintPages *pages, unsigned number, HDC device, int across_dpi, int down_dpi,
                                  int across_offset, int down_offset, const QueueWishes *wishes, int *was_stopped) {
    QueuePage page;
    PageList list;
    PrintOutput output;
    int saved;
    unsigned font;
    memset(&page, 0, sizeof page);
    memset(&list, 0, sizeof list);
    memset(&output, 0, sizeof output);
    page.device = device;
    page.across_dpi = across_dpi;
    page.down_dpi = down_dpi;
    page.across_offset = across_offset;
    page.down_offset = down_offset;
    page.wishes = wishes;
    page.gray = 100;
    page.original_font = GetCurrentObject(device, OBJ_FONT);
    saved = SaveDC(device);
    if (!saved || !page.original_font || across_dpi <= 0 || down_dpi <= 0) page.problem = queue_cannot_draw;
    if (!page.problem && (SetTextAlign(device, TA_BASELINE | TA_LEFT) == GDI_ERROR ||
        !SetBkMode(device, TRANSPARENT) || SetTextColor(device, RGB(0, 0, 0)) == CLR_INVALID)) page.problem = queue_cannot_draw;
    if (!page.problem && !queue_page_stops(&page)) {
        if (!page_list_record(&list, pages, number, 0, 0)) page.problem = queue_cannot_draw;
        if (list.has_failed || print_failed(pages)) page.problem = queue_no_memory;
        if (print_stopped(pages)) page.stopped = 1;
        output.context = &page;
        if (!page.problem && !page.stopped) {
            output.shade = queue_shade;
            page_list_play(&list, &output);
            output.shade = NULL;
            output.run = queue_run;
            page_list_play(&list, &output);
            output.run = NULL;
            output.picture = queue_take_picture;
            page_list_play(&list, &output);
            queue_show_picture(&page);
            queue_page_stops(&page);
        }
    }
    page_list_free(&list);
    if (saved && !RestoreDC(device, saved)) page.problem = queue_cannot_draw;
    /* RestoreDC normally deselects every cached font; try the borrowed original as well if restoration failed. */
    if (GetCurrentObject(device, OBJ_FONT) != page.original_font) {
        HGDIOBJ previous = SelectObject(device, page.original_font);
        if (!previous || previous == HGDI_ERROR) page.problem = queue_cannot_draw;
    }
    for (font = 0; font < QUEUE_FONTS; ++font) if (page.fonts[font].object) {
        if (GetCurrentObject(device, OBJ_FONT) == page.fonts[font].object || !DeleteObject(page.fonts[font].object))
            page.problem = queue_cannot_draw;
    }
    if (page.stopped) *was_stopped = 1;
    return page.problem;
}

/* Match the five standard upright sheets, allowing the small rounding differences of stored Word dimensions. */
static short queue_paper_number(int32_t width, int32_t height) {
    static const struct {
        int32_t width, height;      /* Upright twips keep orientation separate from paper identity. */
        short number;              /* Windows' standard number avoids custom-size driver restrictions. */
    } papers[] = {{12240, 15840, DMPAPER_LETTER}, {12240, 20160, DMPAPER_LEGAL}, {11906, 16838, DMPAPER_A4},
                  {8391, 11906, DMPAPER_A5}, {10440, 15120, DMPAPER_EXECUTIVE}};
    unsigned number;
    for (number = 0; number < sizeof papers / sizeof *papers; ++number)
        if (width >= papers[number].width - 30 && width <= papers[number].width + 30 &&
            height >= papers[number].height - 30 && height <= papers[number].height + 30) return papers[number].number;
    return 0;
}

/* Ask the driver to merge the requested paper; refusal simply restores the printer's usual settings. */
static void queue_paper_mode(HANDLE printer, wchar_t *name, DEVMODEW *mode, const DEVMODEW *usual, size_t bytes,
                             int32_t width, int32_t height) {
    const int landscape = width > height;
    const int32_t upright_width = landscape ? height : width, upright_height = landscape ? width : height;
    const short paper = queue_paper_number(upright_width, upright_height);
    memcpy(mode, usual, bytes);
    mode->dmFields |= DM_ORIENTATION | DM_COPIES;
    mode->dmCopies = 1;
    mode->dmOrientation = landscape ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    if (paper) {
        mode->dmFields &= ~(DM_PAPERWIDTH | DM_PAPERLENGTH);
        mode->dmFields |= DM_PAPERSIZE;
        mode->dmPaperSize = paper;
    } else {
        mode->dmFields &= ~DM_PAPERSIZE;
        mode->dmPaperSize = 0;
        mode->dmFields |= DM_PAPERWIDTH | DM_PAPERLENGTH;
        mode->dmPaperWidth = (short)MulDiv(upright_width, 254, 1440);
        mode->dmPaperLength = (short)MulDiv(upright_height, 254, 1440);
    }
    if (DocumentPropertiesW(NULL, printer, name, mode, mode, DM_IN_BUFFER | DM_OUT_BUFFER) != IDOK) memcpy(mode, usual, bytes);
    mode->dmFields |= DM_COPIES;
    mode->dmCopies = 1;
}

/* The Save As dialog of a file printer reports cancellation through these two Win32 errors. */
static int queue_cancelled(DWORD error) { return error == ERROR_CANCELLED || error == ERROR_PRINT_CANCELLED; }

/* Draw collated copies in one document, changing paper only between pages, never retrying a submitted job. */
const char *queue_draw(PrintPages *pages, const char *name, const QueueWishes *wishes, int *was_stopped) {
    static const char cannot_open[] = "Windows couldn't open this printer. Nothing was printed.";
    wchar_t *wide = windows_wide(name);
    HANDLE printer = NULL;
    HDC device = NULL;
    DEVMODEW *usual = NULL, *mode = NULL;
    LONG bytes;
    DOCINFOW information;
    const char *problem = NULL;
    unsigned copy, number;
    int active = 0;
    int32_t previous_width = 0, previous_height = 0;
    *was_stopped = 0;
    if (!wide) return errno == ENOMEM ? queue_no_memory : cannot_open;
    if (!wishes->copies || wishes->first > wishes->last || !wishes->first) goto done;
    if (!OpenPrinterW(wide, &printer, NULL)) { problem = cannot_open; goto done; }
    bytes = DocumentPropertiesW(NULL, printer, wide, NULL, NULL, 0);
    if (bytes < (LONG)sizeof *mode) { problem = cannot_open; goto done; }
    usual = memory_resize(NULL, (size_t)bytes);
    mode = memory_resize(NULL, (size_t)bytes);
    if (!usual || !mode) { problem = queue_no_memory; goto done; }
    if (DocumentPropertiesW(NULL, printer, wide, usual, NULL, DM_OUT_BUFFER) != IDOK) { problem = cannot_open; goto done; }
    usual->dmFields |= DM_COPIES;
    usual->dmCopies = 1;
    {
        int32_t width, height;
        if (!print_paper(pages, wishes->first - 1, &width, &height)) {
            if (print_stopped(pages)) *was_stopped = 1;
            else problem = print_failed(pages) ? queue_no_memory : queue_cannot_draw;
            goto done;
        }
        queue_paper_mode(printer, wide, mode, usual, (size_t)bytes, width, height);
        device = CreateDCW(L"WINSPOOL", wide, NULL, mode);
        if (!device) device = CreateDCW(L"WINSPOOL", wide, NULL, usual);
        if (!device) { problem = cannot_open; goto done; }
        previous_width = width;
        previous_height = height;
    }
    memset(&information, 0, sizeof information);
    information.cbSize = sizeof information;
    information.lpszDocName = L"Electric Platen";
    SetLastError(ERROR_SUCCESS);
    if (StartDocW(device, &information) <= 0) {
        if (queue_cancelled(GetLastError())) *was_stopped = 1;
        else problem = queue_cannot_draw;
        goto done;
    }
    active = 1;
    for (copy = 0; copy < wishes->copies && !problem && !*was_stopped; ++copy) {
        for (number = wishes->first; ; ++number) {
            int32_t width, height;
            HDC reset;
            if ((wishes->must_stop && wishes->must_stop()) || (wishes->begin_page && wishes->begin_page(number))) {
                *was_stopped = 1;
                break;
            }
            if (!print_paper(pages, number - 1, &width, &height)) {
                if (print_stopped(pages)) *was_stopped = 1;
                else problem = print_failed(pages) ? queue_no_memory : queue_cannot_draw;
                break;
            }
            if (width != previous_width || height != previous_height) {
                queue_paper_mode(printer, wide, mode, usual, (size_t)bytes, width, height);
                reset = ResetDCW(device, mode);
                if (!reset) reset = ResetDCW(device, usual);
                if (!reset) { problem = queue_cannot_draw; break; }
                device = reset;
                previous_width = width;
                previous_height = height;
            }
            if (StartPage(device) <= 0) { problem = queue_cannot_draw; break; }
            problem = queue_draw_page(pages, number - 1, device, GetDeviceCaps(device, LOGPIXELSX), GetDeviceCaps(device, LOGPIXELSY),
                GetDeviceCaps(device, PHYSICALOFFSETX), GetDeviceCaps(device, PHYSICALOFFSETY), wishes, was_stopped);
            if (problem || *was_stopped) break;
            if (EndPage(device) <= 0) { problem = queue_cannot_draw; break; }
            if (number == wishes->last) break;
        }
    }
    if (!problem && !*was_stopped) {
        SetLastError(ERROR_SUCCESS);
        if (EndDoc(device) <= 0) {
            if (queue_cancelled(GetLastError())) *was_stopped = 1;
            else problem = queue_cannot_draw;
        } else active = 0;
    }
done:
    if (print_failed(pages)) problem = queue_no_memory;
    /* A cancelled file-printer dialog may already have discarded the job; keep cancellation distinct from failure. */
    if (active && AbortDoc(device) <= 0 && !problem && !*was_stopped) problem = queue_cannot_draw;
    if (device && !DeleteDC(device)) problem = queue_cannot_draw;
    if (printer && !ClosePrinter(printer)) problem = queue_cannot_draw;
    memory_free(mode);
    memory_free(usual);
    memory_free(wide);
    return problem;
}
