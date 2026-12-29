#ifndef EP_PAGE_LIST_H
#define EP_PAGE_LIST_H
/* What is printed on a part of a page, kept in memory for as long as it takes to draw it. So a page is laid out only once,
   however often it is gone through; and on DOS the code that lays out and the code that draws needn't be loaded together. */
#include "print_pages.h"

typedef struct PageBlock PageBlock;
typedef struct {
    PageBlock *first, *last;
    PrintLook look;        /* Of the run added last, */
    PrintLook first_look;  /* and that before the first one. */
    int has_failed;        /* 1 if there was too little memory: then the list isn't complete. */
    /* May be set before recording: plays the list when memory is full. Then it is emptied, and recording goes on.
       Not a private function, because DOS may have to load it first. */
    void (*play_early)(void *context);
    void *context;
} PageList;

/* Lists the rows of a page from one place on it to another, in twips. The list must be empty. 0 if there is no such page. */
int page_list_record(PageList *list, PrintPages *pages, unsigned page, int32_t from, int32_t until);
void page_list_play(const PageList *list, const PrintOutput *output); /* Hands over what is between output->from and until, and all shades, in the same order. */
void page_list_free(PageList *list); /* Empties it. */
#endif
