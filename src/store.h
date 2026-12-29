#ifndef EP_STORE_H
#define EP_STORE_H
/* The bytes that don't fit in memory: the opened files, and one scratch file for all that is new.
 * They are read in pages, of which a fixed number stays in memory, shared by all documents. On DOS
 * numbers are 16 bits, so places in a file are uint32_t. */
#include <stddef.h>
#include <stdint.h>

enum { STORE_PAGE = 512, SCRATCH = 0, MOST_FILES = 16 };

int store_open(size_t pages);  /* Room for this many pages, at least 4. 0 if there is no memory. */
/* Gives back the memory of up to this many pages, for something else that needs it for a while; at least 8 stay. Only slower.
   What is new goes to the disk first; if that can't be done, no memory is given back. */
void store_lend(int pages);
/* The same, but only if there is little memory: for laying out the printed pages. */
void store_make_room(void);
int store_has_plenty(void);    /* 1 if that isn't needed now. */
void store_take_back(void);    /* Uses as many pages again as before, or as many as there is memory for. */
void store_close(void);        /* Closes all files and deletes the scratch file. */

/* Opens a file for reading and returns its number, or -1. It counts how often it is used, and is
   closed when the last user lets go. */
int store_open_file(const char *path, uint32_t *size);
void store_use_file(int file);
void store_release_file(int file);

/* Renames a file, also one that is open here: it stays readable. If `to` exists it is deleted, but if that one is
   open here it lives on under a temporary name until its last user lets go. Returns 0 on failure. */
int store_rename_file(const char *from, const char *to);

/* The bytes from `place` on: `*available` of them lie side by side, at least 1, up to the end of that page.
   Valid only until the next call of any store function. NULL if they can't be read. */
const uint8_t *store_view(int file, uint32_t place, size_t *available);
/* Copies bytes, over as many pages as needed. Returns 0 if they can't all be read. */
int store_read(int file, uint32_t place, void *bytes, size_t length);

/* The scratch file. New room is given out in order, so what is added in a row lies in a row.
   Returns the place, or NO_ROOM if the disk is full. */
#define NO_ROOM 0xFFFFFFFFul
uint32_t store_add(const void *bytes, size_t length);
/* What is added after this lies side by side, as long as no room is reserved and no new page is taken. */
void store_add_together(void);
uint32_t store_reserve(uint32_t length); /* Room side by side, to be written later. */
uint32_t store_new_page(void);  /* A whole page, for something that changes. */
void store_free_page(uint32_t place);
int store_write(uint32_t place, const void *bytes, size_t length); /* Over scratch bytes given out before. */

/* Called when a file can't be read or written, perhaps because its floppy isn't in the drive. Tells the user and
   returns 1 to try again. NULL at first: then it just fails. */
extern int (*store_ask)(const char *path);
int store_failed(void);         /* 1 after a disk error; the call takes the mark away. */
/* Counts the pages that left memory. As long as it stays the same, what store_view() returned stays where it is. */
extern unsigned store_emptied;
extern unsigned long store_reads, store_writes; /* Of pages from and to the disk. */
#endif
