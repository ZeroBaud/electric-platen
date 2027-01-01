/* Exercise the Windows page renderer on a bitmap, without enumerating or opening a printer. */
#include "../src/queue_windows.c"
#include "../src/formats.h"
#include "../src/picture_file.h"
#include "../src/store.h"
#include "../src/text_file.h"
#include <stdio.h>
#include <stdlib.h>

/* Resolve links by the same document-relative rules that the editor uses. */
static int queue_check_picture(void *context, const char *name, char *path, size_t room) {
    return picture_find(name, (const char *)context, path, room);
}

/* Reject trailing text, zero, and numbers which cannot be passed safely to MulDiv. */
static int queue_check_number(const char *text, unsigned *number) {
    char *end;
    unsigned long value;
    if (*text < '0' || *text > '9') return 0;
    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno || *end || !value || value > INT_MAX) return 0;
    *number = (unsigned)value;
    return 1;
}

/* Use the UTF-8 file wrapper even when the BMP path has letters outside the Windows code page. */
static int queue_check_write(const char *path, const BITMAPINFOHEADER *information, const BYTE *dots, size_t bytes) {
    BITMAPFILEHEADER header;
    int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, 0600);
    int good = 1;
    size_t written = 0;
    if (file < 0) return 0;
    memset(&header, 0, sizeof header);
    header.bfType = 0x4D42;
    header.bfOffBits = sizeof header + sizeof *information;
    header.bfSize = header.bfOffBits + (DWORD)bytes;
    if (write(file, &header, sizeof header) != sizeof header || write(file, information, sizeof *information) != sizeof *information)
        good = 0;
    while (good && written < bytes) {
        const size_t piece = bytes - written > 16384 ? 16384 : bytes - written;
        const int taken = (int)write(file, dots + written, (unsigned)piece);
        if (taken <= 0) good = 0;
        else written += (size_t)taken;
    }
    if (close(file)) good = 0;
    return good;
}

/* Draw one requested page and compare process GDI counts after releasing every object, including the bitmap. */
int main(int count, char **arguments) {
    QueueWishes wishes;
    Document document;
    PrintPages *pages = NULL;
    BITMAPINFO information;
    HDC device = NULL;
    HBITMAP bitmap = NULL;
    HGDIOBJ original = NULL;
    BYTE *dots = NULL;
    const char *problem = NULL;
    unsigned number, dpi;
    int32_t paper_width, paper_height;
    int width, height, row, column, black = 0, stopped = 0;
    int store_ready = 0, formats_ready = 0, document_ready = 0, printer_ready = 0;
    size_t stride = 0, bytes = 0;
    const DWORD before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    DWORD after;
    if (count != 5 || !queue_check_number(arguments[2], &number) || !queue_check_number(arguments[3], &dpi)) {
        puts("Usage: queue_check document page dpi output.bmp");
        return 2;
    }
    memset(&document, 0, sizeof document);
    memset(&wishes, 0, sizeof wishes);
    memset(&information, 0, sizeof information);
    wishes.context = arguments[1];
    wishes.find_picture = queue_check_picture;
    wishes.first = wishes.last = number;
    wishes.copies = 1;
    store_ready = store_open(32);
    if (!store_ready) { problem = queue_no_memory; goto done; }
    formats_ready = formats_open();
    if (!formats_ready) { problem = queue_no_memory; goto done; }
    if (!document_open(&document, arguments[1], &problem)) goto done;
    document_ready = 1;
    problem = printer_begin("ep");
    printer_ready = 1;
    if (!problem) problem = printer_choose("pdf.epf");
    if (!problem) problem = printer_breaks(1);
    if (problem) goto done;
    pages = print_begin(&document);
    if (!pages) { problem = queue_no_memory; goto done; }
    if (!print_paper(pages, number - 1, &paper_width, &paper_height)) {
        problem = print_failed(pages) ? queue_no_memory : "There is no such page.";
        goto done;
    }
    width = MulDiv(paper_width, (int)dpi, 1440);
    height = MulDiv(paper_height, (int)dpi, 1440);
    if (width < 1 || height < 1 || (size_t)width > (SIZE_MAX - 3) / 3) {
        problem = "The bitmap dimensions are too large or too small.";
        goto done;
    }
    stride = ((size_t)width * 3 + 3) & ~(size_t)3;
    if ((size_t)height > (UINT32_MAX - sizeof(BITMAPFILEHEADER) - sizeof(BITMAPINFOHEADER)) / stride) {
        problem = "The bitmap is too large for a BMP file.";
        goto done;
    }
    bytes = stride * (size_t)height;
    information.bmiHeader.biSize = sizeof information.bmiHeader;
    information.bmiHeader.biWidth = width;
    information.bmiHeader.biHeight = -height;
    information.bmiHeader.biPlanes = 1;
    information.bmiHeader.biBitCount = 24;
    information.bmiHeader.biCompression = BI_RGB;
    information.bmiHeader.biSizeImage = (DWORD)bytes;
    information.bmiHeader.biXPelsPerMeter = MulDiv((int)dpi, 10000, 254);
    information.bmiHeader.biYPelsPerMeter = information.bmiHeader.biXPelsPerMeter;
    device = CreateCompatibleDC(NULL);
    if (!device) { problem = "The bitmap device couldn't be created."; goto done; }
    bitmap = CreateDIBSection(device, &information, DIB_RGB_COLORS, (void **)&dots, NULL, 0);
    if (!bitmap || !dots) { problem = "The bitmap couldn't be created."; goto done; }
    original = SelectObject(device, bitmap);
    if (!original || original == HGDI_ERROR) { original = NULL; problem = "The bitmap couldn't be selected."; goto done; }
    memset(dots, 255, bytes);
    problem = queue_draw_page(pages, number - 1, device, (int)dpi, (int)dpi, 0, 0, &wishes, &stopped);
    if (!GdiFlush() && !problem) problem = "Windows couldn't finish drawing the bitmap.";
    if (stopped && !problem) problem = "The drawing stopped.";
    if (problem) goto done;
    for (row = 0; row < height && !black; ++row) {
        const BYTE *line = dots + (size_t)row * stride;
        for (column = 0; column < width; ++column)
            if (!line[column * 3] && !line[column * 3 + 1] && !line[column * 3 + 2]) { black = 1; break; }
    }
    if (!queue_check_write(arguments[4], &information.bmiHeader, dots, bytes)) problem = "The BMP file couldn't be written.";
    else if (!black) problem = "The page has no black dots.";
done:
    if (original) {
        HGDIOBJ replaced = SelectObject(device, original);
        if ((!replaced || replaced == HGDI_ERROR) && !problem) problem = "The original bitmap couldn't be restored.";
    }
    /* Destroying the DC also releases a bitmap selection if restoring it failed. */
    if (device && !DeleteDC(device) && !problem) problem = "The bitmap device couldn't be freed.";
    if (bitmap && !DeleteObject(bitmap) && !problem) problem = "The bitmap couldn't be freed.";
    if (pages) print_end(pages);
    if (document_ready) document_free(&document);
    if (printer_ready) { printer_breaks(0); printer_end(); }
    if (formats_ready) formats_close();
    if (store_ready) store_close();
    after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    if (after != before) {
        printf("GDI objects changed from %lu to %lu.\n", (unsigned long)before, (unsigned long)after);
        if (!problem) problem = "A GDI object was left over.";
    }
    if (memory_in_use() && !problem) problem = "Allocated memory was left over.";
    puts(problem ? problem : "same");
    return problem ? 1 : 0;
}
