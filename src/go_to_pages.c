/* Navigation counts beside sheets.c on DOS, so each Esc poll does not reload two overlays. */
#include "go_to.h"
#include "layout_view.h"
#include <string.h>

/* Field bytes shared with Insert's note marks and the line breaker's displayed fields. */
enum { ANNOTATION_MARK = 4, FOOTNOTE_MARK = 5 };
static int was_cancelled; /* Shared by the counting loops and their public callback. */

/* Poll during lengthy counts, consuming Esc without moving the cursor. Public for the DOS loader. */
int go_to_stop(void) {
    if (screen_key_waiting() && screen_key() == 27) was_cancelled = 1;
    return was_cancelled;
}

/* Show measurable progress using the same bottom row as Print Preview. */
static void preparing(uint32_t count) {
    char text[64] = "Counting: ";
    char digits[11];
    int used = 0;
    do { digits[used++] = (char)('0' + count % 10); count /= 10; } while (count);
    while (used) { size_t end = strlen(text); text[end] = digits[--used]; text[end + 1] = 0; }
    strcat(text, "...    Esc  Cancel");
    hint_draw(text);
    screen_show();
}

/* Find the first row of a Draft page from a sparse checkpoint before it. */
static int draft_page(GoToDraft *draft) {
    Window *window = draft->window;
    Pages *pages = &window->pages;
    PagePoint point;
    uint32_t target = draft->wanted, first = 0;
    size_t checkpoint;
    unsigned previous = 1, steps = 0;
    int (*saved_stop)(void) = pages->must_stop;
    pages->must_stop = go_to_stop;
    while (!pages->is_settled && pages->reached.page <= target) {
        preparing(pages->reached.page);
        if (go_to_stop()) break;
        pages_count(pages, 60);
    }
    pages->must_stop = saved_stop;
    if (was_cancelled) return 0;
    if (pages->is_settled && target > pages->total) {
        target = pages->total;
        window->message = "Number too large. Went to the last page.";
    }
    point.place = 0; point.page = 1; point.used = 0;
    for (checkpoint = 0; checkpoint < pages->known; ++checkpoint) {
        if (pages->points[checkpoint].page >= target) break;
        point = pages->points[checkpoint];
    }
    previous = point.page;
    lines_begin(&draft->breaker, &window->editor->document);
    draft->breaker.long_pages = pages->long_pages;
    pages->must_stop = go_to_stop;
    for (;;) {
        TextLine line;
        int part;
        if (!(steps++ % 32)) { preparing(point.page); if (go_to_stop()) break; }
        line = line_from(&draft->breaker, point.place);
        for (part = -rows_above(&line); part <= rows_below(&line); ++part) {
            pages_enter_row(pages, &line, part, &point);
            if (point.page != previous) { first = line.start; previous = point.page; }
            if (point.page >= target && !part) {
                draft->place = line.start;
                window->top = line.start;
                window->top_part = 0;
                window->top_is_rule = 0;
                pages->must_stop = saved_stop;
                return !was_cancelled;
            }
            pages_leave_row(pages, &line, part, &point);
        }
        if (line.final) { draft->place = first; break; }
        point.place = line.next;
    }
    pages->must_stop = saved_stop;
    return !was_cancelled;
}

/* Use Layout's own sheets, including section page-number restarts and empty sheets. */
static int layout_page(GoToDraft *draft) {
    Window *window = draft->window;
    Sheets *sheets = layout_sheets(window);
    uint32_t index = 0, best_place = 0, best_top = 0;
    unsigned largest = 0;
    int found = 0;
    for (;;) {
        const Sheet *sheet;
        size_t piece_number;
        if (go_to_stop()) return 0;
        index = sheets_skip_to(sheets, (unsigned)index, draft->wanted > 65535UL ? 0 : (unsigned)draft->wanted, &largest);
        preparing(index);
        sheet = sheet_get_stoppable(sheets, (unsigned)index, go_to_stop);
        if (was_cancelled) return 0;
        if (!sheet) break;
        for (piece_number = 0; piece_number < sheet->count; ++piece_number) {
            const SheetPiece *piece = &sheet->pieces[piece_number];
            if (!(piece->flags & PIECE_HAS_TEXT) || (piece->flags & (PIECE_IS_COPY | PIECE_IS_SOURCE))) continue;
            if (sheet->number > largest) largest = sheet->number;
            best_place = piece->start;
            best_top = sheet->top + (uint32_t)piece->row;
            if (sheet->number == draft->wanted) {
                draft->place = piece->start;
                draft->layout_top = sheet->top + (uint32_t)piece->row;
                return 1;
            }
            found = 1;
            break;
        }
        if (index == 65534UL) break;
        ++index;
    }
    if (sheets_failed(sheets)) return 0;
    if (draft->wanted <= largest) return 0;
    draft->place = best_place;
    draft->layout_top = best_top;
    if (found) window->message = "Number too large. Went to the last page.";
    return 1;
}

/* Search the link list in display order, sharing footnote and annotation numbering as the text does. */
static int numbered_link(GoToDraft *draft) {
    const Document *document = &draft->window->editor->document;
    uint32_t count = 1, first = 0xFFFFFFFFUL, after = 0xFFFFFFFFUL, last = 0, largest = 0;
    size_t link_number;
    int found = draft->kind == GO_SECTION;
    if (found) { largest = 1; if (draft->wanted == 1) first = 0; }
    reader_begin(&draft->reader, document, 0);
    for (link_number = 0; link_number < document->link_count; ++link_number) {
        const Link *link = &document->links[link_number];
        if (!(link_number % 128)) { preparing((uint32_t)link_number); if (go_to_stop()) return 0; }
        if (link->kind == SECTION_END) {
            if (draft->kind != GO_SECTION) { count = 1; continue; }
            ++count;
        } else {
            int letter;
            if (draft->kind == GO_SECTION || link->kind != NOTE_NUMBER) continue;
            letter = text_byte(&draft->reader, link->place);
            if ((draft->kind == GO_ANNOTATION && letter != ANNOTATION_MARK) ||
                (draft->kind == GO_FOOTNOTE && letter != FOOTNOTE_MARK)) {
                ++count;
                continue;
            }
        }
        found = 1;
        last = link->place;
        if (count > largest) largest = count;
        if (count == draft->wanted) {
            if (first == 0xFFFFFFFFUL) first = link->place;
            if (after == 0xFFFFFFFFUL && link->place > draft->window->cursor) after = link->place;
        }
        if (draft->kind != GO_SECTION) ++count;
    }
    if (!found || (first == 0xFFFFFFFFUL && draft->wanted <= largest)) return 0;
    draft->place = after != 0xFFFFFFFFUL ? after : first != 0xFFFFFFFFUL ? first : last;
    if (first == 0xFFFFFFFFUL) draft->window->message = "Number too large. Went to the last one.";
    return 1;
}

/* Keep every count and its stop callback in the same second overlay slot. */
int go_to_destination(GoToDraft *draft) {
    int found;
    was_cancelled = 0;
    found = draft->kind == GO_PAGE ? (draft->window->layout ? layout_page(draft) : draft_page(draft)) : numbered_link(draft);
    return was_cancelled ? -1 : found;
}
