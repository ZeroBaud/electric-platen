#ifndef EP_CODE_PAGES_H
#define EP_CODE_PAGES_H
/* Writes laid-out pages with the chosen printer's own codes. Load its widths with printer_breaks(1) before laying them out.
   Wishes and results are those of text_pages_write; PC letters and backspaces in the wishes are ignored. */
#include "text_pages.h"
#include "printer_codes.h"

/* Counts stand-ins and clipped letters in `replaced`; a file gets its name only after the complete job was written. */
int code_pages_write(PrintPages *pages, const char *path, const TextWishes *wishes, const PrinterCodes *codes, uint32_t *replaced);
/* After a job was broken off: ends whatever may be on, so that the printer is as it was before the job. Feeds no paper. */
void code_pages_quiet(const PrinterCodes *codes, void (*put)(int byte));
#endif
